#!/bin/sh
# Follow Nova's log (/tmp/nova.log) on QNX, showing only the lines that tell the story:
# launches, the watchdog, restarts, first frames, greetings. toybox `tail -f` cannot follow
# a file on QNX 8.0 ("xnotify_add failed"), so this polls every 0.3 s.
#
#   sh nova_log.sh [all]          "all" shows every line
#
# Copyright 2026 Chanseok Kang
# SPDX-License-Identifier: Apache-2.0
LOG=${LOG:-/tmp/nova.log}
PATTERN='nova:|slm:|servod:|first frame|hello|looking around|do not know|recognition:|no camera frame'
[ "$1" = all ] && PATTERN='.'
n=0
[ -e "$LOG" ] && n=$(wc -l < "$LOG")    # start at the end, like tail -f
while :; do
    if [ -e "$LOG" ]; then
        c=$(wc -l < "$LOG")
        [ "$c" -lt "$n" ] && n=0          # the log was cleared: start over
        if [ "$c" -gt "$n" ]; then
            sed -n "$((n + 1)),${c}p" "$LOG" | grep -E "$PATTERN"
            n=$c
        fi
    fi
    sleep 0.3
done
