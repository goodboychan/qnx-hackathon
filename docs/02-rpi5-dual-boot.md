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

## Troubleshooting

| Symptom | Check |
| --- | --- |
| Boots Linux with SD inserted | Was `BOOT_ORDER=0xf461` saved? |
| No boot with SD removed | Is `nvme0n1` in `lsblk`? Redo the clone |
| Pi doesn't boot at all | Try another SD card; update the bootloader |
