#!/bin/sh
# simulate.sh KINDRED ASK [real]: runs the simulated daemon against the real client. No camera.
K=$1; A=$2; D=$(mktemp -d) || exit 1; U=$(id -u); bad=0; P=
stop() { [ -n "$P" ] && kill "$P" 2>/dev/null && wait "$P" 2>/dev/null; P=; rm -f "$D/verify.sock"; }
fresh() { stop; rm -f "$D/limits"; start "$1"; }
trap 'stop; rm -rf "$D"' EXIT
start() { stop; "$K" dev simulate "$D" "$1" 2>/dev/null & P=$!; for _ in 1 2 3 4 5 6 7 8 9 10; do [ -S "$D/verify.sock" ] && return; sleep 0.05; done; }
want() { got=$("$A" "$D" "$3" "$4"); case $got in "$2 "*) r=ok ;; *) r=WRONG; bad=1 ;; esac; printf '%-34s %-20s %s\n' "$1" "$got" "$r"; }
want "no daemon" nothing "$U" 500
fresh me; want "enrolled face" MATCH "$U" 1000; want "another user's uid" REFUSED 4242 1000
fresh other; want "another face" NO_MATCH "$U" 600
fresh nobody; want "nobody" NO_MATCH "$U" 600
fresh two; want "two faces" REFUSED "$U" 600
fresh stale; want "frames from before the request" UNAVAILABLE "$U" 600
fresh away; want "session not allowed" REFUSED "$U" 600
fresh broken; want "camera missing" UNAVAILABLE "$U" 600
fresh nobody
"$A" "$D" "$U" 1500 >/dev/null & W=$!; sleep 0.3
want "second client during an attempt" BUSY "$U" 1000; wait $W
fresh other
for i in 1 2 3 4 5; do "$A" "$D" "$U" 250 >/dev/null; done
want "sixth try after five failures" REFUSED "$U" 1000
start me; want "still off after a restart" REFUSED "$U" 1000
stop; printf x >> "$D/limits"; start me; want "damaged limits file" nothing "$U" 500
fresh me; open=$(/usr/bin/ls /proc/$P/fd | wc -l)
for i in 1 2 3 4 5 6 7 8 9 10 11 12; do "$A" "$D" 4242 1000 >/dev/null; done
want "refused users use up nothing" MATCH "$U" 1000
[ "$(/usr/bin/ls /proc/$P/fd | wc -l)" = "$open" ] && echo "daemon descriptors unchanged: $open ok" || { echo "descriptor leak WRONG"; bad=1; }
fresh me
for i in 1 2 3 4 5 6 7 8 9 10; do "$A" "$D" "$U" 1000 >/dev/null || bad=1; done
want "eleventh start in a minute" REFUSED "$U" 1000
fresh nobody
timeout -s KILL 0.3 "$A" "$D" "$U" 3000 >/dev/null 2>&1; sleep 0.15
want "after a client was killed" NO_MATCH "$U" 400
kill -STOP "$P"; want "daemon frozen" nothing "$U" 400; kill -CONT "$P"
"$A" "$D" "$U" 2000 > "$D/out" & W=$!; sleep 0.3; kill -KILL "$P"; wait $W
case $(cat "$D/out") in "nothing "*) echo "daemon killed mid-attempt: $(cat "$D/out") ok" ;; *) echo "daemon killed: $(cat "$D/out") WRONG"; bad=1 ;; esac
if [ "$3" = real ]; then # needs your own unlocked desktop
    fresh real; want "logind approves this terminal" MATCH "$U" 1000
fi
[ $bad = 0 ] && echo PASS || echo FAIL
exit $bad
