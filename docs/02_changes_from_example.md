# 예제(04_ADC_DMA_TimTrigger)에서 바뀐 점

AI(Claude)로 수정한 부분. `git diff`로 줄 단위 비교 가능.

| 파일 | 변경량 |
|---|---|
| `Core/Src/main.c` | +241 / -55 |
| `Core/Src/stm32f1xx_hal_msp.c` | +64 / -2 |
| `Core/Inc/main.h` | +10 |
| `Core/Inc/stm32f1xx_hal_conf.h` | +1 / -1 |

## 1. 클럭: 64MHz(HSI) → 72MHz(HSE)
과제 기준이 SYSCLK 72MHz라서 바꿈.

| 항목 | 예제 | 변경 후 |
|---|---|---|
| 클럭원 | HSI 8MHz ÷ 2 × 16 | HSE 8MHz(BYPASS) × 9 |
| SYSCLK | 64MHz | 72MHz |
| APB1 / APB2 | 32 / 64MHz | 36 / 72MHz |
| ADC 클럭 | 10.67MHz | 12MHz |

- Nucleo는 크리스털이 없고 ST-Link가 8MHz를 공급하므로 `RCC_HSE_BYPASS`를 씀.
- IWDG용 LSI도 같이 켬 (`RCC_OSCILLATORTYPE_LSI`).

## 2. TIM3: 프리스케일러 63 → 71
클럭이 72MHz가 되었으니 1kHz를 유지하려면 PSC를 바꿔야 함.
- 예제: 64MHz / 64 / 1000 = 1kHz
- 변경: 72MHz / 72 / 1000 = 1kHz

추가로 **CH1을 토글 출력(PA6)**으로 설정함. 1ms마다 핀이 뒤집혀 500Hz 구형파가 나오고, AD2로 샘플링 주기를 직접 측정할 수 있음. `HAL_TIM_Base_Start` 대신 `HAL_TIM_OC_Start`로 시작함 (카운터와 CH1 출력을 같이 켬).

## 3. TIM1 PWM 20kHz 추가 (새 기능)
- `MX_TIM1_Init()` 추가: PSC 0, ARR 3599, PWM1 모드, CH1 = PA8
- `HAL_TIM_MspPostInit()` 추가 (msp.c): PA8, PA6을 AF 푸시풀로 설정
- TIM1은 고급 타이머라 `BDTR.MOE`가 켜져야 출력이 나옴. `HAL_TIM_PWM_Start()`가 켜줌.
- main 루프에서 `CCR1 = avg_ch[0] × 3600 / 4096`으로 듀티 갱신

## 4. IWDG 추가 (새 기능)
- `stm32f1xx_hal_conf.h`에서 `HAL_IWDG_MODULE_ENABLED` 주석 해제
- `MX_IWDG_Init()`: 프리스케일러 32, 리로드 1249 → 약 1초
- 부팅 시 리셋 원인을 UART로 출력 (`[RESET] by IWDG` 또는 `power-on`)
- `IWDG_TEST`를 1로 하면 5초 뒤 갱신을 멈춰서 리셋되는 걸 시연할 수 있음

## 5. GPIO: LD2를 상태 표시로 사용
CH0 평균이 2048을 넘으면 LD2(PA5) 켬.

## 6. main 루프 구조 변경
- 예제: `HAL_Delay(1000)` 후 출력 (블로킹)
- 변경: `HAL_GetTick()`으로 비블로킹. PWM 갱신, 1초 콜백 횟수, 250ms 출력, IWDG 갱신을 한 루프에서 처리
- `HAL_Delay(1000)`을 그대로 두면 IWDG(1초)에 걸려 계속 리셋되므로 꼭 바꿔야 했음

## 7. Error_Handler
예제는 무한 루프만 돔. 변경 후에는 LD2를 빠르게 깜빡여서 초기화 실패를 눈으로 알 수 있게 함. HSE가 안 잡히면 여기로 옴.

## 그대로 둔 것
ADC 스캔 2채널 설정, DMA 원형 버퍼, `process_half()`, HT/TC 콜백 구조, USART2 설정, `stm32f1xx_it.c`
