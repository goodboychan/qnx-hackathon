#!/bin/bash
# Run the latency suite on the Pi from a Linux host (here: WSL2 on the PC wired to the LAN).
#
#   tools/run_suite.sh <qnx|linux> <user@pi-ip> <tag> [seconds_per_run] [repeats]
#
# Conditions: idle, memload (3 x 600 MB/s), pipe (3 pairs x 10k round trips/s), udp (20k pps
# from this host). Each run writes hist_<tag>_<cond>_r<N>.csv on the Pi under ~/results/suite/
# and one summary line per run to stdout. Temperature and throttling are logged around every run.
# Needs on the Pi: rt_loop allowed via sudo without password, memload and kernload built
# (QNX: ~/bin, Linux: ~/qnx-hackathon/build/linux), and build/udpblast on this host.
#
# Copyright 2026 Chanseok Kang
# SPDX-License-Identifier: Apache-2.0
set -u
OS=$1; PI=$2; TAG=$3; SECS=${4:-300}; REPS=${5:-3}
IP=${PI#*@}
HERE=$(cd "$(dirname "$0")/.." && pwd)
BLAST=$HERE/build/udpblast
SSH="ssh -o BatchMode=yes -o ServerAliveInterval=30 $PI"
LOADSECS=$((SECS + 3))

if [ "$OS" = qnx ]; then
    BIN='~/bin'; RT="sudo -n /usr/sbin/rt_loop -x"; PIN='on -C'
    THERM='printf "temp=%s\n" $(cat /dev/thermal)'
else
    BIN='~/qnx-hackathon/build/linux'; RT='sudo -n /usr/local/sbin/rt_loop'; PIN='taskset -c'
    THERM='vcgencmd measure_temp; vcgencmd get_throttled'
fi

run() { # cond rep
    local cond=$1 rep=$2 hist="~/results/suite/hist_${TAG}_${1}_r${2}.csv" load=""
    case $cond in
        idle)    load="true" ;;
        memload) load="for c in 0 1 2; do $PIN \$c $BIN/memload -m 64 -d $LOADSECS -r 600 > /tmp/load_\$c.log 2>&1 & done" ;;
        pipe)    load="$BIN/kernload pipe -d $LOADSECS -r 10000 -c 0,1 > /tmp/load_0.log & $BIN/kernload pipe -d $LOADSECS -r 10000 -c 1,2 > /tmp/load_1.log & $BIN/kernload pipe -d $LOADSECS -r 10000 -c 2,0 > /tmp/load_2.log &" ;;
        udp)     load="$PIN 0 $BIN/kernload udp -d $((SECS + 6)) -p 5005 > /tmp/load_0.log 2>&1 &" ;;
    esac
    $SSH "mkdir -p ~/results/suite; rm -f /tmp/load_*.log; $THERM | tr '\n' ' '; $load
          sleep 1; $RT -p 1000 -d $SECS -P 80 -c 3 -H $hist | tail -1 | sed 's/^/RESULT $TAG $cond r$rep /'
          wait; cat /tmp/load_*.log 2>/dev/null | tr '\n' ' '; $THERM | tr '\n' ' '; echo" &
    local sshpid=$!
    if [ "$cond" = udp ]; then sleep 0.5; "$BLAST" "$IP" -r 20000 -s 512 -d $((SECS + 2)); fi
    wait $sshpid
}

for rep in $(seq 1 "$REPS"); do
    for cond in idle memload pipe udp; do
        run "$cond" "$rep"
    done
done
