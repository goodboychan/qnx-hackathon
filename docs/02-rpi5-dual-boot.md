# 2. Pi 5 Dual Boot: Linux on SSD, QNX on SD

The official QNX Pi 5 image (QSTI) supports booting from SD card only. So the NVMe SSD holds Linux for comparison and the SD card holds QNX; inserting or removing the card switches the OS. The hardware and wiring stay the same, which keeps the OS comparison clean.

| SD card | Boots | Access |
| --- | --- | --- |
| Inserted | QNX | `ssh qnxuser@qnxpi.local` (initial password `qnxuser`) |
| Removed | Raspberry Pi OS (SSD) | `ssh <user>@rpi5-linux.local` |

## A. Install Raspberry Pi OS on the SSD (via SD card) ✅ Done

### 1. Flash Raspberry Pi OS to the SD card (Windows)
In Raspberry Pi Imager:
- Device: Raspberry Pi 5
- OS: **Raspberry Pi OS (64-bit)** (Desktop, for the demo screen)
- Storage: 128 GB SD card
- OS customisation "Yes": hostname `rpi5-linux`, user/password, enable SSH, Wi-Fi if needed

### 2. Boot from SD and do the basic setup
```bash
sudo apt update && sudo apt full-upgrade -y
sudo rpi-eeprom-update -a            # update the bootloader (also required by the QSTI install docs)
sudo reboot
lsblk                                # nvme0n1 should be listed
```
- If `nvme0n1` is missing, add `dtparam=pciex1` to the end of `/boot/firmware/config.txt` and reboot.
- For adapters other than the official M.2 HAT+, add `PCIE_PROBE=1` via `sudo rpi-eeprom-config --edit`.

### 3. Boot order
```bash
sudo rpi-eeprom-config --edit
#   BOOT_ORDER=0xf461   ← read right to left: SD(1) → NVMe(6) → USB(4)
```

### 4. Clone SD → SSD
Desktop: Menu → Accessories → **SD Card Copier**
- Copy From: SD (`mmcblk0`), Copy To: NVMe SSD
- **Check New Partition UUIDs** (prevents partition ID clashes between SD and SSD)

From the command line:
```bash
curl -fsSL https://raw.githubusercontent.com/geerlingguy/rpi-clone/master/install | sudo bash
sudo rpi-clone nvme0n1
```

### 5. Verify SSD boot
Power off, remove the SD card, and boot.
```bash
findmnt /                            # success if SOURCE is /dev/nvme0n1p2
```

### Measurement mode / demo mode
- Measurement: `sudo raspi-config` → System Options → Boot / Auto Login → **Console** (desktop processes off)
- Demo: switch back to **Desktop** in the same menu
- Record in the results that measurements were taken in console mode.

## B. Build the QNX image

The Pi 5 QSTI package (`com.qnx.qnx800.quickstart.rpi5`) is already downloaded as a split archive in `~/qnx800/images/rpi5` ([QSTI install docs](https://www.qnx.com/developers/docs/qnxeverywhere/com.qnx.doc.target_images/topic/qsti/install.html)).

```bash
# If the package is missing (after installing the SDP)
$QSC @$HOME/.qsc_auth -destination ~/qnx800 -setExperimentalEnabled=true \
  -installPackage com.qnx.qnx800.quickstart.rpi5

# Unpack → ~/qnx800/images/rpi5/rpi5/rpi5.img (11.7 GiB)
cd ~/qnx800/images/rpi5 && sh ./unpack_rpi5_image.sh

# Copy to Windows
cp ~/qnx800/images/rpi5/rpi5/rpi5.img \
   /mnt/c/Users/<windows-user>/Downloads/qnx_sdp8.0_rpi5_quickstart_20260902.img
```

Image partition layout:

| Partition | Size | Type |
| --- | --- | --- |
| 1 (boot) | 800 MB | FAT32 (0x0c) |
| 2 | 10 GB | QNX (0xb2) |
| 3 | 935 MB | QNX (0xb3) |

On a 128 GB card, the remaining ~116 GB may stay unallocated. If needed, add a type 179 partition in the free space from QNX with `fdisk /dev/hd0` and format it with `mkqnx6fs` (leave the existing three partitions alone).

## C. Flash QNX to the SD card (Windows)

GUI: Raspberry Pi Imager → Raspberry Pi 5 → **Use custom** → `qnx_sdp8.0_rpi5_quickstart_20260902.img` → SD card, OS customisation **"No"**.

CLI (requires admin rights; **double-check the disk number**):
```powershell
Get-Disk        # find the SD card's Number (BusType USB, ~118 GB, bootfs partition)
& "C:\Program Files\Raspberry Pi Ltd\Imager\rpi-imager.exe" --cli `
  "C:\Users\<windows-user>\Downloads\qnx_sdp8.0_rpi5_quickstart_20260902.img" `
  \\.\PhysicalDrive<number>
```

After flashing, on the boot partition:
- If not using wired LAN, put the SSID and psk in `wpa_supplicant.conf`
- Network settings live in the `network` file (`/boot/network` on the Pi)

## D. First QNX boot check

```bash
ssh qnxuser@qnxpi.local        # use the IP if it doesn't resolve from WSL
uname -a                       # QNX 8.0 aarch64le
passwd                         # change the default password
pidin -p rpi_gpio              # GPIO resource manager
cat /dev/thermal               # SoC temperature
```

## Appendix: Using the NVMe SSD from QNX

**Warning:** This procedure erases the whole SSD. The SSD currently holds Linux for comparison, so **do not run it.** Kept for reference only ([QNX codelab](https://qnx.github.io/codelabs/rpi5-using-nvme-ssd/index.html)).

```bash
# Host
scp $QNX_TARGET/aarch64le/sbin/{devb-nvme,mkqnx6fs} qnxuser@qnxpi.local:.
# Pi (QNX)
sudo cp devb-nvme mkqnx6fs /usr/bin/ && sudo chmod 755 /usr/bin/{devb-nvme,mkqnx6fs}
export PCI_CAP_MODULE_DIR=/proc/boot
sudo -E devb-nvme disk name=nvme
sudo fdisk /dev/nvme0          # create a type 179 partition
mount -e /dev/nvme0
sudo mkqnx6fs /dev/nvme0t179
sudo mount /dev/nvme0t179 /mydata
```

Booting QNX from the SSD requires rebuilding the image with the BSP (`dtparam=pciex1` and `nvme` in `config.txt`, the `devb-nvme` driver, `hd0` → `nvme0` paths). It is not officially supported ([Mender Hub thread](https://hub.mender.io/t/raspberry-pi-5-qnx-8-qsti-preview/8279)).

## Known issue: QSTI does not boot with newer Pi 5 bootloaders

**Symptom:** black HDMI, ACT LED solid, no Ethernet link, no DHCP lease. The QNX6 partitions are never mounted (their first 16 MB are unchanged after a boot attempt), so QNX stops very early. Raspberry Pi OS boots fine on the same board.

| Bootloader (EEPROM) | QSTI 20260606 | QSTI 20260902 |
| --- | --- | --- |
| **2026-05-26** | **boots** | **boots** |
| 2026-06-17, 06-29, 08-04 | not tested yet | not tested yet |
| 2026-08-12 | | fails (also with `auto_initramfs=0`) |
| 2026-09-25 | fails | fails |

Tested on a Pi 5 8 GB (rev d04170) with a 5 V / 4 A supply. 2026-10-30 also failed, but only under an undervolting supply. The breaking change is therefore in one of the releases from 2026-06-17 to 2026-08-12.

**Workaround:** roll the bootloader back to 2026-05-26 and freeze it.

```bash
# On Raspberry Pi OS (SD card removed, booting from NVMe)
curl -fsSLO https://github.com/raspberrypi/rpi-eeprom/raw/master/firmware-2712/default/pieeprom-2026-05-26.bin
sudo rpi-eeprom-update -f pieeprom-2026-05-26.bin   # keeps the current EEPROM config
sudo reboot
vcgencmd bootloader_version                          # 2026/05/26
```

Add `FREEZE_VERSION=1` with `sudo rpi-eeprom-config --edit` **before** the `-f` update (an `--edit` after it replaces the pending image). Without it, `apt full-upgrade` may update the bootloader again.

**Cause: not found yet.** Ruled out so far:
- The bootloader 2026-09-10 "crypto functions in secure RAM" change (an earlier guess, since QNX startup hard-codes the RAM map in [`bcm2712_init_raminfo.c`](https://github.com/qnx/bsp_raspberrypi-bcm2712-rpi5/blob/main/src/hardware/startup/boards/bcm/bcm2712/bcm2712_init_raminfo.c)): 2026-08-12 already fails.
- The 2026-06-29 `auto_initramfs` change: 2026-08-12 still fails with `auto_initramfs=0` in the QNX `config.txt`.

Remaining candidates between 2026-05-26 and 2026-08-12 include the 2026-08-04 mailbox changes (`arm_mbox`, `arm_2712` latch handling), which QNX startup uses early for the clock rate, VideoCore memory, command line and board revision, and the RP1 firmware updates. Next: bisect 2026-06-29 / 2026-08-04 and read the boot log on the UART10 debug connector. `tools/bl_switch.sh` switches bootloaders and saves the firmware device tree for each version.

**Console:** QNX startup prints to UART10 (`0x107d001000`), the 3-pin debug connector between the HDMI ports, not GPIO 14/15. Use a Raspberry Pi Debug Probe on that connector to see boot messages.

## Troubleshooting

| Symptom | Check |
| --- | --- |
| Boots Linux with SD inserted | Was `BOOT_ORDER=0xf461` saved? |
| No boot with SD removed | Is `nvme0n1` in `lsblk`? Redo the clone |
| Pi doesn't boot at all | Reseat the SD card fully (the slot has no spring) |
| QNX: black screen, no network | Bootloader too new, see the known issue above |
| Imager screen appears on a failed boot | A keyboard is attached and `NET_INSTALL_AT_POWER_ON=1`; unplug it |
| Undervoltage warnings | Use a 5 V / 5 A (27 W) supply; 5 V / 3 A PD chargers sag to ~4.7 V |
