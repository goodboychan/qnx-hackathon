#!/bin/sh
# Repeat Nova's three fault demos N times each on the running robot and print, for each, how
# many runs passed and servod's watchdog time (median and worst), as a table for the README.
#
#   sh nova_trials.sh [N]        default N=20; Nova must be running (nova_start.sh)
#   KINDS="freeze wild" sh nova_trials.sh 20     only some of the trials
#
#   kill    slay -s KILL tracker. Pass: servod reports the silence within WD_MAX ms and turns
#           the head home, and SLM's new tracker gets camera frames again within RESUME_MAX s.
#           The head is not required to reach home: the new tracker starts steering as soon as
#           it has a frame, which can be before the ramp home ends.
#   freeze  slay -s STOP tracker. Pass: the watchdog fires within WD_MAX ms and pan and tilt
#           reach home within HOME_MAX ms; after CONT the tracker steers again within
#           RESUME_MAX s (it carries on, or notices the gap in its frames, exits and is
#           restarted by SLM).
#   wild    tracker stopped, 9999 written to /dev/servo/pan every 50 ms for 2 s. Pass: pan
#           never reads above PAN_MAX, and after the last write the watchdog fires within
#           WD_MAX ms and the head reaches home within HOME_MAX ms; then CONT as above.
#
# "watchdog" is servod's own report ("no command for N ms"), measured inside servod from the
# last command it received. "home" is polled from /dev/servo, from the fault (or the last
# write) until pan and tilt read their home pulse; it includes the 300 ms watchdog and the
# ramp. Restart times are only checked against RESUME_MAX, not reported.
# Keep the space around the head clear. A freeze or wild run can stop the tracker long enough
# that it exits and the camera service is restarted, so watch for a camera that stops
# delivering frames (replug it, then go on).
# One row per run goes to $OUT (CSV).
#
# Copyright 2026 Chanseok Kang
# SPDX-License-Identifier: Apache-2.0
N=${1:-20}
LOG=${LOG:-/tmp/nova.log}
SERVO=${SERVO:-/dev/servo}
OUT=${OUT:-/tmp/nova_trials.csv}
SLAY=${SLAY:-slay}            # the tracker runs as qnxuser; SLAY="sudo slay" if you run as someone else
HOME_PAN=${HOME_PAN:-1320}    # CRICKIT axes in src/tracker/servo.c
HOME_TILT=${HOME_TILT:-1650}
PAN_MAX=${PAN_MAX:-1570}
HOME_TOL=${HOME_TOL:-5}       # us
WD_MAX=${WD_MAX:-350}         # ms: the 300 ms timeout plus one 20 ms motion tick and slack
HOME_MAX=${HOME_MAX:-2500}    # ms: 300 ms watchdog plus the ramp from a joint limit
RESUME_MAX=${RESUME_MAX:-30}  # s: a restart after a freeze also restarts the camera service
KINDS=${KINDS:-kill freeze wild}  # or a subset, e.g. KINDS=kill
GAP=${GAP:-8}                 # s between runs: tracking settles; SLM allows 30 restarts a minute

# Home times need a millisecond clock. QNX 8.0's date has no %N: there the head only has to
# be home within HOME_MAX rounded up to whole seconds, and the table reports no home times.
if date +%N 2>/dev/null | grep -q '^[0-9][0-9]*$'; then
    MS=1
    now_ms() { t=$(date +%s%N); echo "${t%??????}"; }
else
    MS=0
    HOME_MAX=$(( (HOME_MAX + 999) / 1000 * 1000 + 1000 ))
    now_ms() { echo "$(( $(date +%s) * 1000 ))"; }
    echo "note: date has no %N here: home is checked to the second (within $HOME_MAX ms), not timed" >&2
fi

lines() { if [ -e "$LOG" ]; then wc -l < "$LOG" | tr -d ' '; else echo 0; fi; }
since() { sed -n "$(( $1 + 1 )),\$p" "$LOG" 2>/dev/null; }
tracker_up() { pidin -f an 2>/dev/null | grep -q '/tracker *$'; }   # pidin pads names with spaces

# ms from $1 until pan and tilt both read home, to within HOME_TOL us (at rest, servod's
# profile hunts a microsecond or two around its target); -1 after HOME_MAX + 1 s.
near() { d=$(( $1 - $2 )); [ "$d" -le "$HOME_TOL" ] && [ "$d" -ge "-$HOME_TOL" ]; }
wait_home() {
    while :; do
        p=$(cat "$SERVO/pan"); t=$(cat "$SERVO/tilt"); n=$(now_ms)
        if near "$p" "$HOME_PAN" && near "$t" "$HOME_TILT"; then echo $(( n - $1 )); return; fi
        [ $(( n - $1 )) -gt $(( HOME_MAX + 1000 )) ] && { echo -1; return; }
    done
}

# servod's first "no command for N ms" after log line $1, waiting up to 2 s; -1 if none.
watchdog_ms() {
    i=0
    while [ $i -lt 40 ]; do
        w=$(since "$1" | sed -n 's/.*servod: no command for \([0-9][0-9]*\) ms.*/\1/p' | head -n 1)
        [ -n "$w" ] && { echo "$w"; return; }
        sleep 0.05; i=$(( i + 1 ))
    done
    echo -1
}

# 1 when the tracker steers again within RESUME_MAX s: a tracker started after log line $1
# has its first camera frame, or, with $2 = moved (the head was home when the tracker was let
# go), the running tracker has moved the head away from home. A briefly frozen tracker often
# just carries on; after a longer gap it exits and SLM starts a new one.
wait_resume() {
    s=0
    while [ $s -lt $(( RESUME_MAX * 2 )) ]; do
        since "$1" | grep -q 'first frame' && tracker_up && { echo 1; return; }
        if [ "$2" = moved ] && tracker_up; then
            p=$(cat "$SERVO/pan"); t=$(cat "$SERVO/tilt")
            { near "$p" "$HOME_PAN" && near "$t" "$HOME_TILT"; } || { echo 1; return; }
        fi
        sleep 0.5; s=$(( s + 1 ))
    done
    echo 0
}

wd_ok() { [ "$1" -ge 0 ] && [ "$1" -le "$WD_MAX" ]; }
home_ok() { [ "$1" -ge 0 ] && [ "$1" -le "$HOME_MAX" ]; }

trial_kill() {
    n=$(lines)
    $SLAY -s KILL tracker > /dev/null
    wd=$(watchdog_ms "$n"); res=$(wait_resume "$n")
    r=FAIL; wd_ok "$wd" && [ "$res" = 1 ] && r=pass
    echo "kill,$1,$wd,,,$res,$r"
}

trial_freeze() {
    n=$(lines); t0=$(now_ms)
    $SLAY -s STOP tracker > /dev/null
    home=$(wait_home "$t0"); wd=$(watchdog_ms "$n")
    $SLAY -s CONT tracker > /dev/null
    res=$(wait_resume "$n" moved)
    r=FAIL; wd_ok "$wd" && home_ok "$home" && [ "$res" = 1 ] && r=pass
    echo "freeze,$1,$wd,$home,,$res,$r"
}

trial_wild() {
    n0=$(lines)
    $SLAY -s STOP tracker > /dev/null
    sleep 0.5                              # let the stopped tracker's watchdog run out first
    max=0; i=0
    while [ $i -lt 40 ]; do                # 40 x 50 ms = 2 s of 9999 requests
        echo 9999 > "$SERVO/pan"
        sleep 0.05
        p=$(cat "$SERVO/pan")
        case $p in ''|*[!0-9]*) ;; *) [ "$p" -gt "$max" ] && max=$p ;; esac
        i=$(( i + 1 ))
    done
    n=$(lines); t0=$(now_ms)               # from the last write
    home=$(wait_home "$t0"); wd=$(watchdog_ms "$n")
    $SLAY -s CONT tracker > /dev/null
    res=$(wait_resume "$n0" moved)
    r=FAIL; wd_ok "$wd" && home_ok "$home" && [ "$max" -le "$PAN_MAX" ] && [ "$res" = 1 ] && r=pass
    echo "wild,$1,$wd,$home,$max,$res,$r"
}

# "median / worst" of CSV column $2 for kind $1
stats() {
    v=$(grep "^$1," "$OUT" | cut -d, -f"$2" | grep '^[0-9]' | sort -n)
    c=$(echo "$v" | grep -c .)
    [ "$c" -eq 0 ] && { echo "- / -"; return; }
    echo "$(echo "$v" | sed -n "$(( (c + 1) / 2 ))p") / $(echo "$v" | tail -n 1)"
}

[ -e "$SERVO/pan" ] || { echo "no $SERVO/pan: start Nova first (nova_start.sh)" >&2; exit 1; }
tracker_up || { echo "no tracker running: start Nova first (nova_start.sh)" >&2; exit 1; }

echo "kind,run,watchdog_ms,home_ms,max_pan_us,resumed,result" > "$OUT"
for kind in $KINDS; do
    k=1
    while [ $k -le "$N" ]; do
        trial_$kind "$k" | tee -a "$OUT"
        sleep "$GAP"
        if ! tracker_up; then echo "tracker is not running; stopping here" >&2; break 2; fi
        k=$(( k + 1 ))
    done
done

echo
echo "| Fault, $N runs each | Passed | servod watchdog, median / worst | Head home, median / worst |"
echo "| --- | --- | --- | --- |"
for kind in $KINDS; do
    pass=$(grep "^$kind," "$OUT" | grep -c ',pass$')
    case $kind in
        kill) name="Tracker killed (SIGKILL)" ;;
        freeze) name="Tracker frozen (SIGSTOP)" ;;
        wild) name="pan = 9999 written, tracker frozen" ;;
    esac
    w=$(stats "$kind" 3); h=$(stats "$kind" 4)
    if [ "$kind" = kill ]; then home="not required"
    elif [ "$MS" = 1 ]; then home="$h ms"
    else home="within $(( HOME_MAX / 1000 )) s"; fi
    echo "| $name | $pass/$N | $w ms | $home |"
done
echo
echo "rows: $OUT"
