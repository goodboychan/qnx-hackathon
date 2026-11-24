# 1. 호스트와 QNX SDP 설치

## 0. 호스트 선택

호스트는 Windows PC(x64)의 WSL2 Ubuntu 24.04를 써요. SDP 8.0은 x86_64 호스트만 지원하고, ARM 호스트와 macOS는 지원하지 않아요 ([8.0.2 릴리스 노트](https://www.qnx.com/developers/docs/relnotes8.0/com.qnx.doc.release_notes/topic/8.0.2_prod_release_notes/8.0.2_rn.html)).

| 머신 | 아키텍처 | SDP 호스트 | 비고 |
| --- | --- | --- | --- |
| Windows PC + WSL2 | x86_64 | 가능 | 1순위, Claude Code도 여기서 실행 |
| RTX 5080 PC (Proxmox) | x86_64 | 가능 | 2순위, Ubuntu 24.04 VM |
| GX10 Grace Blackwell | aarch64 | 불가 | ARM 호스트 미지원 (Pi 커널 네이티브 빌드에는 유용) |
| UDOO Bolt | x86_64 | 가능 | Ray 워커로 사용 중 |
| Jetson, Pi 등 | aarch64 | 불가 | 타깃 전용 |

지원 호스트 OS는 Windows 10/11, Ubuntu 22.04/24.04 LTS, RHEL 9예요. Ubuntu 24.04는 SDP 8.0.2부터 지원돼요.

**WSL2 주의점**
- SD 카드 굽기는 Windows 쪽 Raspberry Pi Imager로 해요.
- 기본 NAT 모드에서는 `qnxpi.local` 같은 mDNS 이름이 안 풀릴 수 있어요. IP로 접속하거나 `.wslconfig`에 `networkingMode=mirrored`를 켜요.
- 디스크는 30 GB 이상 여유를 둬요.

## 1. myQNX 계정과 무료 라이선스

브라우저에서 직접 해야 하고, 승인까지 최대 30분 걸려요 ([QNX 블로그](https://devblog.qnx.com/how-to-get-a-free-qnx-license)).

1. [qnx.com/getqnx](https://qnx.com/getqnx)에서 myQNX 계정을 만들고 이메일 인증을 끝내요.
2. 로그인한 상태로 같은 페이지에서 비상업용 라이선스 약관에 동의해요.
3. myQNX License Manager에서 라이선스를 Accept해요.
4. 같은 열에서 Deploy를 눌러 본인 이메일로 배포해요.
5. 라이선스 키(시리얼)를 메모해요. CLI의 `-addLicenseKey`에 쓰여요.

개인 비상업용 라이선스라 회사 업무와 분리된 개인 계정으로 받아요.

## 2. QNX Software Center 설치 (WSL2 Ubuntu)

QSC 설치 파일은 myQNX 로그인 후에만 받을 수 있어요. 기본 경로는 `$HOME/qnx/qnxsoftwarecenter`예요 ([QNX WSL2 가이드](https://devblog.qnx.com/using-qnx-with-wsl2/)).

```powershell
wsl --install -d Ubuntu-24.04
wsl -l -v   # VERSION이 2인지 확인
```

```bash
cp /mnt/c/Users/<윈도우사용자>/Downloads/qnx-setup-*.run ~/
chmod +x ~/qnx-setup-*.run
~/qnx-setup-*.run
~/qnx/qnxsoftwarecenter/qnxsoftwarecenter_clt -version
```

## 3. SDP 8.0 설치 (CLI)

비밀번호를 명령줄에 넣으면 로그에 평문으로 남아서, 옵션 파일(`@파일`)로 넘겨요 ([QSC CLI 문서](https://qnx.com/developers/docs/qsc/com.qnx.doc.qsc.user_guide/topic/commandline_qsc.html)).

1. 자격 증명 파일을 **직접** 만들어요. 한 줄에 인자 하나씩이에요.

```bash
cat > ~/.qsc_auth <<'EOF'
-myqnx.user
본인_myQNX_이메일
-myqnx.password
본인_비밀번호
EOF
chmod 600 ~/.qsc_auth
```

2. 라이선스 동기화와 메타데이터 받기

```bash
QSC=~/qnx/qnxsoftwarecenter/qnxsoftwarecenter_clt
$QSC @$HOME/.qsc_auth -syncLicenseKeys -listLicenseKeys
# 키가 안 보이면: $QSC @$HOME/.qsc_auth -addLicenseKey <라이선스키>
$QSC @$HOME/.qsc_auth -mirror
```

3. SDP 베이스라인을 `~/qnx800`에 설치

```bash
$QSC @$HOME/.qsc_auth -cleanInstall -mirrorBaseline qnx800 \
  -installBaseline com.qnx.qnx800 -destination ~/qnx800
```

**버전:** SDP는 **8.0.5**로 설치해요. 2026년 9월 기준 Pi용 Quick Start 이미지(QSTI)와 커스텀 이미지(CTI)가 공식 지원하는 최신 버전이에요. 8.0.6 설치본에서는 Pi 5 이미지 패키지가 안 보일 수 있어요 ([QNX Everywhere 릴리스 노트](https://www.qnx.com/developers/docs/qnxeverywhere/rel_notes.html)). 8.0.5부터는 기존 설치본을 패치로 올릴 수 없어 새 베이스라인으로 설치해요. GUI에서는 Add Installation에서 8.0.5, Update Policy는 Conservative예요. 설치 후 `$QSC -destination ~/qnx800 -listInstalledRoots`로 버전을 확인해요.

4. 환경 변수와 툴체인 확인

```bash
source ~/qnx800/qnxsdp-env.sh
echo "source ~/qnx800/qnxsdp-env.sh" >> ~/.bashrc
qcc -V   # gcc_ntoaarch64le가 목록에 있어야 함
$QSC -destination ~/qnx800 -verifyInstallation
```

> 현재 상태(2026-11-25): `~/qnx800`에는 Pi 5 이미지 패키지만 있고 SDP 본체(`qnxsdp-env.sh`, `qcc`)는 아직 설치 전이에요.

## 4. Hailo 패키지 가용성 확인

```bash
QSC=~/qnx/qnxsoftwarecenter/qnxsoftwarecenter_clt
# grep은 hailo만. "npu"를 넣으면 input 패키지가 전부 걸려요
$QSC @$HOME/.qsc_auth -destination ~/qnx800 -listAccessible | grep -i hailo > ~/hailo_accessible.txt
$QSC @$HOME/.qsc_auth -destination ~/qnx800 -list | grep -i hailo > ~/hailo_all.txt
wc -l ~/hailo_accessible.txt ~/hailo_all.txt
```

| 결과 | 의미 | 다음 행동 |
| --- | --- | --- |
| accessible에 있음 | 무료 라이선스로 설치 가능 | `-installPackage <id>`로 설치 |
| all에만 있음 | 라이선스로 막힘 | everywhere@qnx.com, QNX Discord에 접근 요청 |
| 둘 다 없음 | 공개 배포 전 | CPU 추론(ONNX Runtime, XNNPACK)으로 전환 |

experimental 패키지(Pi 5 이미지 포함)는 `-setExperimentalEnabled=true`를 켜야 설치돼요. 한 번 켜고 설치했으면 다시 끄지 않아요.

**결론:** Hailo-8 QNX 드라이버는 해커톤 기간 안에 공개되지 않아요 (11월 23일 QNX Discord 답변). → [추론 구성](03-hardware-inference.md)

## 6. Hello world로 툴체인 검증

```bash
source ~/qnx800/qnxsdp-env.sh
mkdir -p ~/qnx-hack && cd ~/qnx-hack
cat > hello.c <<'EOF'
#include <stdio.h>
#include <sys/neutrino.h>
int main(void) {
    printf("hello from QNX, ClockCycles = %llu\n", (unsigned long long)ClockCycles());
    return 0;
}
EOF
qcc -Vgcc_ntoaarch64le -o hello hello.c
file hello                      # ARM aarch64 ELF인지 확인
scp hello qnxuser@qnxpi.local:~/bin/
ssh qnxuser@qnxpi.local '~/bin/hello'
```

## 트러블슈팅

| 증상 | 확인할 것 |
| --- | --- |
| `-listLicenseKeys`에 키가 없음 | License Manager에서 Deploy까지 했는지, 발급 후 30분 지났는지 |
| Available에 패키지가 없음 | `-syncLicenseKeys` 후 `-mirror` 다시 |
| `qcc`를 못 찾음 | `source ~/qnx800/qnxsdp-env.sh` 빠짐 |
| `qnxpi.local` 접속 안 됨 | WSL NAT 문제. IP로 접속하거나 mirrored 네트워킹 |
| Windows ssh 접속 실패 | `ssh -m hmac-sha2-256 qnxuser@qnxpi.local` |
