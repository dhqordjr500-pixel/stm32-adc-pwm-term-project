# 코드 흐름 정리

## 한 줄 요약
타이머(TIM3)가 1ms마다 ADC를 깨우고, DMA가 결과를 버퍼에 쌓고, CPU는 32ms마다 평균을 내서 PWM 듀티를 바꾼다.

## 전체 흐름

```
[하드웨어만으로 도는 부분 - CPU 개입 없음]

 TIM3 (1kHz) ──TRGO──▶ ADC1 (CH0=PA0, CH1=PA1 스캔) ──DR──▶ DMA1 Ch1 ──▶ adc_buf[128]
   │                                                              │
   └─ CH1 토글 ─▶ PA6 (500Hz, AD2 측정용)                         │ 반/끝 찼을 때
                                                                  ▼
[인터럽트]                                          DMA1_Channel1_IRQHandler (stm32f1xx_it.c)
                                                                  │
                                                        HAL_DMA_IRQHandler
                                                                  │
                                    HAL_ADC_ConvHalfCpltCallback / HAL_ADC_ConvCpltCallback
                                                                  │
                                                   process_half(): 32개 평균 → avg_ch[]
                                                                  │  new_data = 1
                                                                  ▼
[main 루프]
  ① new_data면: CCR1 = avg_ch[0] × 3600 / 4096 → TIM1 PWM 듀티 (PA8, 20kHz)
                avg_ch[0] > 2048이면 LD2(PA5) ON
  ② 1초마다:   HT+TC 콜백 횟수 계산 (31~32회면 1kHz 샘플링 정상)
  ③ 250ms마다: UART2로 값 출력 (115200 8N1)
  ④ 매 바퀴:   IWDG 갱신 (1초 넘게 멈추면 리셋)
```

## 시작 순서 (main 함수)

| 순서 | 함수 | 하는 일 |
|---|---|---|
| 1 | `HAL_Init()` | SysTick 1ms, Flash 설정 |
| 2 | 리셋 원인 읽기 | `RCC->CSR.IWDGRSTF` 확인 후 플래그 지움 |
| 3 | `SystemClock_Config()` | HSE 8MHz × 9 = 72MHz |
| 4 | `MX_GPIO_Init` → `MX_DMA_Init` → `MX_ADC1_Init` | DMA를 ADC보다 먼저 초기화해야 함 |
| 5 | `MX_TIM3_Init`, `MX_TIM1_Init`, `MX_USART2_UART_Init` | 타이머, UART 설정 (아직 시작 안 함) |
| 6 | `MX_IWDG_Init` | 이때부터 1초 안에 갱신해야 함 |
| 7 | ADC 보정 → ADC+DMA 시작 → PWM 시작 → **TIM3 시작** | 받는 쪽을 먼저 준비하고, 트리거원(TIM3)은 맨 마지막 |

## 주변장치별 역할

| 주변장치 | 핀 | 설정 | 역할 |
|---|---|---|---|
| ADC1 + DMA1 Ch1 | PA0(A0), PA1(A1) | TIM3_TRGO 트리거, 스캔 2채널, 원형 DMA | 가변저항 전압 1kHz 샘플링 |
| TIM3 | PA6(D12) | PSC 71, ARR 999, TRGO=Update, CH1 토글 | 샘플링 트리거 + 측정용 구형파 |
| TIM1 | PA8(D7) | PSC 0, ARR 3599, PWM1 | 20kHz PWM 출력 |
| USART2 | PA2/PA3 (ST-Link USB) | 115200 8N1 | PC 터미널 출력 |
| GPIO | PA5(D13, LD2) | 출력 | ADC 평균이 2048 초과이면 켜짐 |
| IWDG | - | /32, 1249 | 약 1초 워치독 |

## 진짜 ISR과 콜백의 구분
- **진짜 ISR**: `DMA1_Channel1_IRQHandler`, `SysTick_Handler` (벡터 테이블에 등록된 함수)
- **HAL 콜백**: `HAL_ADC_ConvHalfCpltCallback`, `HAL_ADC_ConvCpltCallback`. ISR 안에서 불리므로 짧게 끝내야 하고, UART 출력은 main에서 한다.

## 공유 변수
`avg_ch[]`, `new_data`, `half_events`, `full_events`는 콜백이 쓰고 main이 읽으므로 `volatile`이다. 출력할 때는 `__disable_irq()`로 잠깐 막고 두 채널을 복사해서, 같은 절반 버퍼에서 나온 값이 되도록 한다.

`new_data`는 main이 확인한 뒤 0으로 지우는데, 그 사이에 콜백이 끼어들면 그 한 번의 알림이 묻힐 수 있다. 이때도 `avg_ch[]`는 이미 새 값이고 32ms 뒤 다음 콜백이 다시 세우므로, 듀티 갱신이 한 번 늦어지는 것 말고는 영향이 없다고 판단해 그대로 두었다.

## 버퍼 처리 (핑퐁 버퍼)

| 이벤트 | DMA가 쓰는 곳 | CPU가 읽는 곳 |
|---|---|---|
| HT (절반 완료) | 뒤 절반 [64..127] | 앞 절반 [0..63] |
| TC (전체 완료) | 앞 절반 [0..63] | 뒤 절반 [64..127] |

절반 = 2채널 × 32스캔 = 64칸 = 32ms. 콜백은 32ms 안에 끝나야 한다 (실제로는 수 µs).
