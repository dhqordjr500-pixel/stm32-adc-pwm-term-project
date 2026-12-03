# STM32 ADC-PWM-UART Term Project

가변저항 전압을 1kHz로 샘플링(ADC+DMA)해서 20kHz PWM 듀티를 제어하고, 결과를 UART로 출력하는 Nucleo-F103RB 프로젝트.

## 스펙

| 항목 | 값 |
|---|---|
| 보드 | Nucleo-F103RB (STM32F103RB), 72MHz (HSE 8MHz × 9) |
| ADC | 2채널(PA0, PA1), TIM3 트리거 1kHz, DMA 원형 버퍼 |
| PWM | TIM1 CH1 (PA8), 20kHz, PSC 0 / ARR 3599 |
| UART | USART2 (PA2/PA3), 115200 8N1 |
| 주변장치 | GPIO(LD2), DMA, IWDG(약 1s) |
| 측정용 출력 | TIM3 CH1 (PA6), 500Hz 토글 = 샘플링 시점 |
| 시뮬레이션 | Proteus (STM32F103C8 모델) |
| 측정 | Analog Discovery 2 (WaveForms) |

## 동작 요약
1. TIM3가 1ms마다 ADC 변환을 시작하고, DMA가 결과를 128칸 버퍼에 쌓는다.
2. 버퍼가 절반 찰 때마다(32ms) 콜백이 채널별 평균을 낸다.
3. main 루프가 CH0 평균으로 PWM 듀티를 정하고 (`CCR1 = ADC × 3600 / 4096`), 절반 이상이면 LD2를 켠다.
4. 250ms마다 UART로 ADC 값, 전압, 듀티, 초당 콜백 횟수를 출력한다.
5. IWDG가 1초 안에 갱신되지 않으면 리셋하고, 부팅 시 리셋 원인을 출력한다.

UART 출력 예:
```
[RESET] power-on / reset button
SYSCLK=72000000 Hz, ADC 1kHz x2ch / PWM 20kHz / UART 115200
CH0=2047 (1649mV) CH1=   3  DUTY= 49.9%  CB=31/s
```

## 시연 동영상
(YouTube 일부공개 링크)

## 빌드
PlatformIO: `pio run` (업로드 `pio run -t upload`, 모니터 `pio device monitor`)

## 문서
- [코드 흐름](docs/01_code_flow.md)
- [예제에서 바뀐 점](docs/02_changes_from_example.md)
- [Proteus · AD2 측정 가이드](docs/03_proteus_ad2_guide.md)

## 출처
교수님 제공 예제 `04_ADC_DMA_TimTrigger`를 기반으로 수정. 수정 과정에 AI(Claude)를 사용했으며, 변경 내용은 커밋 기록과 `docs/02_changes_from_example.md`에 정리.
