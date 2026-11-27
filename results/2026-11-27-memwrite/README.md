# Why DRAM writes are slower on QNX: what it is not (2026-11-27)

On this Pi 5, QNX 8.0 writes to DRAM more slowly than Linux ([`2026-11-25-membench`](../2026-11-25-membench/): 5.5 vs 7.4 GB/s on one core, half of Linux's bandwidth with three cores). That is why Nova's face detector slows 3× under memory load on QNX but only 1.3× on Linux ([`2026-11-27-nova`](../2026-11-27-nova/)). `src/memwrite.c` tests the usual suspects one at a time. It runs on one core or on several at once, each with its own 64 MB buffer, all at 1.5 GHz.

**Result: the gap is not caused by how QNX manages memory.** The store instruction, the page layout, the memory type, the shareability, the physical address region and the firmware's turbo state make no difference. QNX's default graphics stack explains about 0.5 of the 1.75 GB/s single-core gap. The rest lies below the OS, and we could not pin it down from QNX user space.

| Hypothesis | Test | QNX, 1 core | QNX, 3 cores (total) | Verdict |
| --- | --- | --- | --- | --- |
| (baseline: heap, ordinary stores) | `-a heap`, `str` | 5.63 GB/s | 4.2 to 5.8 GB/s | |
| Every store miss reads the line first (no write streaming) | `stnp` (non-temporal), `zva` (DC ZVA zeroes a line without reading it) | 5.65 / 5.65 | same as `str` | **no**: even writes that never read are as slow |
| 4 KB pages scattered in physical memory | `-a phys`: one physically contiguous 64 MB piece | 5.62 | 4.18 (no better) | **no** |
| Memory type or shareability | `shm_ctl_special()`: WBWA (as Linux), WBnWA × inner / outer / non-shareable | 5.63 to 5.65 for all | 4.18 to 6.20, follows placement | **no** |
| Physical region | typed memory below 1 GB, 1 to 4 GB, above 4 GB | 5.63 to 5.65 | 4.20 | **no** |
| Bus clocks stay low without a cpufreq driver | `force_turbo=1` in `config.txt` | 5.63 | 4.18 | **no** |
| Display scan-out | stop the graphics services one at a time | **6.20** after `drm-rpi5` | 4.31 | **part of it**: about 0.5 GB/s |
| (reference: Linux, membench `write`) | | 7.38 | 9.0 | |

## What we found along the way

- **QNX's heap gives a 64 MB buffer as 16 384 separate 4 KB pages**, none of them adjacent in physical memory (`mem_offset64()`). The Pi 5 Linux kernel uses 16 KB pages. For a single stream this does not matter. With three cores, scattered pages can even be faster than three contiguous buffers (up to 5.8 vs 4.2 GB/s), probably because they spread the traffic over more DRAM banks; the heap result varies from run to run with where the pages land.
- **QNX starts its graphics stack whether or not a monitor is attached.** `post_startup.sh` starts `drm-rpi5` and `screen`, and when no display is detected it prints "Assuming one plugged into HDMI0". It also starts `demolauncher` and `vncserv`. Stopping `drm-rpi5` raised single-core write bandwidth from 5.70 to 6.20 GB/s. That is about what scanning out a 1080p 60 Hz 32-bit frame buffer costs (0.5 GB/s). The other services cost about 1%.
- **Nova cannot simply run without Screen.** With `screen` and `drm-rpi5` stopped, the camera service starts but delivers no frames, because the QNX camera framework allocates its buffers through Screen. A headless Nova would need Screen running with its display switched off or set to a small mode. We did not test this.
- `MAIR_EL1` as set by the QNX startup program is `0xff000044eeaa0400`; index 7 (`0xff`, write-back, read/write-allocate) is the same normal-memory type Linux uses. Neither QNX's startup nor `procnto` writes the Cortex-A76 implementation-defined control registers (`CPUACTLR*`, `CPUECTLR`), and both OSes boot through the same firmware.

## What is left

About 1.2 GB/s on one core, and most of the multi-core gap, remain unexplained. The candidates are the SoC settings beneath the OS: memory-controller and interconnect configuration, or cluster settings that the firmware or a Linux driver programs differently for Linux than for QNX. None of them is visible from QNX user space. For this project we report the gap as measured and keep Nova's motion independent of the vision rate (`servod`).

## Files and how to reproduce

- `qnx_default.txt`: heap and contiguous buffers, 1 and 3 cores, normal boot.
- `qnx_force_turbo.txt`: the same after booting with `force_turbo=1` (removed again afterwards).
- `qnx_attrs.txt`: memory types and shareability through `shm_ctl_special()` (needs root).
- `qnx_display_off.txt`: graphics services stopped one at a time.
- `qnx_regions.txt`: contiguous buffers from each typed-memory region, normal boot.

```sh
make build/qnx/memwrite                           # or build/linux/memwrite natively on the Pi
memwrite -t 1 -d 2                                # one core, heap
memwrite -t 3 -d 2 -a phys                        # three cores, physically contiguous (QNX)
sudo memwrite -t 1 -a wbwa-ish                    # explicit memory type (QNX, root)
sudo memwrite -t 1 -a tymem:/memory/ram/sysram    # memory above 4 GB (QNX)
```

Setup: Raspberry Pi 5 8 GB with the active cooler, QNX 8.0 QSTI 20260902, `arm_freq=1500` and `initial_turbo=0` (`cpufreq` 1496 MHz), nothing else running except the services QNX starts by default.
