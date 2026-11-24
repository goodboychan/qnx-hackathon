# 2. Pi 5 듀얼 부팅: SSD에 Linux, SD에 QNX

QNX 공식 Pi 5 이미지(QSTI)는 SD 카드 부팅만 지원해요. 그래서 NVMe SSD에는 비교용 Linux를, SD 카드에는 QNX를 두고 카드를 꽂았다 빼서 OS를 바꿔요. 하드웨어와 배선이 그대로라 OS 비교가 깔끔해요.

| SD 카드 | 부팅되는 OS | 접속 |
| --- | --- | --- |
| 꽂음 | QNX | `ssh qnxuser@qnxpi.local` (초기 비밀번호 `qnxuser`) |
| 뺌 | Raspberry Pi OS (SSD) | `ssh <사용자>@rpi5-linux.local` |

## A. SSD에 Raspberry Pi OS 설치 (SD 카드 경유) ✅ 완료

### 1. SD 카드에 Raspberry Pi OS 굽기 (Windows)
Raspberry Pi Imager에서:
- 기기: Raspberry Pi 5
- OS: **Raspberry Pi OS (64-bit)** (Desktop, 시연 화면용)
- 저장소: 128 GB SD 카드
- OS 커스터마이즈 "예": 호스트 이름 `rpi5-linux`, 사용자/비밀번호, SSH 사용, (필요하면) Wi-Fi

### 2. SD로 부팅하고 기본 설정
```bash
sudo apt update && sudo apt full-upgrade -y
sudo rpi-eeprom-update -a            # 부트로더 최신화 (QSTI 설치 문서도 요구)
sudo reboot
lsblk                                # nvme0n1 이 보여야 함
```
- `nvme0n1`이 안 보이면 `/boot/firmware/config.txt` 끝에 `dtparam=pciex1`을 넣고 재부팅해요.
- 공식 M.2 HAT+가 아닌 어댑터면 `sudo rpi-eeprom-config --edit`에 `PCIE_PROBE=1`을 추가해요.

### 3. 부팅 순서
```bash
sudo rpi-eeprom-config --edit
#   BOOT_ORDER=0xf461   ← 오른쪽부터 SD(1) → NVMe(6) → USB(4)
```

### 4. SD → SSD 복제
Desktop: 메뉴 → 보조프로그램 → **SD Card Copier**
- Copy From: SD(`mmcblk0`), Copy To: NVMe SSD
- **New Partition UUIDs 체크** (SD와 SSD의 파티션 ID 충돌 방지)

명령줄로 할 때:
```bash
curl -fsSL https://raw.githubusercontent.com/geerlingguy/rpi-clone/master/install | sudo bash
sudo rpi-clone nvme0n1
```

### 5. SSD 부팅 확인
전원을 끄고 SD를 뺀 뒤 부팅해요.
```bash
findmnt /                            # SOURCE가 /dev/nvme0n1p2 면 성공
```

### 측정 모드 / 시연 모드
- 측정: `sudo raspi-config` → System Options → Boot / Auto Login → **Console** (화면 프로세스 끄기)
- 시연: 같은 메뉴에서 **Desktop**으로 복귀
- 결과에는 측정을 콘솔 모드에서 했다고 기록해요.

## B. QNX 이미지 만들기

Pi 5용 QSTI 패키지(`com.qnx.qnx800.quickstart.rpi5`)는 `~/qnx800/images/rpi5`에 분할 압축본으로 받아져 있어요 ([QSTI 설치 문서](https://www.qnx.com/developers/docs/qnxeverywhere/com.qnx.doc.target_images/topic/qsti/install.html)).

```bash
# 패키지가 없으면 (SDP 설치 후)
$QSC @$HOME/.qsc_auth -destination ~/qnx800 -setExperimentalEnabled=true \
  -installPackage com.qnx.qnx800.quickstart.rpi5

# 압축 풀기 → ~/qnx800/images/rpi5/rpi5/rpi5.img (11.7 GiB)
cd ~/qnx800/images/rpi5 && sh ./unpack_rpi5_image.sh

# Windows로 복사
cp ~/qnx800/images/rpi5/rpi5/rpi5.img \
   /mnt/c/Users/<윈도우사용자>/Downloads/qnx_sdp8.0_rpi5_quickstart_20260902.img
```

이미지 파티션 구성:

| 파티션 | 크기 | 타입 |
| --- | --- | --- |
| 1 (부트) | 800 MB | FAT32 (0x0c) |
| 2 | 10 GB | QNX (0xb2) |
| 3 | 935 MB | QNX (0xb3) |

128 GB 카드에 구우면 나머지 약 116 GB는 미할당으로 남을 수 있어요. 필요하면 QNX에서 `fdisk /dev/hd0`로 빈 영역에 type 179 파티션을 추가하고 `mkqnx6fs`로 포맷해요 (기존 파티션 3개는 건드리지 않음).

## C. SD 카드에 QNX 굽기 (Windows)

GUI: Raspberry Pi Imager → Raspberry Pi 5 → **Use custom** → `qnx_sdp8.0_rpi5_quickstart_20260902.img` → SD 카드, OS 커스터마이즈 **"아니요"**.

CLI (관리자 권한 필요, **디스크 번호를 반드시 확인**):
```powershell
Get-Disk        # SD 카드의 Number 확인 (BusType USB, 약 118 GB, bootfs 파티션)
& "C:\Program Files\Raspberry Pi Ltd\Imager\rpi-imager.exe" --cli `
  "C:\Users\<윈도우사용자>\Downloads\qnx_sdp8.0_rpi5_quickstart_20260902.img" `
  \\.\PhysicalDrive<번호>
```

굽기 후 부트 파티션에서:
- 유선 LAN이 아니면 `wpa_supplicant.conf`에 SSID와 psk 입력
- 네트워크 설정은 `network` 파일 (Pi에서는 `/boot/network`)

## D. QNX 첫 부팅 확인

```bash
ssh qnxuser@qnxpi.local        # WSL에서 안 풀리면 IP로
uname -a                       # QNX 8.0 aarch64le
passwd                         # 기본 비밀번호 변경
pidin -p rpi_gpio              # GPIO 리소스 매니저
cat /dev/thermal               # SoC 온도
```

## 부록: QNX에서 NVMe SSD 쓰기

**주의:** 이 절차는 SSD 전체를 지워요. 현재 SSD는 Linux 비교용이라 **하지 않아요.** 참고용으로만 남겨요 ([QNX 코드랩](https://qnx.github.io/codelabs/rpi5-using-nvme-ssd/index.html)).

```bash
# 호스트
scp $QNX_TARGET/aarch64le/sbin/{devb-nvme,mkqnx6fs} qnxuser@qnxpi.local:.
# Pi(QNX)
sudo cp devb-nvme mkqnx6fs /usr/bin/ && sudo chmod 755 /usr/bin/{devb-nvme,mkqnx6fs}
export PCI_CAP_MODULE_DIR=/proc/boot
sudo -E devb-nvme disk name=nvme
sudo fdisk /dev/nvme0          # type 179 파티션 생성
mount -e /dev/nvme0
sudo mkqnx6fs /dev/nvme0t179
sudo mount /dev/nvme0t179 /mydata
```

SSD에서 QNX를 부팅하려면 BSP로 이미지를 다시 빌드해야 해요(`config.txt`의 `dtparam=pciex1`·`nvme`, `devb-nvme` 드라이버, `hd0` → `nvme0` 경로). 공식 지원이 아니에요 ([Mender Hub 스레드](https://hub.mender.io/t/raspberry-pi-5-qnx-8-qsti-preview/8279)).

## 트러블슈팅

| 증상 | 확인할 것 |
| --- | --- |
| SD를 꽂았는데 Linux로 부팅 | `BOOT_ORDER=0xf461` 저장 여부 |
| SD를 빼면 부팅 안 됨 | `lsblk`에 `nvme0n1` 보이는지, 복제 다시 |
| Pi가 아예 부팅 안 됨 | SD 카드 교체, 부트로더 업데이트 |
