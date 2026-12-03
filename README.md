# FreeRTOS 자율주행 RC카 (STM32 FreeRTOS RC Car)

STM32F411RE와 FreeRTOS로 만든 2인 팀 RC카 프로젝트입니다. 두 가지 모드를 각각의 펌웨어로 구현했습니다. 자율 주행 모드는 HC-SR04 초음파 센서 3개(왼쪽·앞·오른쪽)로 박스 벽 트랙의 직각 코너를 판단해 스스로 회전하며 주행하고, 수동 주행 모드는 스마트폰 앱의 조이스틱 값을 블루투스(HC-06)로 받아 좌우 바퀴 속도를 정합니다. 버튼·통신·거리 측정·모터 제어를 각각 Task로 나누고, Task 사이는 Message Queue와 Mutex로 연결했습니다. 트랙이 대부분 직각 코너이기 때문에 속도보다 코너를 정확하게 도는 것을 우선했습니다.

- **담당 (이도성):** 자율 주행 설계(주행 상태 머신, 코너 판단·회전·후진 복구), 거리 측정 모듈 설계(HC-SR04 3개, DistTask)
- **팀원 (손승원):** RC카 제어 앱 설계, 블루투스 통신 설계, 연속적인 수동 각도 제어 도입

> 📑 발표 자료: [FreeRTOS_RC_Car.pdf](docs/presentation/FreeRTOS_RC_Car.pdf) · 시연 영상: [자율 주행](docs/presentation/demo_auto.mp4) · [수동 주행](docs/presentation/demo_manual.mp4)

| 자율 주행 | 수동 주행 |
| --- | --- |
| [![자율 주행 시연](docs/images/demo_auto_scenes.jpg)](docs/presentation/demo_auto.mp4) | [![수동 주행 시연](docs/images/demo_manual_scenes.jpg)](docs/presentation/demo_manual.mp4) |

[![개요](docs/images/overview.png)](docs/images/overview.png)

## System Overview

[![HW 구조도](docs/images/hw_architecture.png)](docs/images/hw_architecture.png)

### System Flow

자율 주행 (`RCCar_Auto`)

1. **ButtonTask** → PC1(시작/정지), PC0(TEST MODE) 이벤트를 `btnQue`에 전달
2. **DistTask** → 왼쪽 → 앞 → 오른쪽 → 앞 순서로 센서당 50 ms씩 측정 (한 바퀴 200 ms, 앞은 100 ms마다 갱신)
3. **HC-SR04** → Echo 핀 EXTI에서 TIM2(1 µs) 카운트로 왕복 시간 측정, cm 변환 후 최근 값 저장
4. **MotorTask (10 ms)** → 앞 거리로 직진·감속·정지를 판단하고, 코너에서는 세 센서 값으로 회전 방향 결정
5. **DC 모터 (L298N)** → TIM3 PWM 듀티와 방향 핀으로 좌우 바퀴 구동
6. **LCD (Mutex)** → 1행 주행 상태, 2행 `L / C / R` 거리 표시

수동 주행 (`RCCar_Manual`)

1. **조종 앱** → `X<x>Y<y>*`, `RUN*`, `STOP*` 문자열을 블루투스(9600 bps)로 전송
2. **USART6 RX 인터럽트** → 1바이트씩 버퍼에 저장, `*` 수신 시 완료 플래그
3. **CommTask** → 명령 해석(RUN/STOP 비교, X·Y 추출), LCD 표시 후 `commQueue`로 전달
4. **MotorTask** → 좌 = Y + X, 우 = Y − X로 좌우 속도 계산 후 PWM·방향 출력

## 주요 기능

| 모드 | 동작 | LCD |
| --- | --- | --- |
| RUN (자율) | 직진 → 앞 벽 20 cm 이내 정지 → 측정·판단 → 90° 제자리 회전 → 확인 후 직진 | `RUN : STRAIGHT / MEASURE / TURN L·R / CHECK / REVERSE` |
| TEST | 90° 회전 반복(회전 시간 보정), 3초 직진(좌우 출력 비율 보정) | `TEST PIVOT 90`, `TEST STRAIGHT` |
| 수동 | 조이스틱 X·Y 값으로 좌우 바퀴 속도·방향 연속 제어 | 명령, 좌우 속도 |

| 입력 | 핀 / 경로 | 동작 |
| --- | --- | --- |
| 버튼 PC1 | GPIO | 자율 주행 시작 / 정지 |
| 버튼 PC0 | GPIO | TEST MODE 진입, TEST 안에서 다음 테스트 |
| UART 명령 (자율) | USART2 | `RUN*`, `STOP*`, `SPD<n>*` (직진 속도 변경) |
| 블루투스 명령 (수동) | USART6 · HC-06 | `X<x>Y<y>*`, `RUN*`, `STOP*` |

[![기능 설명](docs/images/function.png)](docs/images/function.png)

## 자율 주행 알고리즘

[![자율 주행 알고리즘](docs/images/auto_algorithm.png)](docs/images/auto_algorithm.png)

| 상태 | 동작 | 다음 상태 |
| --- | --- | --- |
| STRAIGHT | 직진, 앞 ≤ 35 cm면 감속 (400 → 250) | 앞 ≤ 20 cm → STOPPING |
| STOPPING | 정지 후 150 ms 대기, 세 센서의 새 값 확보 | 방향 판단 → TURN / REVERSE / STRAIGHT |
| TURN | 좌우 바퀴를 반대로 ±400, 630 ms 제자리 회전 | 시간 경과 → TURN_CHECK |
| TURN_CHECK | 정지 후 앞 거리 재측정 | 앞 ≥ 20 cm → STRAIGHT, 아니면 다시 판단 |
| REVERSE | −300으로 후진 (최소 150 ms, 앞 10~99 cm 또는 최대 1초) | STOPPING |

방향 판단은 위에서부터 먼저 맞는 조건을 따릅니다.

1. 앞 ≤ 3 cm (벽에 붙음) → 후진
2. 앞 > 20 cm → 직진 복귀
3. 왼쪽 ≥ 20 cm(열림) & 오른쪽 ≤ 15 cm(벽) → 왼쪽 회전, 반대면 오른쪽 회전
4. 좌우 차이 ≥ 3 cm → 더 먼 쪽으로 회전
5. 좌우가 비슷하면 후진 후 다시 판단 (같은 곳에서 최대 2번, 1초 이상 직진하면 횟수 초기화)

## 구현 상세

### ① 초음파 센서 3개 거리 측정 (담당)

센서마다 Trig 핀과 Echo 핀(EXTI)을 따로 두고, TIM2를 1 µs 단위 프리런 카운터로 써서 Echo의 상승·하강 시점 차이로 왕복 시간을 잽니다. 센서 하나를 트리거한 뒤 50 ms를 기다려 결과를 읽어, 앞 센서의 반사음이 옆 센서 측정에 섞이지 않게 했습니다. 무응답이거나 120 cm보다 먼 값은 "멀다"(200)로 통일하고, Echo가 High에 머물러 트리거가 안 되는 경우도 무응답으로 처리해 Task가 멈추지 않게 했습니다.

```c
/* 측정 순서: 왼쪽 -> 앞 -> 오른쪽 -> 앞 (센서당 50ms, 한 바퀴 200ms) */
static const dist_sensor_t meas_order[] = {DIST_LEFT, DIST_CENTER, DIST_RIGHT, DIST_CENTER};

uint16_t cm = (uint16_t)(distTime * 17 / 1000);   // us -> cm (음속 340 m/s, 왕복)
```

앞 센서를 한 바퀴에 두 번 재서 직진 중 가장 중요한 앞 거리를 100 ms마다 갱신합니다. 측정 횟수(`update_cnt`)도 함께 저장해, MotorTask가 정지 후 "멈춘 뒤에 잰 새 값"만 골라 판단할 수 있게 했습니다.

### ② 정지 후 측정·판단 (담당)

달리면서 잰 값은 차체 흔들림과 센서 지연 때문에 코너 판단에 쓰기 어려워, 앞 벽을 만나면 먼저 멈추고 150 ms 뒤에 세 센서가 새로 잰 값(최대 500 ms 대기)으로 방향을 정합니다.

[![코너 시퀀스](docs/images/seq_auto_corner.png)](docs/images/seq_auto_corner.png)

### ③ 직진 보정과 90° 회전 보정 (담당)

조향 없이 좌우 출력 비율만으로 직진하므로, TEST MODE의 3초 직진으로 쏠림을 확인해 좌 100 % / 우 55 %로 맞췄습니다. 90° 회전은 TEST MODE에서 4번 회전했을 때 360°가 되도록 회전 시간을 630 ms로 보정했습니다. 출발 순간에는 듀티 700을 50 ms 동안 주어 정지 마찰을 이기게 했습니다.

[![직진 시퀀스](docs/images/seq_auto_straight.png)](docs/images/seq_auto_straight.png)

### ④ 블루투스 수동 조작

앱이 보내는 문자열을 USART6 1바이트 인터럽트로 모으고, `*`을 받으면 CommTask가 `sscanf(rx_buff, "X%dY%d", ...)`로 X·Y를 꺼내 Queue로 넘깁니다. MotorTask는 좌 = Y + X, 우 = Y − X로 계산해 최대 700으로 제한하고, 실제 PWM 듀티는 바퀴가 구르기 시작하는 값(300)을 더해 출력합니다.

[![블루투스 통신](docs/images/bluetooth.png)](docs/images/bluetooth.png)

[![수동 조작 시퀀스](docs/images/seq_manual.png)](docs/images/seq_manual.png)

### ⑤ FreeRTOS Task 구성

| Task / 객체 | 주기·크기 | 역할 |
| --- | --- | --- |
| MotorTask | 10 ms, 128 words | 주행 상태 머신, 모터 출력, LCD 1행 |
| DistTask | 50 ms × 4, 256 words | 초음파 3개 측정, LCD 2행 |
| ButtonTask | 128 words | 버튼 이벤트 → `btnQue` |
| CommTask | 수동 512 words | UART 명령 해석 → `commQueue` |
| `btnQue`, `commQueue` | 16 × uint32 | Task 간 이벤트·명령 전달 |
| `lcdMutex` | Mutex | 여러 Task의 LCD 동시 접근 보호 |

## 트러블슈팅

### ① 명령을 한 번 보내면 더 이상 명령이 내려지지 않음

[![스택 트러블슈팅](docs/images/trouble_stack.png)](docs/images/trouble_stack.png)

- **현상:** 앱에서 명령을 한 번 보낸 뒤로 RC카가 어떤 명령에도 반응하지 않음
- **원인:** CommTask의 문자열 변환(`sprintf`, `sscanf`)과 LCD 함수 호출에 약 952바이트 스택이 필요한데, 기본값 128 words(512바이트)로 설정되어 스택 부족
- **해결:** CommTask 스택을 512 words(2,048바이트)로 4배 확대

| | Before | After |
| --- | --- | --- |
| CommTask 스택 | 128 words (512 B) | 512 words (2,048 B) |
| 명령 전송 | 첫 명령 이후 무반응 | 정상 동작 |

### ② 조이스틱을 놓아도 차가 멈추지 않음

[![STOP 트러블슈팅](docs/images/trouble_stop.png)](docs/images/trouble_stop.png)

- **현상:** 조이스틱을 놓으면 앱이 `STOP*`을 딱 한 번만 보내는데, 이 한 번이 무시되면 차가 계속 달림
- **해결:** 조이스틱을 놓고 있는 동안 `STOP*`을 계속 보내도록 앱을 변경

| | Before | After |
| --- | --- | --- |
| 조이스틱 해제 시 | `STOP*` 1회 전송 | `STOP*` 연속 전송 |
| 결과 | 간헐적으로 정지 실패 | 항상 정지 |

## 하드웨어

### BOM

| 부품 | 모델/사양 | 수량 | 용도/인터페이스 |
| --- | --- | --- | --- |
| MCU 보드 | NUCLEO-F411RE (100 MHz) | 1 | 메인 제어 |
| 초음파 센서 | HC-SR04 | 3 | 왼쪽·앞·오른쪽 거리 / Trig GPIO, Echo EXTI |
| 모터 드라이버 | L298N | 1 | 좌우 모터 구동 / TIM3 PWM + 방향 GPIO |
| DC 모터 | 기어드 DC 모터 | 4 | 바퀴 구동 (좌 2, 우 2) |
| 블루투스 | HC-06 | 1 | 앱 통신 / USART6, 9600 bps |
| LCD | 16×2 Character LCD (I2C) | 1 | 상태·거리 표시 / I2C1 |
| 버튼 | Tact Switch | 2 | 시작/정지, TEST MODE |
| LED | - | 4 | 이동 방향 표시 (수동 조작) |
| 배터리 | 18650 | 2 | 전원 |

### Pin Map

| 기능 | 핀 | 설정 |
| --- | --- | --- |
| HC-SR04 왼쪽 Trig / Echo | PA8 / PB10 | GPIO Output / EXTI10 |
| HC-SR04 앞 Trig / Echo | PB4 / PB5 | GPIO Output / EXTI9_5 |
| HC-SR04 오른쪽 Trig / Echo | PA10 / PB3 | GPIO Output / EXTI3 |
| 모터 방향 | PA5, PA6, PA7, PB6 | GPIO Output |
| 모터 PWM | PC6 (CH1), PC8 (CH3) | TIM3 PWM |
| 버튼 | PC0 (TEST), PC1 (RUN/STOP) | GPIO Input |
| LED ×4 | PC10, PC11, PC12, PC3 | GPIO Output |
| LCD | PB8 (SCL), PB9 (SDA) | I2C1 |
| 블루투스 HC-06 | PA11 (TX), PA12 (RX) | USART6, 9600 bps |
| PC 명령 (자율) | PA2, PA3 | USART2, 115200 bps |

[![보드 핀 배치](docs/images/pinmap.png)](docs/images/pinmap.png)

### Timer & Interrupt

| 타이머 / 인터럽트 | 설정 | 역할 |
| --- | --- | --- |
| TIM2 | PSC 100-1 → 1 µs, 32-bit 프리런 | 초음파 Echo 시간 측정 |
| TIM3 | PSC 100-1, ARR 1000-1 → 1 kHz PWM | 좌우 모터 속도 |
| TIM10 | HAL time base | FreeRTOS 사용으로 SysTick 대신 HAL tick |
| EXTI3, EXTI9_5, EXTI15_10 | Echo 양 에지 | 센서별 `HCSR04_echoISR()` |
| USART2 / USART6 RX | 1바이트 수신 인터럽트 | 명령 문자열 수신 |

## 소프트웨어 구조

[![SW 구조도](docs/images/sw_architecture.png)](docs/images/sw_architecture.png)

```
STM32_FreeRTOS_RC_Car/
├── RCCar_Auto/Core/Src/                 # 자율 주행 펌웨어
│   ├── main.c  freertos.c  tim.c  usart.c  i2c.c  gpio.c
│   ├── ap/
│   │   ├── message.c                    # Queue 메시지 정의
│   │   └── task/
│   │       ├── motor_control_task/      # 주행 상태 머신 (담당)
│   │       ├── Dist_task/               # 초음파 3개 측정 (담당)
│   │       ├── button_task/
│   │       └── comm_task/
│   ├── driver/
│   │   ├── HCSR04/                      # Echo EXTI + TIM2 측정 (담당)
│   │   ├── dc_motor/  lcd/  button/
│   └── common/delay/
├── RCCar_Manual/Core/Src/               # 블루투스 수동 주행 펌웨어
│   ├── main.c  freertos.c  ...
│   ├── ap/task/
│   │   ├── comm_task/                   # 블루투스 문자열 해석
│   │   ├── motor_control_task/
│   │   └── button_task/
│   └── driver/
│       ├── DC_Motor/  lcd/  button/
└── docs/
    ├── images/
    └── presentation/                    # 발표 PDF, 시연 영상
```

두 펌웨어 모두 `Core/Src` 소스만 정리되어 있어 CubeIDE 프로젝트 파일(`.ioc`, `Core/Inc`, `Drivers/`, `Middlewares/`)은 포함되어 있지 않습니다.

## 결론 및 고찰

- 배운 점
  - 초음파 센서로 트랙을 유연하게 통과하려 했지만, 센서 위치와 회전할 때 차체 무게중심에 따라 회전각이 달라지는 등 이론과 달라서 테스트와 수정을 반복하며 보정해야 했음 (이도성)
  - 양쪽 대각선 거리를 재는 방식은 직각 코너 위주 트랙에 비효율적이었고, 자율 주행 로직은 코스 형태를 고려해 설계해야 함 (손승원)

## 빌드 및 실행

1. STM32CubeIDE에서 NUCLEO-F411RE + FreeRTOS(CMSIS-RTOS v1) 프로젝트를 만들고 위 Pin Map·Timer 설정과 Task·Queue·Mutex를 구성합니다.
2. 자율 주행은 `RCCar_Auto/Core/Src`, 수동 주행은 `RCCar_Manual/Core/Src`를 프로젝트에 덮어쓰고 빌드합니다.
3. 자율 주행: 트랙에 놓고 PC1 버튼(또는 UART `RUN*`)으로 출발, PC0 버튼으로 TEST MODE에 들어가 회전·직진을 보정합니다.
4. 수동 주행: 스마트폰을 HC-06과 페어링하고 조종 앱의 조이스틱으로 조작합니다.

## 개발 환경

NUCLEO-F411RE · STM32CubeMX / STM32CubeIDE · FreeRTOS (CMSIS-RTOS v1) · C (HAL)
