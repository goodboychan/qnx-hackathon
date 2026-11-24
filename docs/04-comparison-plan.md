# 4. QNX vs Linux 비교 실험 계획

같은 Pi 5, 같은 카메라·서보·배선에서 부팅 매체만 바꿔 OS를 비교해요 ([듀얼 부팅](02-rpi5-dual-boot.md)).

## 비교 조건

| 조건 | 커널 | 의미 |
| --- | --- | --- |
| QNX | QNX 8.0 | 본 실험 |
| Linux 기본 | Raspberry Pi OS 기본 커널 | 일반적인 기준선, 추가 작업 없음 |
| Linux RT | PREEMPT_RT 커널 | Linux를 실시간용으로 최대한 맞춘 경우 |

추론 위치 조건과 곱해서 돌려요.
- **A1:** Pi 5 CPU 추론. 추론과 제어 루프가 CPU를 두고 경쟁해요.
- **B1:** OpenMV 오프로드. CPU 경쟁은 없고, 링크 지연과 오래된 검출이 변수예요.

## PREEMPT_RT 커널

PREEMPT_RT는 커널 6.12부터 메인라인이라 패치 없이 설정만 켜면 돼요.

1. 먼저 패키지가 있는지 확인: `apt search rt | grep linux-image` (`linux-image-rpi-v8-rt` 언급이 있으나 미확인)
2. 없으면 `raspberrypi/linux`의 `rpi-6.12.y` 이상 브랜치를 `KERNEL=kernel_2712`, `CONFIG_PREEMPT_RT=y`로 빌드해요.
3. 빌드는 **GX10**에서 해요. 같은 aarch64라 크로스 컴파일 없이 빠르게 빌드돼요.

참고: [Raspberry Pi Forums: Applying PREEMPT_RT in 2026?](https://forums.raspberrypi.com/viewtopic.php?t=396623), [PREEMPT_RT on Pi 5 빌드 가이드](https://ohyaan.github.io/tips/real-time_robotics__building_and_configuring_a_preempt_rt_kernel_on_raspberry_pi_5/), [LinuxCNC Pi OS RT cookbook](https://forum.linuxcnc.org/9-installing-linuxcnc/55048-raspberry-pi-os-preempt-rt-6-13-kernel-cookbook), [kdoren/linux releases](https://github.com/kdoren/linux/releases)

## 공정성 통제

- **같은 코드:** 제어 루프는 POSIX C 하나. `SCHED_FIFO`, 같은 우선순위, `mlockall`. 시간 측정만 `#ifdef __QNX__`로 분기 (QNX `ClockCycles()`, Linux `clock_gettime(CLOCK_MONOTONIC)`).
- **같은 클럭:** CPU 클럭 고정, 액티브 쿨러로 스로틀링 방지, 실험마다 SoC 온도 기록.
- **같은 부하:** 추론 부하와 배경 부하(stress 등)를 똑같이. Linux의 `isolcpus`·IRQ 고정은 별도 조건으로 표시.
- **외부 측정 (권장):** 제어 루프마다 GPIO를 토글하고 로직 분석기나 다른 보드로 재요. OS가 자기 지연을 스스로 잴 때의 측정 방식 차이를 없애요.
- **화면 끄기:** Linux는 측정 시 콘솔 부팅(Desktop 프로세스 제외).
- **카메라 경로 주의:** 경로 A는 QNX(QSF)와 Linux(libcamera)의 카메라 스택이 달라 드라이버 차이가 섞여요. 경로 B(OpenMV → UART)는 입력이 완전히 같아서 **OS 비교의 주 실험으로 더 깔끔해요.**
