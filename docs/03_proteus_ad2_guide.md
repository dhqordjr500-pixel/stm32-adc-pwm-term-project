# Proteus 시뮬레이션 · AD2 측정 가이드

## 1. 빌드 환경 (PlatformIO)

| 환경 | 용도 | 펌웨어 위치 |
|---|---|---|
| `nucleo_f103rb` | 실보드 (HSE 72MHz) | `.pio/build/nucleo_f103rb/firmware.elf` |
| `proteus` | Proteus 시뮬레이션 (HSI 64MHz) | `.pio/build/proteus/firmware.elf` |
| `exp_psc63` | 실험 A: 예제의 TIM3 PSC 63 재현 | 실보드에 Upload |
| `exp_iwdg` | 실험 B: IWDG 타임아웃 측정 | 실보드에 Upload |

VS Code PlatformIO 사이드바 → PROJECT TASKS → 환경 이름 → General → Build / Upload

> 시리얼 포트(`monitor_port`)는 자동 감지한다. 안 잡히면 `platformio.ini`의 `[env:nucleo_f103rb]`에 `monitor_port = COMx`를 PC에 맞게 추가한다.

## 2. Proteus 시뮬레이션

교수님 파일 `STM32F103R_ArduinoPinmap.pdsprj` 사용. 안의 MCU 모델은 **STM32F103C8**이고, 이 프로젝트가 쓰는 핀(PA0, PA1, PA2, PA3, PA5, PA6, PA8)은 C8에도 모두 있다.

**왜 따로 빌드하나**: Proteus에는 Nucleo의 ST-Link가 공급하는 8MHz 외부 클럭이 없어서, HSE BYPASS 설정이면 클럭 초기화가 실패하고 Error_Handler(LD2 깜빡임)로 빠진다. `proteus` 환경은 `-DSIM_PROTEUS`로 빌드되어 HSI/2 × 16 = 64MHz를 쓰고, TIM3 PSC 63, TIM1 ARR 3199로 바꿔서 1kHz / 20kHz를 유지한다.

1. `proteus` 환경을 Build
2. MCU(U2) 더블클릭 → **Program File** = `.pio/build/proteus/firmware.elf`
3. 회로 (템플릿에 이미 있음 + 추가한 것)
   - RV1 → AD0 = PA0 (CH0), RV2 → AD1 = PA1 (CH1)
   - 가상 터미널: TXD = IO1 = PA2, **Baud Rate 115200**, 8N1
   - 가상 오실로스코프: A = IO13 (PA5, LED), **B = PA6** (샘플링 모니터), **C = PA8** (PWM)
4. ▶ 실행. 창이 안 뜨면 Debug 메뉴 → Virtual Terminal / Digital Oscilloscope
5. 오실로스코프: 채널 B, C **2V/div**, Horizontal **20µs/div**(PWM) 또는 **1ms/div**(PA6), Trigger Source **C**, Level 0~2
6. 정상: 터미널에 `SYSCLK=64000000 Hz`, RV1을 바꾸면 DUTY와 분홍(C) 펄스 폭이 같이 바뀜

## 3. AD2 실측 (WaveForms)

**GND를 먼저 연결한다.** 아두이노 헤더가 암(female)이라 AD2 선을 바로 꽂을 수 없으면, 보드 양옆의 모포 헤더(수 핀)를 쓴다. 모포 헤더는 ST-LINK 쪽 끝이 1번이다.

| AD2 선 | 보드 핀 | 모포 헤더 |
|---|---|---|
| GND (검정) | GND | CN7 20번 |
| 1+ (주황) | PA8 (D7) | CN10 23번 |
| 1− (주황/흰) | GND | CN7 8번 |
| 2+ (파랑) | PA6 (D12) — 실험 B에서는 PA5 (D13) | CN10 13번 / 11번 |
| 2− (파랑/흰) | GND | CN10 9번 |
| W1 (노랑) | PA0 (A0) | CN7 28번 |

V+ (빨강), V− (흰색) 전원선은 쓰지 않는다.

### 측정 항목

| 측정 | 설정 | 기대값 |
|---|---|---|
| PWM 주파수·듀티 | Scope CH1, 20µs/div, Measure: Frequency, PosDuty | 20.000kHz, 듀티는 입력 따라 변함 |
| 샘플링 주기 | Scope CH2 (PA6), 1ms/div, Measure: Frequency | 500Hz (에지 간격 1ms = 1kHz 샘플링) |
| 입력 신호 | Wavegen W1: Sine 0.5Hz, Amplitude 1.5V, Offset 1.65V | 0.15~3.15V. **3.3V를 넘기지 않는다** |
| UART | PC 시리얼 모니터 115200 | `CH0=... DUTY=... CB=31/s` |

### 실험 A: TIM3 분주 오류 재현 (`exp_psc63`)
- 예제(64MHz)의 PSC 63을 72MHz에 그대로 쓰면 72MHz / 64 / 1000 = 1.125kHz → PA6 **562.5Hz**
- `exp_psc63` Upload → CH2 측정 → `nucleo_f103rb` Upload → 500Hz로 돌아오는지 확인

### 실험 B: IWDG 타임아웃 측정 (`exp_iwdg`)
- 5초 뒤 IWDG 갱신을 멈추는 순간 LD2(PA5)를 HIGH로 만들고, 리셋되면 GPIO가 초기화되어 LOW가 된다 → **PA5 HIGH 펄스 폭 = 실제 IWDG 타임아웃**
- 2+를 PA5로 옮기고 `exp_iwdg` Upload → Trigger CH2 Rising, **200ms/div**, Measure: **PosWidth**
- 기대값: 계산 1.0s, LSI 오차(30~60kHz)로 0.67~1.33s. 측정값으로 실제 LSI 주파수 = 40kHz × 1.0s / 측정값
- 끝나면 `nucleo_f103rb`로 다시 Upload
