/* USER CODE BEGIN Header */
/**
 ******************************************************************************
 * @file           : main.c
 * @brief          : Main program body
 ******************************************************************************
 * @attention
 *
 * Copyright (c) 2026 STMicroelectronics.
 * All rights reserved.
 *
 * This software is licensed under terms that can be found in the LICENSE file
 * in the root directory of this software component.
 * If no LICENSE file comes with this software, it is provided AS-IS.
 *
 ******************************************************************************
 */
/**
 * Term project  (기반: 04_ADC_DMA_TimTrigger 예제)
 *
 * 동작
 *   TIM3 업데이트(1kHz) --TRGO--> ADC1 스캔 변환 CH0(PA0), CH1(PA1)
 *   --> DMA1 채널1 원형 버퍼 adc_buf[] --> HT/TC 콜백에서 32ms 평균
 *   --> main: CH0 평균으로 TIM1_CH1(PA8) 20kHz PWM 듀티 제어
 *             CH0 > 절반이면 LD2(PA5) 켬
 *             250ms마다 USART2(115200 8N1) 출력
 *             IWDG(약 1s) 갱신
 *   TIM3_CH1(PA6): 출력비교 토글 -> 500Hz 구형파. 에지 하나 = 샘플링 시점 하나 (AD2 측정용)
 *
 * 클럭 (과제 기준)
 *   HSE 8MHz(ST-Link MCO, BYPASS) x PLL9 = SYSCLK 72MHz
 *   AHB 72MHz, APB1 36MHz (TIM2~4 클럭 72MHz), APB2 72MHz (TIM1 클럭 72MHz), ADC 72/6 = 12MHz
 *
 * 계산 근거
 *   TIM1 PWM : 72MHz / ((0+1) x (3599+1)) = 20kHz,   듀티 = CCR1 / 3600
 *   TIM3 트리거: 72MHz / ((71+1) x (999+1)) = 1kHz
 *   ADC 변환 : (55.5 + 12.5) / 12MHz = 5.67us/채널, 2채널 11.3us << 1ms
 *   USART2   : 36MHz / (16 x 115200) = 19.53 -> HAL 정수 연산으로 BRR 0x138 (19.5) -> 115,385bps (오차 +0.16%)
 *   IWDG     : T = (RLR+1) x PR / f_LSI = (1249+1) x 32 / 40000Hz = 1.0s
 *   DMA 버퍼 : 2채널 x 32스캔 x 2 = 128, 절반 = 32ms, HT/TC 각 15.6회/s (합 31.25회/s)
 */
/* USER CODE END Header */
/* Includes ------------------------------------------------------------------*/
#include "main.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */
#include <stdio.h>
#include <string.h>
/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN PTD */

/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */
#define N_CH        2
#define N_SCAN      32                       /* 절반 버퍼당 스캔 횟수 (1kHz -> 32ms) */
#define BUF_LEN     (N_CH * N_SCAN * 2)      /* 128 반워드 */

#ifdef SIM_PROTEUS
#define PWM_ARR     3199                     /* 64MHz / 3200 = 20kHz (시뮬레이션) */
#else
#define PWM_ARR     3599                     /* 72MHz / 3600 = 20kHz (실보드) */
#endif                    /* TIM1 ARR, MX_TIM1_Init 값과 같아야 함 */
#define PRINT_MS    250                      /* UART 출력 주기 */
#ifndef IWDG_TEST
#define IWDG_TEST   0                        /* 1: 5초 뒤 IWDG 갱신 중단 -> 리셋 시연 (env:exp_iwdg) */
#endif
/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */

/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/
ADC_HandleTypeDef hadc1;
DMA_HandleTypeDef hdma_adc1;

IWDG_HandleTypeDef hiwdg;

TIM_HandleTypeDef htim1;
TIM_HandleTypeDef htim3;

UART_HandleTypeDef huart2;

/* USER CODE BEGIN PV */
static uint16_t adc_buf[BUF_LEN];            /* [ch0, ch1, ch0, ch1, ...] 인터리브 */
static volatile uint32_t avg_ch[N_CH];       /* 최근 절반 버퍼의 채널별 평균 */
static volatile uint32_t half_events, full_events;
static volatile uint8_t  new_data;
/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
void SystemClock_Config(void);
static void MX_GPIO_Init(void);
static void MX_DMA_Init(void);
static void MX_ADC1_Init(void);
static void MX_TIM3_Init(void);
static void MX_USART2_UART_Init(void);
static void MX_IWDG_Init(void);
static void MX_TIM1_Init(void);
/* USER CODE BEGIN PFP */

/* USER CODE END PFP */

/* Private user code ---------------------------------------------------------*/
/* USER CODE BEGIN 0 */
/* 절반 버퍼의 채널별 평균. ISR 문맥에서 호출되므로 짧게 */
static void process_half(const uint16_t *p)
{
    uint32_t sum[N_CH] = {0};
    for (uint32_t i = 0; i < N_SCAN; i++)
        for (uint32_t c = 0; c < N_CH; c++)
            sum[c] += p[i * N_CH + c];
    for (uint32_t c = 0; c < N_CH; c++) avg_ch[c] = sum[c] / N_SCAN;
    new_data = 1;
}

static void uart_puts(const char *s)
{
    HAL_UART_Transmit(&huart2, (uint8_t *)s, (uint16_t)strlen(s), 50);
}
/* USER CODE END 0 */

/**
  * @brief  The application entry point.
  * @retval int
  */
int main(void)
{

  /* USER CODE BEGIN 1 */
  char msg[128];
  uint32_t ev_last = 0, ev_rate = 0;
  uint32_t t_print, t_rate, t_boot;
  uint8_t  iwdg_reset;
  /* USER CODE END 1 */

  /* MCU Configuration--------------------------------------------------------*/

  /* Reset of all peripherals, Initializes the Flash interface and the Systick. */
  HAL_Init();

  /* USER CODE BEGIN Init */
  iwdg_reset = (__HAL_RCC_GET_FLAG(RCC_FLAG_IWDGRST) != RESET);  /* RCC->CSR.IWDGRSTF */
  __HAL_RCC_CLEAR_RESET_FLAGS();
  /* USER CODE END Init */

  /* Configure the system clock */
  SystemClock_Config();

  /* USER CODE BEGIN SysInit */

  /* USER CODE END SysInit */

  /* Initialize all configured peripherals */
  MX_GPIO_Init();
  MX_DMA_Init();
  MX_ADC1_Init();
  MX_TIM3_Init();
  MX_USART2_UART_Init();
  MX_IWDG_Init();
  MX_TIM1_Init();
  /* USER CODE BEGIN 2 */
  uart_puts(iwdg_reset ? "\r\n[RESET] by IWDG\r\n" : "\r\n[RESET] power-on / reset button\r\n");
  snprintf(msg, sizeof msg, "SYSCLK=%lu Hz, ADC 1kHz x2ch / PWM 20kHz / UART 115200\r\n",
           (unsigned long)HAL_RCC_GetSysClockFreq());
  uart_puts(msg);
#ifdef EXP_PSC63
  uart_puts("[EXP] TIM3 PSC=63 (example value at 72MHz)\r\n");
#endif
#if IWDG_TEST
  uart_puts("[EXP] IWDG_TEST: refresh stops at 5 s, LD2 HIGH until reset\r\n");
#endif

  /* 받는 쪽(ADC, DMA, PWM)을 먼저 준비하고 마지막에 트리거원(TIM3)을 켠다 */
  #ifdef SIM_PROTEUS
  /* 64MHz 기준으로 1kHz / 20kHz 유지 */
  __HAL_TIM_SET_PRESCALER(&htim3, 63);        /* 64MHz / 64 / 1000 = 1kHz */
  __HAL_TIM_SET_AUTORELOAD(&htim1, PWM_ARR);  /* 64MHz / 3200 = 20kHz */
  htim3.Instance->EGR = TIM_EGR_UG;           /* 바뀐 값 즉시 적용 */
  htim1.Instance->EGR = TIM_EGR_UG;
#endif
#ifdef EXP_PSC63
  /* 실험 A (env:exp_psc63): 예제(64MHz)의 PSC 63을 72MHz에 그대로 쓰면
   * 72MHz / 64 / 1000 = 1.125kHz -> PA6 562.5Hz. AD2로 분주 오류를 확인하는 용도 */
  __HAL_TIM_SET_PRESCALER(&htim3, 63);
  htim3.Instance->EGR = TIM_EGR_UG;
#endif
  if (HAL_ADCEx_Calibration_Start(&hadc1) != HAL_OK) Error_Handler();
  if (HAL_ADC_Start_DMA(&hadc1, (uint32_t *)adc_buf, BUF_LEN) != HAL_OK) Error_Handler();
  if (HAL_TIM_PWM_Start(&htim1, TIM_CHANNEL_1) != HAL_OK) Error_Handler();  /* TIM1: BDTR.MOE도 켬 */
  if (HAL_TIM_OC_Start(&htim3, TIM_CHANNEL_1) != HAL_OK) Error_Handler();   /* CCER.CC1E + CR1.CEN, TRGO 시작 */

  t_print = t_rate = t_boot = HAL_GetTick();
  /* USER CODE END 2 */

  /* Infinite loop */
  /* USER CODE BEGIN WHILE */
  while (1)
  {
    /* USER CODE END WHILE */

    /* USER CODE BEGIN 3 */
    uint32_t now = HAL_GetTick();

    /* 1) 새 평균 -> PWM 듀티, LED */
    if (new_data) {
      new_data = 0;
      uint32_t v0 = avg_ch[0];
      uint32_t ccr = v0 * (PWM_ARR + 1) / 4096;              /* 0 ~ 3599 */
      __HAL_TIM_SET_COMPARE(&htim1, TIM_CHANNEL_1, ccr);     /* TIM1->CCR1 */
#if !IWDG_TEST
      HAL_GPIO_WritePin(LD2_GPIO_Port, LD2_Pin, (v0 > 2048) ? GPIO_PIN_SET : GPIO_PIN_RESET);
#endif
    }

    /* 2) 1초마다 HT+TC 콜백 횟수 -> 샘플링이 1kHz로 도는지 확인 (기대값 31 또는 32) */
    if (now - t_rate >= 1000) {
      t_rate += 1000;
      uint32_t ev = half_events + full_events;
      ev_rate = ev - ev_last;
      ev_last = ev;
    }

    /* 3) UART 출력 */
    if (now - t_print >= PRINT_MS) {
      t_print += PRINT_MS;
      __disable_irq();                                       /* 두 채널을 같은 절반에서 복사 */
      uint32_t a0 = avg_ch[0], a1 = avg_ch[1];
      __enable_irq();
      uint32_t mv0 = a0 * 3300 / 4095;
      uint32_t duty10 = __HAL_TIM_GET_COMPARE(&htim1, TIM_CHANNEL_1) * 1000 / (PWM_ARR + 1);
      snprintf(msg, sizeof msg, "CH0=%4lu (%4lumV) CH1=%4lu  DUTY=%3lu.%lu%%  CB=%lu/s\r\n",
               (unsigned long)a0, (unsigned long)mv0, (unsigned long)a1,
               (unsigned long)(duty10 / 10), (unsigned long)(duty10 % 10),
               (unsigned long)ev_rate);
      uart_puts(msg);
    }

    /* 4) IWDG 갱신 */
#if IWDG_TEST
    /* 실험 B (env:exp_iwdg): 5초 뒤 갱신을 멈추고 LD2(PA5)를 HIGH로 둔다.
     * 리셋되면 GPIO가 초기화되어 LOW -> PA5 HIGH 펄스 폭 = 실제 IWDG 타임아웃 */
    if (now - t_boot < 5000) {
      HAL_IWDG_Refresh(&hiwdg);
      HAL_GPIO_WritePin(LD2_GPIO_Port, LD2_Pin, GPIO_PIN_RESET);
    } else {
      HAL_GPIO_WritePin(LD2_GPIO_Port, LD2_Pin, GPIO_PIN_SET);
    }
#else
    (void)t_boot;
    HAL_IWDG_Refresh(&hiwdg);                                /* IWDG->KR = 0xAAAA */
#endif
  }
  /* USER CODE END 3 */
}

/**
  * @brief System Clock Configuration
  * @retval None
  */
void SystemClock_Config(void)
{
  RCC_OscInitTypeDef RCC_OscInitStruct = {0};
  RCC_ClkInitTypeDef RCC_ClkInitStruct = {0};
  RCC_PeriphCLKInitTypeDef PeriphClkInit = {0};

  /** Initializes the RCC Oscillators according to the specified parameters
  * in the RCC_OscInitTypeDef structure.
  */
  RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_LSI|RCC_OSCILLATORTYPE_HSE;
  RCC_OscInitStruct.HSEState = RCC_HSE_BYPASS;
  RCC_OscInitStruct.HSEPredivValue = RCC_HSE_PREDIV_DIV1;
  RCC_OscInitStruct.HSIState = RCC_HSI_ON;
  RCC_OscInitStruct.LSIState = RCC_LSI_ON;
  RCC_OscInitStruct.PLL.PLLState = RCC_PLL_ON;
  RCC_OscInitStruct.PLL.PLLSource = RCC_PLLSOURCE_HSE;
  RCC_OscInitStruct.PLL.PLLMUL = RCC_PLL_MUL9;
#ifdef SIM_PROTEUS
  /* Proteus에는 HSE(ST-Link MCO 8MHz)가 없어서 HSI/2 x 16 = 64MHz 사용 */
  RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_HSI | RCC_OSCILLATORTYPE_LSI;
  RCC_OscInitStruct.HSEState = RCC_HSE_OFF;
  RCC_OscInitStruct.HSICalibrationValue = RCC_HSICALIBRATION_DEFAULT;
  RCC_OscInitStruct.PLL.PLLSource = RCC_PLLSOURCE_HSI_DIV2;
  RCC_OscInitStruct.PLL.PLLMUL = RCC_PLL_MUL16;
#endif

  if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK)
  {
    Error_Handler();
  }

  /** Initializes the CPU, AHB and APB buses clocks
  */
  RCC_ClkInitStruct.ClockType = RCC_CLOCKTYPE_HCLK|RCC_CLOCKTYPE_SYSCLK
                              |RCC_CLOCKTYPE_PCLK1|RCC_CLOCKTYPE_PCLK2;
  RCC_ClkInitStruct.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
  RCC_ClkInitStruct.AHBCLKDivider = RCC_SYSCLK_DIV1;
  RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV2;
  RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV1;

  if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_2) != HAL_OK)
  {
    Error_Handler();
  }
  PeriphClkInit.PeriphClockSelection = RCC_PERIPHCLK_ADC;
  PeriphClkInit.AdcClockSelection = RCC_ADCPCLK2_DIV6;
  if (HAL_RCCEx_PeriphCLKConfig(&PeriphClkInit) != HAL_OK)
  {
    Error_Handler();
  }
}

/**
  * @brief ADC1 Initialization Function
  * @param None
  * @retval None
  */
static void MX_ADC1_Init(void)
{

  /* USER CODE BEGIN ADC1_Init 0 */

  /* USER CODE END ADC1_Init 0 */

  ADC_ChannelConfTypeDef sConfig = {0};

  /* USER CODE BEGIN ADC1_Init 1 */

  /* USER CODE END ADC1_Init 1 */

  /** Common config
  */
  hadc1.Instance = ADC1;
  hadc1.Init.ScanConvMode = ADC_SCAN_ENABLE;
  hadc1.Init.ContinuousConvMode = DISABLE;
  hadc1.Init.DiscontinuousConvMode = DISABLE;
  hadc1.Init.ExternalTrigConv = ADC_EXTERNALTRIGCONV_T3_TRGO;
  hadc1.Init.DataAlign = ADC_DATAALIGN_RIGHT;
  hadc1.Init.NbrOfConversion = 2;
  if (HAL_ADC_Init(&hadc1) != HAL_OK)
  {
    Error_Handler();
  }

  /** Configure Regular Channel
  */
  sConfig.Channel = ADC_CHANNEL_0;
  sConfig.Rank = ADC_REGULAR_RANK_1;
  sConfig.SamplingTime = ADC_SAMPLETIME_55CYCLES_5;
  if (HAL_ADC_ConfigChannel(&hadc1, &sConfig) != HAL_OK)
  {
    Error_Handler();
  }

  /** Configure Regular Channel
  */
  sConfig.Channel = ADC_CHANNEL_1;
  sConfig.Rank = ADC_REGULAR_RANK_2;
  if (HAL_ADC_ConfigChannel(&hadc1, &sConfig) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN ADC1_Init 2 */
  /* ADC1->CR1.SCAN = 1, CR2.CONT = 0, CR2.EXTSEL = 100 (TIM3_TRGO), CR2.EXTTRIG = 1
   * SQR1.L = 1 (변환 2개), SQR3 = {CH0, CH1}, SMPR2 = 55.5 사이클, ADC 클럭 72/6 = 12MHz */
  /* USER CODE END ADC1_Init 2 */

}

/**
  * @brief IWDG Initialization Function
  * @param None
  * @retval None
  */
static void MX_IWDG_Init(void)
{

  /* USER CODE BEGIN IWDG_Init 0 */

  /* USER CODE END IWDG_Init 0 */

  /* USER CODE BEGIN IWDG_Init 1 */

  /* USER CODE END IWDG_Init 1 */
  hiwdg.Instance = IWDG;
  hiwdg.Init.Prescaler = IWDG_PRESCALER_32;
  hiwdg.Init.Reload = 1249;
  if (HAL_IWDG_Init(&hiwdg) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN IWDG_Init 2 */
  /* IWDG->PR = 3 (/32), IWDG->RLR = 1249 -> T = (1249+1) x 32 / 40000Hz = 1.0s (LSI 30~60kHz 오차로 0.67~1.33s) */
  /* USER CODE END IWDG_Init 2 */

}

/**
  * @brief TIM1 Initialization Function
  * @param None
  * @retval None
  */
static void MX_TIM1_Init(void)
{

  /* USER CODE BEGIN TIM1_Init 0 */

  /* USER CODE END TIM1_Init 0 */

  TIM_ClockConfigTypeDef sClockSourceConfig = {0};
  TIM_MasterConfigTypeDef sMasterConfig = {0};
  TIM_OC_InitTypeDef sConfigOC = {0};
  TIM_BreakDeadTimeConfigTypeDef sBreakDeadTimeConfig = {0};

  /* USER CODE BEGIN TIM1_Init 1 */

  /* USER CODE END TIM1_Init 1 */
  htim1.Instance = TIM1;
  htim1.Init.Prescaler = 0;
  htim1.Init.CounterMode = TIM_COUNTERMODE_UP;
  htim1.Init.Period = 3599;
  htim1.Init.ClockDivision = TIM_CLOCKDIVISION_DIV1;
  htim1.Init.RepetitionCounter = 0;
  htim1.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_DISABLE;
  if (HAL_TIM_Base_Init(&htim1) != HAL_OK)
  {
    Error_Handler();
  }
  sClockSourceConfig.ClockSource = TIM_CLOCKSOURCE_INTERNAL;
  if (HAL_TIM_ConfigClockSource(&htim1, &sClockSourceConfig) != HAL_OK)
  {
    Error_Handler();
  }
  if (HAL_TIM_PWM_Init(&htim1) != HAL_OK)
  {
    Error_Handler();
  }
  sMasterConfig.MasterOutputTrigger = TIM_TRGO_RESET;
  sMasterConfig.MasterSlaveMode = TIM_MASTERSLAVEMODE_DISABLE;
  if (HAL_TIMEx_MasterConfigSynchronization(&htim1, &sMasterConfig) != HAL_OK)
  {
    Error_Handler();
  }
  sConfigOC.OCMode = TIM_OCMODE_PWM1;
  sConfigOC.Pulse = 0;
  sConfigOC.OCPolarity = TIM_OCPOLARITY_HIGH;
  sConfigOC.OCNPolarity = TIM_OCNPOLARITY_HIGH;
  sConfigOC.OCFastMode = TIM_OCFAST_DISABLE;
  sConfigOC.OCIdleState = TIM_OCIDLESTATE_RESET;
  sConfigOC.OCNIdleState = TIM_OCNIDLESTATE_RESET;
  if (HAL_TIM_PWM_ConfigChannel(&htim1, &sConfigOC, TIM_CHANNEL_1) != HAL_OK)
  {
    Error_Handler();
  }
  sBreakDeadTimeConfig.OffStateRunMode = TIM_OSSR_DISABLE;
  sBreakDeadTimeConfig.OffStateIDLEMode = TIM_OSSI_DISABLE;
  sBreakDeadTimeConfig.LockLevel = TIM_LOCKLEVEL_OFF;
  sBreakDeadTimeConfig.DeadTime = 0;
  sBreakDeadTimeConfig.BreakState = TIM_BREAK_DISABLE;
  sBreakDeadTimeConfig.BreakPolarity = TIM_BREAKPOLARITY_HIGH;
  sBreakDeadTimeConfig.AutomaticOutput = TIM_AUTOMATICOUTPUT_DISABLE;
  if (HAL_TIMEx_ConfigBreakDeadTime(&htim1, &sBreakDeadTimeConfig) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN TIM1_Init 2 */
  /* TIM1: 72MHz / (PSC+1 = 1) / (ARR+1 = 3600) = 20kHz
   *   TIM1->CCMR1.OC1M = 110 (PWM1), CCER.CC1E = 1, BDTR.MOE = 1 (고급 타이머라 MOE 없으면 출력 안 나옴) */
  /* USER CODE END TIM1_Init 2 */
  HAL_TIM_MspPostInit(&htim1);

}

/**
  * @brief TIM3 Initialization Function
  * @param None
  * @retval None
  */
static void MX_TIM3_Init(void)
{

  /* USER CODE BEGIN TIM3_Init 0 */

  /* USER CODE END TIM3_Init 0 */

  TIM_ClockConfigTypeDef sClockSourceConfig = {0};
  TIM_MasterConfigTypeDef sMasterConfig = {0};
  TIM_OC_InitTypeDef sConfigOC = {0};

  /* USER CODE BEGIN TIM3_Init 1 */

  /* USER CODE END TIM3_Init 1 */
  htim3.Instance = TIM3;
  htim3.Init.Prescaler = 71;
  htim3.Init.CounterMode = TIM_COUNTERMODE_UP;
  htim3.Init.Period = 999;
  htim3.Init.ClockDivision = TIM_CLOCKDIVISION_DIV1;
  htim3.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_DISABLE;
  if (HAL_TIM_Base_Init(&htim3) != HAL_OK)
  {
    Error_Handler();
  }
  sClockSourceConfig.ClockSource = TIM_CLOCKSOURCE_INTERNAL;
  if (HAL_TIM_ConfigClockSource(&htim3, &sClockSourceConfig) != HAL_OK)
  {
    Error_Handler();
  }
  if (HAL_TIM_OC_Init(&htim3) != HAL_OK)
  {
    Error_Handler();
  }
  sMasterConfig.MasterOutputTrigger = TIM_TRGO_UPDATE;
  sMasterConfig.MasterSlaveMode = TIM_MASTERSLAVEMODE_DISABLE;
  if (HAL_TIMEx_MasterConfigSynchronization(&htim3, &sMasterConfig) != HAL_OK)
  {
    Error_Handler();
  }
  sConfigOC.OCMode = TIM_OCMODE_TOGGLE;
  sConfigOC.Pulse = 0;
  sConfigOC.OCPolarity = TIM_OCPOLARITY_HIGH;
  sConfigOC.OCFastMode = TIM_OCFAST_DISABLE;
  if (HAL_TIM_OC_ConfigChannel(&htim3, &sConfigOC, TIM_CHANNEL_1) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN TIM3_Init 2 */
  /* TIM3: 72MHz / (PSC+1 = 72) = 1MHz, ARR = 999 -> 1kHz 업데이트 이벤트
   *   TIM3->CR2.MMS = 010 (업데이트 -> TRGO -> ADC1 외부 트리거)
   *   TIM3->CCMR1.OC1M = 011 (토글), CCR1 = 0 -> PA6가 1ms마다 뒤집힘 = 500Hz 구형파 */
  /* USER CODE END TIM3_Init 2 */
  HAL_TIM_MspPostInit(&htim3);

}

/**
  * @brief USART2 Initialization Function
  * @param None
  * @retval None
  */
static void MX_USART2_UART_Init(void)
{

  /* USER CODE BEGIN USART2_Init 0 */

  /* USER CODE END USART2_Init 0 */

  /* USER CODE BEGIN USART2_Init 1 */

  /* USER CODE END USART2_Init 1 */
  huart2.Instance = USART2;
  huart2.Init.BaudRate = 115200;
  huart2.Init.WordLength = UART_WORDLENGTH_8B;
  huart2.Init.StopBits = UART_STOPBITS_1;
  huart2.Init.Parity = UART_PARITY_NONE;
  huart2.Init.Mode = UART_MODE_TX_RX;
  huart2.Init.HwFlowCtl = UART_HWCONTROL_NONE;
  huart2.Init.OverSampling = UART_OVERSAMPLING_16;
  if (HAL_UART_Init(&huart2) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN USART2_Init 2 */

  /* USER CODE END USART2_Init 2 */

}

/**
  * Enable DMA controller clock
  */
static void MX_DMA_Init(void)
{

  /* DMA controller clock enable */
  __HAL_RCC_DMA1_CLK_ENABLE();

  /* DMA interrupt init */
  /* DMA1_Channel1_IRQn interrupt configuration */
  HAL_NVIC_SetPriority(DMA1_Channel1_IRQn, 1, 0);
  HAL_NVIC_EnableIRQ(DMA1_Channel1_IRQn);

}

/**
  * @brief GPIO Initialization Function
  * @param None
  * @retval None
  */
static void MX_GPIO_Init(void)
{
  GPIO_InitTypeDef GPIO_InitStruct = {0};
  /* USER CODE BEGIN MX_GPIO_Init_1 */

  /* USER CODE END MX_GPIO_Init_1 */

  /* GPIO Ports Clock Enable */
  __HAL_RCC_GPIOC_CLK_ENABLE();
  __HAL_RCC_GPIOD_CLK_ENABLE();
  __HAL_RCC_GPIOA_CLK_ENABLE();
  __HAL_RCC_GPIOB_CLK_ENABLE();

  /*Configure GPIO pin Output Level */
  HAL_GPIO_WritePin(LD2_GPIO_Port, LD2_Pin, GPIO_PIN_RESET);

  /*Configure GPIO pin : LD2_Pin */
  GPIO_InitStruct.Pin = LD2_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(LD2_GPIO_Port, &GPIO_InitStruct);

  /* USER CODE BEGIN MX_GPIO_Init_2 */

  /* USER CODE END MX_GPIO_Init_2 */
}

/* USER CODE BEGIN 4 */
/* ------------------------------------------------------------------------- */
/* HAL 콜백 (ISR 아님, HAL_DMA_IRQHandler 가 호출)                              */
/* ------------------------------------------------------------------------- */
void HAL_ADC_ConvHalfCpltCallback(ADC_HandleTypeDef *hadc)   /* 앞 절반이 채워짐 */
{
    if (hadc->Instance == ADC1) { process_half(&adc_buf[0]); half_events++; }
}

void HAL_ADC_ConvCpltCallback(ADC_HandleTypeDef *hadc)       /* 뒤 절반이 채워짐 */
{
    if (hadc->Instance == ADC1) { process_half(&adc_buf[BUF_LEN / 2]); full_events++; }
}
/* USER CODE END 4 */

/**
  * @brief  This function is executed in case of error occurrence.
  * @retval None
  */
void Error_Handler(void)
{
  /* USER CODE BEGIN Error_Handler_Debug */
  /* LD2 빠르게 깜빡임 = 초기화 실패 (클럭 설정 실패면 HSE BYPASS/MCO 확인).
   * 인터럽트가 꺼져 있어 HAL_Delay 대신 빈 루프로 지연. IWDG가 켜진 뒤라면 약 1초 후 리셋된다. */
  __disable_irq();
  __HAL_RCC_GPIOA_CLK_ENABLE();
  GPIOA->CRL = (GPIOA->CRL & ~(0xFUL << 20)) | (0x2UL << 20);   /* PA5 출력 2MHz push-pull */
  while (1) {
    GPIOA->ODR ^= GPIO_PIN_5;
    for (volatile uint32_t i = 0; i < 200000; i++) { }
  }
  /* USER CODE END Error_Handler_Debug */
}
#ifdef USE_FULL_ASSERT
/**
  * @brief  Reports the name of the source file and the source line number
  *         where the assert_param error has occurred.
  * @param  file: pointer to the source file name
  * @param  line: assert_param error line source number
  * @retval None
  */
void assert_failed(uint8_t *file, uint32_t line)
{
  /* USER CODE BEGIN 6 */
  /* User can add his own implementation to report the file name and line
     number, ex: printf("Wrong parameters value: file %s on line %d\r\n", file,
     line) */
  /* USER CODE END 6 */
}
#endif /* USE_FULL_ASSERT */
