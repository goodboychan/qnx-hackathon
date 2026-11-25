# Kernel-heavy load: pipe IPC and network traffic (2026-11-25)

Same setup as [`2026-11-25-capped`](../2026-11-25-capped/) (Pi 5, 1.5 GHz on both OSes, both on microSD, no HAT, no camera, 1 ms `SCHED_FIFO` 80 loop on CPU 3, QNX with `-x`), but the other three cores now keep the **kernel** busy instead of the memory bus. One 60 s run per condition.

![Tail latency under pipe IPC and UDP load: Linux stock, Linux PREEMPT_RT, QNX 8.0](tail-latency.svg)

Kernel load hurts the isolated real-time core far less than memory traffic: every run stays at or below 25 µs, against 63 to 87 µs under memory load. Under network traffic QNX has the shortest tail (5.7 µs max at 20k packets/s), stock Linux the longest (24.9 µs). Under pipe IPC all three end within 9 to 14 µs, but QNX's median rises from 2.6 to 4 µs.

| OS | Load | min µs | avg µs | p99 µs | p99.9 µs | p99.99 µs | max µs |
| --- | --- | --- | --- | --- | --- | --- | --- |
| Linux stock | pipe 3 × 10k/s | 2.0 | 2.3 | 3 | 7 | 8 | 11.5 |
| Linux PREEMPT_RT | pipe 3 × 10k/s | 1.9 | 2.2 | 3 | 7 | 9 | 13.3 |
| QNX 8.0 | pipe 3 × ~9.6k/s | 2.8 | 4.2 | 5 | 6 | 8 | 9.5 |
| Linux stock | pipe 3 × 20k/s | 2.0 | 2.3 | 5 | 8 | 10 | 11.6 |
| Linux PREEMPT_RT | pipe 3 × 20k/s | 1.9 | 2.1 | 3 | 7 | 8 | 12.7 |
| Linux stock | UDP 10k pps | 2.0 | 2.3 | 3 | 4 | 7 | 9.1 |
| Linux PREEMPT_RT | UDP 10k pps | 2.0 | 2.3 | 3 | 6 | 8 | 13.2 |
| QNX 8.0 | UDP 10k pps | 2.4 | 2.7 | 3 | 4 | 4 | 5.2 |
| Linux stock | UDP 20k pps | 2.0 | 2.3 | 3 | 6 | 13 | 24.9 |
| Linux PREEMPT_RT | UDP 20k pps | 2.0 | 2.3 | 3 | 6 | 7 | 9.9 |
| QNX 8.0 | UDP 20k pps | 2.4 | 2.8 | 3 | 4 | 5 | 5.7 |

## Loads

- **Pipe IPC** (`kernload pipe -r 10000 -c A,B`): three process pairs bounce a 1-byte message over pipes across CPU pairs 0↔1, 1↔2 and 2↔0, capped at 10 000 round trips/s per pair.
- **UDP** (`tools/udpblast` on the WSL2 host over wired Ethernet → `kernload udp` pinned to CPU 0 on the Pi): 512-byte datagrams at 10 000 or 20 000 packets/s. All 620 000 / 1 240 000 packets arrived on both OSes.

## Notes

- **QNX pipes saturate under concurrency.** One pair reaches 51 500 round trips/s on QNX, but three concurrent pairs get only about 9 600 each (Linux: about 60 000 each). On QNX, pipes are served by the `pipe` resource manager process, so all pairs funnel through it; on Linux they stay in the kernel. QNX therefore ran the pipe condition at its ceiling, about 4% less work than Linux, and the 20k pipe condition was not possible on QNX.
- On Linux, all Ethernet interrupts landed on CPU 0 (`/proc/interrupts`), away from the real-time core.
- One run per condition; differences of a few µs in the max are within run-to-run noise.
