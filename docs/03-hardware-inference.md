# 3. 추론·카메라·액추에이터 구성

Hailo-8 QNX 드라이버는 해커톤 기간 안에 공개되지 않아요(11월 23일 QNX Discord 답변). 추론은 Pi 5 CPU의 TFLite를 기본으로 하고, OpenMV N6/AE3 오프로드를 두 번째 실험 조건으로 둬요.

```mermaid
flowchart LR
  subgraph A[경로 A]
    CAM[Pi Camera Module 3] -->|CSI| QSF[QSF 카메라] --> TFL[TFLite 추론<br/>Pi 5 CPU]
  end
  subgraph B[경로 B]
    OMV[OpenMV N6/AE3<br/>카메라 + NPU] -->|UART 검출 결과| RM[/dev/vision<br/>리소스 매니저/]
  end
  TFL --> CTRL[제어 프로세스]
  RM --> CTRL
  CTRL -->|I2C| PCA[PCA9685] -->|PWM| SERVO[팬·틸트 서보]
```

두 경로 모두 같은 제어 프로세스로 들어가서, 비교할 때 바뀌는 건 추론 위치뿐이에요.

## 경로 A: Pi 5 CPU에서 TFLite (기본)

- 출발점은 QNX [AI Camera App](https://gitlab.com/qnx/projects/ai-camera-app) (QSF + TFLite, Apache 2.0).
- README의 크로스 컴파일 절차로 빌드해요. 셀프호스트 빌드 패키지는 아직 다 공개되지 않았을 수 있어요.
- 저장소가 2025년 4월에 만들어져 Pi 5 지원(2026년 1월)보다 앞서요. 8.0.5·Pi 5용 수정이 필요할 수 있어요.
- 추론 프로세스는 낮은 우선순위 + sporadic scheduling 예산으로 돌리고, HAM이 감시해요.

## 경로 B: OpenMV로 추론 오프로드

- OpenMV가 카메라와 NPU 추론을 맡고, 검출 결과(좌표, 신뢰도, 타임스탬프)만 UART로 Pi 5에 보내요.
- QNX 수신부는 리소스 매니저로 감싸 `/dev/vision`으로 노출해요.
- 연결은 OpenMV 하드웨어 UART → Pi 5 GPIO UART. QNX의 OpenMV USB 가상 COM 인식은 미확인이에요.

| 보드 | NPU | YOLO 속도 | 특징 | 용도 |
| --- | --- | --- | --- | --- |
| [OpenMV N6](https://docs.openmv.io/openmvcam/quickref/openmv-n6.html) | 600 GOPS INT8 | 30 FPS | 1 MP 글로벌 셔터, 모듈 교체 | 기본 추천 |
| [OpenMV AE3](https://docs.openmv.io/openmvcam/quickref/openmv-ae3.html) | 204 + 46 GOPS | 25 FPS | 30×30 mm, ToF·IMU | 머리 장착 데모 |

## 액추에이터: Pi 5 + I2C 서보 드라이버

- Pi 5가 I2C로 PCA9685에 각도를 쓰고, PWM은 PCA9685가 하드웨어로 만들어요.
- QNX Pi 5 BSP에는 I2C 드라이버 `i2c-dwc-rpi5`가 있어요 ([BSP 문서](https://www.qnx.com/developers/docs/BSP8.0/com.qnx.doc.bsp_raspberrypi.bcm2712.rpi5_8.0/topic/driver_commands.html)).
- 추적에는 팬·틸트 서보 2개만 쓰고 나머지 축은 고정해요.
- Pi 5 GPIO 직접 PWM은 보류해요. 하드웨어 PWM 지원 미확인, 소프트웨어 PWM은 측정할 지터와 섞여요.

**Adafruit CRICKIT HAT 대안:** seesaw 펌웨어가 서보 4채널을 하드웨어 타이머로 구동해요. Adafruit 라이브러리는 Linux Python이라 QNX에서는 seesaw I2C 명령을 C로 직접 써야 해요. 서보 전원은 CRICKIT 5V DC 잭 ([Adafruit 가이드](https://learn.adafruit.com/adafruit-crickit-hat-for-raspberry-pi-linux-computers)).

## 카메라 선택

| 카메라 | 연결 | QNX에서 | 판단 |
| --- | --- | --- | --- |
| Raspberry Pi Camera Module 3 | CSI (CAM/DISP0) | QSTI 공식 지원 | 경로 A에 필요 |
| Arducam 16MP | CSI | 미확인 | QSF로 잡히는지 테스트 |
| Arducam OV7675 | 병렬(DVP) | 드라이버 없음 | 제외 |
| OpenMV N6 / AE3 | UART | 시리얼만 읽으면 됨 | 경로 B |

## 배선 주의

- PCA9685 VCC는 Pi 5 3.3V, SDA·SCL은 Pi 5 I2C 핀. 3.3V 로직이라 레벨 시프터 불필요.
- 서보 전원(V+)은 별도 5~6V 전원. Pi 5의 5V 핀에서 끌어오지 않아요.
- OpenMV, Pi 5, PCA9685, 서보 전원의 GND는 공통으로 묶어요.
- OpenMV N6 I/O는 5V 비허용 ([N6 문서](https://docs.openmv.io/openmvcam/quickref/openmv-n6.html)).
- Pi 5는 로봇 몸체 밖에 두고 서보 케이블만 연결해요.
