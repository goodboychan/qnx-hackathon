# 1. Host and QNX SDP Setup

## 0. Choosing a host

The host is WSL2 Ubuntu 24.04 on a Windows PC (x64). SDP 8.0 supports x86_64 hosts only; ARM hosts and macOS are not supported ([8.0.2 release notes](https://www.qnx.com/developers/docs/relnotes8.0/com.qnx.doc.release_notes/topic/8.0.2_prod_release_notes/8.0.2_rn.html)).

| Machine | Architecture | SDP host | Notes |
| --- | --- | --- | --- |
| Windows PC + WSL2 | x86_64 | Yes | First choice; Claude Code runs here too |
| RTX 5080 PC (Proxmox) | x86_64 | Yes | Second choice, Ubuntu 24.04 VM |
| GX10 Grace Blackwell | aarch64 | No | ARM hosts unsupported (useful for native Pi kernel builds) |
| UDOO Bolt | x86_64 | Yes | Currently a Ray worker |
| Jetson, Pi, etc. | aarch64 | No | Targets only |

Supported host OSes are Windows 10/11, Ubuntu 22.04/24.04 LTS and RHEL 9. Ubuntu 24.04 is supported from SDP 8.0.2.

**WSL2 notes**
- Flash SD cards with Raspberry Pi Imager on the Windows side.
- In the default NAT mode, mDNS names such as `qnxpi.local` may not resolve. Use the IP address, or set `networkingMode=mirrored` in `.wslconfig`.
- Keep at least 30 GB of free disk space.

## 1. myQNX account and free license

This must be done in a browser, and approval can take up to 30 minutes ([QNX blog](https://devblog.qnx.com/how-to-get-a-free-qnx-license)).

1. Create a myQNX account at [qnx.com/getqnx](https://qnx.com/getqnx) and verify your email.
2. While signed in, return to the same page and accept the non-commercial license terms.
3. Accept the license in the myQNX License Manager.
4. In the same column, click Deploy and deploy it to your email.
5. Note the license key (serial). It is used with `-addLicenseKey` in the CLI.

This is a personal non-commercial license, so get it with a personal account kept separate from work.

## 2. Install QNX Software Center (WSL2 Ubuntu)

The QSC installer can only be downloaded after signing in to myQNX. The default install path is `$HOME/qnx/qnxsoftwarecenter` ([QNX WSL2 guide](https://devblog.qnx.com/using-qnx-with-wsl2/)).

```powershell
wsl --install -d Ubuntu-24.04
wsl -l -v   # confirm VERSION is 2
```

```bash
cp /mnt/c/Users/<windows-user>/Downloads/qnx-setup-*.run ~/
chmod +x ~/qnx-setup-*.run
~/qnx-setup-*.run
~/qnx/qnxsoftwarecenter/qnxsoftwarecenter_clt -version
```

## 3. Install SDP 8.0 (CLI)

A password passed on the command line ends up in logs in plain text, so pass credentials through an options file (`@file`) ([QSC CLI docs](https://qnx.com/developers/docs/qsc/com.qnx.doc.qsc.user_guide/topic/commandline_qsc.html)).

1. Create the credentials file **yourself**, one argument per line.

```bash
cat > ~/.qsc_auth <<'EOF'
-myqnx.user
your_myQNX_email
-myqnx.password
your_password
EOF
chmod 600 ~/.qsc_auth
```

2. Sync licenses and fetch package metadata.

```bash
QSC=~/qnx/qnxsoftwarecenter/qnxsoftwarecenter_clt
$QSC @$HOME/.qsc_auth -syncLicenseKeys -listLicenseKeys
# If no key is listed: $QSC @$HOME/.qsc_auth -addLicenseKey <license-key>
$QSC @$HOME/.qsc_auth -mirror
```

3. Install the SDP baseline into `~/qnx800`.

```bash
$QSC @$HOME/.qsc_auth -cleanInstall -mirrorBaseline qnx800 \
  -installBaseline com.qnx.qnx800 -destination ~/qnx800
```

**Version:** Install SDP **8.0.5**. As of September 2026 it is the latest version officially supported by the Pi Quick Start Target Image (QSTI) and Custom Target Image (CTI). The Pi 5 image package may not appear in an 8.0.6 installation ([QNX Everywhere release notes](https://www.qnx.com/developers/docs/qnxeverywhere/rel_notes.html)). From 8.0.5 an existing installation cannot be patched up, so install a new baseline. In the GUI, choose 8.0.5 under Add Installation and set Update Policy to Conservative. After installing, check the version with `$QSC -destination ~/qnx800 -listInstalledRoots`.

4. Set up the environment and check the toolchain.

```bash
source ~/qnx800/qnxsdp-env.sh
echo "source ~/qnx800/qnxsdp-env.sh" >> ~/.bashrc
qcc -V   # gcc_ntoaarch64le must be listed
$QSC -destination ~/qnx800 -verifyInstallation
```

> Status (2026-11-25): `~/qnx800` contains only the Pi 5 image package. The SDP itself (`qnxsdp-env.sh`, `qcc`) is not installed yet.

## 4. Check Hailo package availability

```bash
QSC=~/qnx/qnxsoftwarecenter/qnxsoftwarecenter_clt
# grep for hailo only; "npu" also matches every input package
$QSC @$HOME/.qsc_auth -destination ~/qnx800 -listAccessible | grep -i hailo > ~/hailo_accessible.txt
$QSC @$HOME/.qsc_auth -destination ~/qnx800 -list | grep -i hailo > ~/hailo_all.txt
wc -l ~/hailo_accessible.txt ~/hailo_all.txt
```

| Result | Meaning | Next step |
| --- | --- | --- |
| In accessible | Installable with the free license | Install with `-installPackage <id>` |
| Only in all | Blocked by license | Ask everywhere@qnx.com or QNX Discord for access |
| In neither | Not publicly released | Switch to CPU inference (ONNX Runtime, XNNPACK) |

Experimental packages (including the Pi 5 image) install only with `-setExperimentalEnabled=true`. Once enabled and used, do not turn it off again.

**Outcome:** The Hailo-8 QNX driver will not be released during the hackathon (QNX Discord reply, Nov 23). → [Inference setup](03-hardware-inference.md)

## 6. Verify the toolchain with hello world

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
file hello                      # should be an ARM aarch64 ELF
scp hello qnxuser@qnxpi.local:~/bin/
ssh qnxuser@qnxpi.local '~/bin/hello'
```

## Troubleshooting

| Symptom | Check |
| --- | --- |
| No key in `-listLicenseKeys` | Deployed in License Manager? 30 minutes since issue? |
| No packages under Available | Run `-syncLicenseKeys`, then `-mirror` again |
| `qcc` not found | Missing `source ~/qnx800/qnxsdp-env.sh` |
| Cannot reach `qnxpi.local` | WSL NAT issue; use the IP or mirrored networking |
| Windows ssh fails | `ssh -m hmac-sha2-256 qnxuser@qnxpi.local` |
