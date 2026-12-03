# Proteus 시뮬레이션 · AD2 측정 가이드

## 1. 빌드
PlatformIO에서 Build → `.pio/build/nucleo_f103rb/firmware.elf` 생성

## 2. Proteus 시뮬레이션
교수님 파일 `STM32F103R_ArduinoPinmap.pdsprj` 사용 (안의 MCU 모델은 STM32F103C8. 쓰는 핀은 C8에도 다 있음)

1. MCU 더블클릭 → **Program File**에 `firmware.elf` 지정
2. 연결
   - PA0: 가변저항(POT-HG) 가운데 다리, 양 끝은 3.3V / GND
   - PA1: GND에 연결하거나 가변저항 하나 더
   - PA2(TX): **Virtual Terminal** RXD, 115200 8N1
   - PA8: **Oscilloscope** A 채널 (PWM)
   - PA6: Oscilloscope B 채널 (샘플링 모니터)
   - PA5: LED + 저항
3. 실행해서 가변저항을 돌리면 터미널 DUTY 값과 오실로스코프 펄스 폭이 같이 바뀌는지 확인
4. 캡처할 것: 회로 전체, 터미널 출력, 오실로스코프 파형

> 시뮬레이션에서 LED가 빠르게 깜빡이기만 하고 터미널에 아무것도 안 나오면, HSE 클럭 설정에서 막힌 것. 이 내용도 디버깅 기록으로 남길 것.

## 3. AD2 실측 (WaveForms)
**GND는 꼭 보드 GND와 AD2 GND(검정)를 먼저 연결.**

| 측정 | AD2 연결 | 도구 | 기대값 |
|---|---|---|---|
| PWM 주파수·듀티 | Scope CH1 (1+) → PA8 (D7) | Scope → Measure: Frequency, Duty | 20.00kHz, 듀티는 가변저항 따라 0~100% |
| 샘플링 주기 | Scope CH2 (2+) → PA6 (D12) | Scope → Measure: Frequency / 커서 | 500Hz 구형파, 에지 간격 1.000ms = 1kHz 샘플링 |
| UART 프레임 | Logic DIO0 → PA2 | Logic → + → UART, 115200, 8N1 | 비트 폭 8.68µs, 디코딩 결과가 터미널 문자열과 같음 |
| 입력 신호 (선택) | Wavegen W1 → PA0 (가변저항 대신) | Wavegen: Sine 1Hz, Offset 1.65V, Amp 1.5V | 듀티가 1초 주기로 오르내림 |

- PA2는 기본 설정에서 아두이노 D1 핀에 연결돼 있지 않음. 모포 헤더(CN10)의 PA2 핀에 물릴 것 (보드 핀맵에서 위치 확인).
- **Wavegen은 0~3.3V를 절대 넘기지 말 것** (Offset 1.65V + Amp 1.5V = 최대 3.15V). 넘으면 MCU가 상할 수 있음.

## 4. 디버깅 기록 아이디어 (가산점: AD2로 원인 확인)
일부러 문제를 만들고 AD2로 원인을 찾는 과정을 캡처하면 됨. 커밋도 따로 남길 것.

1. **클럭 불일치**: TIM3 PSC를 예제 값 63으로 되돌리면 PA6이 500Hz가 아니라 562.5Hz → 샘플링이 1.125kHz로 틀어진 걸 AD2로 발견 → PSC 71로 수정
2. **MOE 누락**: `HAL_TIM_PWM_Start` 대신 `TIM1->CCER |= TIM_CCER_CC1E; TIM1->CR1 |= TIM_CR1_CEN;`만 하면 PA8 출력이 없음 → TIM1이 고급 타이머라 BDTR.MOE 필요한 걸 확인
3. **IWDG 리셋**: 루프에 `HAL_Delay(1500)`을 넣으면 터미널에 `[RESET] by IWDG`가 반복됨 → 블로킹 지연이 워치독을 넘긴 원인 확인
