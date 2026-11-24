# QNX 해커톤: Raspberry Pi 5 실시간 제어 실험

Raspberry Pi 5에서 QNX 8.0과 Linux(PREEMPT_RT 포함)의 카메라→추론→서보 제어 루프 지연을 비교하는 프로젝트예요.

## 현재 구성

| 매체 | OS | 접속 |
| --- | --- | --- |
| microSD 128 GB | QNX SDP 8.0 Quick Start Target Image (rpi5, 2026-09-02) | `ssh qnxuser@qnxpi.local` |
| NVMe SSD | Raspberry Pi OS (64-bit, Desktop) | `ssh <사용자>@rpi5-linux.local` |

부트로더 `BOOT_ORDER=0xf461`: SD를 꽂으면 QNX, 빼면 SSD의 Linux로 부팅해요.

## 가이드

1. [호스트와 QNX SDP 설치](docs/01-host-sdp-setup.md): WSL2 호스트, myQNX 라이선스, QSC, SDP 8.0.5, Hailo 패키지 확인, 툴체인 검증
2. [Pi 5 듀얼 부팅 (SSD Linux + SD QNX)](docs/02-rpi5-dual-boot.md): SSD에 Raspberry Pi OS 설치, 부팅 순서, QNX 이미지 생성과 SD 기록
3. [추론·카메라·액추에이터 구성](docs/03-hardware-inference.md): 경로 A(Pi 5 CPU TFLite) / 경로 B(OpenMV 오프로드), PCA9685 서보, 배선
4. [QNX vs Linux 비교 실험 계획](docs/04-comparison-plan.md): 비교 조건, PREEMPT_RT 커널, 공정성 통제

원본 작업 문서: Claude Docs "QNX SDP 8.0 설치 가이드 (Pi 5 + Hailo 확인)"
