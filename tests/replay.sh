#!/bin/sh
# replay.sh KINDRED ASK PREFIX: the daemon with the real models, face store and logind rules, fed
# with captures/PREFIX-1-*.pgm. Camera off. Needs your own unlocked desktop.
K=$1; A=$2; D=$(mktemp -d) || exit 1; U=$(id -u); bad=0; P=
trap '[ -n "$P" ] && kill "$P"; rm -rf "$D"' EXIT
mkdir -m 700 "$D/run" "$D/store"
want() { got=$("$A" "$D/run" "$3" 3000); case $got in "$2 "*) r=ok ;; *) r=WRONG; bad=1 ;; esac; printf '%-34s %-20s %s\n' "$1" "$got" "$r"; }
"$K" dev serve "$D/run" "$D/store" --from "$3" 2>/dev/null & P=$!
for _ in 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20; do [ -S "$D/run/verify.sock" ] && break; sleep 0.1; done
want "nothing enrolled" UNAVAILABLE "$U"
"$K" dev enroll "$D/store" me --from "$3" >/dev/null
want "enrolled while running" MATCH "$U"
want "again" MATCH "$U"
want "another user" REFUSED 0
grep -E 'VmRSS|VmHWM' /proc/$P/status
"$K" dev remove "$D/store" me >/dev/null
want "removed while running" UNAVAILABLE "$U"
printf damaged > "$D/store/$U.knd"
want "damaged face file" UNAVAILABLE "$U"
/usr/bin/ls -l /proc/$P/fd | grep -c /dev/video | sed 's/^/camera handles open: /'
[ $bad = 0 ] && echo PASS || echo FAIL
exit $bad
