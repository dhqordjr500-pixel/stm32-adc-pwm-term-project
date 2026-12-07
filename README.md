# STM32 ADC-PWM-UART Term Project

입력 전압을 1kHz로 샘플링(ADC + DMA)해서 20kHz PWM 듀티를 제어하고, 결과를 UART로 출력하는 Nucleo-F103RB 프로젝트.

## 시연 동영상
- YouTube: https://youtu.be/Gig7Iw0cZr8 — 공개 방식: **전체 공개**
- 3분 40초: 설계 설명 → Proteus 시뮬레이션 → 실보드·AD2 측정 → 디버깅 → IWDG

## 스펙

| 항목 | 설정 |
|---|---|
| 보드 | Nucleo-F103RB (STM32F103RB), SYSCLK 72MHz = HSE 8MHz(BYPASS) × 9 |
| ADC (필수) | ADC1 2채널 (PA0, PA1), TIM3 TRGO 트리거 **1kHz**, 55.5 cycles, 12bit |
| PWM (필수) | TIM1 CH1 (PA8), **20kHz** = 72MHz / ((PSC 0 + 1) × (ARR 3599 + 1)) |
| UART (필수) | USART2 (PA2/PA3, ST-Link USB), **115200 8N1** |
| 샘플링 타이머 | TIM3: 72MHz / ((PSC 71 + 1) × (ARR 999 + 1)) = 1kHz, CH1 토글 → PA6 500Hz (측정용) |
| 후보 장치 ① DMA | DMA1 Ch1, 원형 모드, 128칸 (절반 = 32ms) |
| 후보 장치 ② IWDG | /32, RLR 1249 → (1249 + 1) × 32 / 40kHz = 1.0s |
| 후보 장치 ③ GPIO | LD2 (PA5), ADC 평균이 2048 초과이면 ON |
| 시뮬레이션 | Proteus, STM32F103C8 모델, HSI 64MHz 빌드 (`proteus` 환경) |
| 측정 | Analog Discovery 2 (WaveForms Scope, Wavegen) |

## 동작 요약
1. TIM3가 1ms마다 ADC1을 트리거하고, DMA가 결과를 128칸 원형 버퍼에 쌓는다. CPU 개입이 없어 샘플 간격이 타이머 정밀도로 고정된다.
2. 버퍼가 절반 찰 때마다(32ms) 콜백이 채널별 평균을 낸다.
3. main 루프가 CH0 평균으로 PWM 듀티를 정하고 (`CCR1 = ADC × 3600 / 4096`), 평균이 2048을 넘으면 LD2를 켠다.
4. 250ms마다 ADC 값, 전압, 듀티, 초당 콜백 횟수를 UART로 출력한다.
5. IWDG가 1초 안에 갱신되지 않으면 리셋하고, 부팅 시 리셋 원인을 출력한다.

```
[RESET] power-on / reset button
SYSCLK=72000000 Hz, ADC 1kHz x2ch / PWM 20kHz / UART 115200
CH0=2214 (1784mV) CH1=2036  DUTY= 54.0%  CB=31/s
```

## 회로
- 실보드 배선도 (Nucleo–AD2): [`docs/wiring_diagram.png`](docs/wiring_diagram.png)
- Proteus 회로: `STM32F103R_ArduinoPinmap.pdsprj` (STM32F103C8 모델, 펌웨어는 `.pio/build/proteus/firmware.elf` 상대경로)

![배선도](docs/wiring_diagram.png)

## 측정 결과

| 항목 | 계산 | Proteus (64MHz 빌드) | 실보드 (AD2·시리얼) |
|---|---|---|---|
| SYSCLK | 72MHz | 64MHz | `SYSCLK=72000000 Hz` |
| PWM 주파수 | 20kHz | 1주기 50µs → 20kHz | **20.000kHz** |
| 샘플링 주기 | 1ms (PA6 500Hz) | 콜백 31~33회/s | PA6 **500.00Hz** |
| DMA 콜백 | 31.25회/s | 31~33회/s | 31~32회/s |
| 듀티 | ADC / 4096 | RV1 46% → 45.9% | Wavegen 입력에 따라 8~97% |
| IWDG | 1.0s | - | PA5 HIGH 폭 **1.055s** (실제 LSI ≈ 37.9kHz) |
| 실험: TIM3 PSC 63 | PA6 562.5Hz | - | PA6 **562.48Hz**, 콜백 35회/s |

| 배선 | AD2: PWM 20.000kHz, PA6 499.99Hz |
|---|---|
| ![배선](screenshot/06_wiring.jpg) | ![AD2](screenshot/11_scope_sampling_500hz.png) |
| **실보드 시리얼** | **Proteus 오실로스코프 (PWM)** |
| ![시리얼](screenshot/01_serial_72mhz.png) | ![Proteus](screenshot/15_proteus_scope_pwm.png) |

## 디버깅 (AD2)

| 프로브 −선 오결선: 0 ~ −3.3V로 뒤집힘 | 1−·2−를 GND로 옮긴 뒤 |
|---|---|
| ![오결선](screenshot/21a_debug_probe_minus_wrong.png) | ![수정](screenshot/10_scope_duty_high.png) |
| **실험: PSC 63 그대로 → PA6 562.48Hz** | **IWDG 타임아웃: PA5 HIGH 1.055s** |
| ![PSC63](screenshot/20_exp_psc63_scope_562hz.png) | ![IWDG](screenshot/22_iwdg_pulse_width.png) |

증상 → 가설 → 확인 → 원인 → 조치 기록은 보고서 5장에 있다 (총 6건, AD2 4건).

사진 전체는 [`screenshot/`](screenshot/) 폴더에 있다.

## 빌드
PlatformIO (VS Code) → PROJECT TASKS → 환경 선택 → Build / Upload

| 환경 | 용도 |
|---|---|
| `nucleo_f103rb` | 실보드 (기본) |
| `proteus` | Proteus용, `.pio/build/proteus/firmware.elf`를 MCU의 Program File로 지정 |
| `exp_psc63` | 실험: 예제의 TIM3 PSC 63 재현 (PA6 562.5Hz) |
| `exp_iwdg` | 실험: IWDG 타임아웃 측정 (PA5 HIGH 펄스 폭) |

시리얼 포트는 자동 감지한다. 안 잡히면 `platformio.ini`에 `monitor_port = COMx`를 PC에 맞게 추가한다.

## 문서
- [코드 흐름](docs/01_code_flow.md)
- [예제에서 바뀐 점](docs/02_changes_from_example.md)
- [Proteus · AD2 측정 가이드](docs/03_proteus_ad2_guide.md)

## 출처와 AI 활용
교수님 제공 예제 `04_ADC_DMA_TimTrigger`를 기반으로 수정했다. 첫 커밋이 예제 원본이고, 과제 사양으로 바꾼 코드는 AI(Claude)로 작성한 뒤 git diff로 변경점을 확인했다. 변경 내용은 커밋 기록과 [`docs/02_changes_from_example.md`](docs/02_changes_from_example.md)에 정리했다.
