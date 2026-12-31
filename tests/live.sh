#!/bin/sh
# live.sh KINDRED ASK PREFIX: TURNS THE IR CAMERA ON ten times, usually for about a second each and
# at most about three, plus any delay in the driver. Takes 80 to 110 seconds. Sit in front of it as
# usual. The enrolled face comes from captures/PREFIX-1-*.pgm. Prints answers and times only and
# saves no image. Stops at the first sign that the camera was not released.
K=$1; A=$2; D=$(mktemp -d) || exit 1; U=$(id -u); P=
finish() { [ -n "$P" ] && { kill "$P" 2>/dev/null; wait "$P" 2>/dev/null; }; P=; rm -rf "$D"; }
trap finish EXIT
trap 'exit 1' INT TERM HUP
fail() { echo "FAIL: $1"; exit 1; }
# Succeeds only if the daemon is alive, its descriptors can be read and none is a camera.
released() {
    kill -0 "$P" 2>/dev/null || fail "the daemon died"
    list=$(/usr/bin/ls -l "/proc/$P/fd") || fail "cannot read the daemon's descriptors"
    case $list in *socket:*) ;; *) fail "the daemon's socket is missing from its descriptors" ;; esac
    case $list in *"/dev/video"*) fail "the camera is still open" ;; esac
}
mkdir -m 700 "$D/run" "$D/store" || exit 1
"$K" dev enroll "$D/store" me --from "$3" >/dev/null || fail "cannot enroll from saved frames"
"$K" dev serve "$D/run" "$D/store" $REPLAY 2>/dev/null & P=$!
n=0; until [ -S "$D/run/verify.sock" ]; do n=$((n + 1)); [ $n -gt 50 ] && fail "the daemon did not start"; sleep 0.1; done
released
for i in 1 2 3 4 5 6 7 8 9 10; do
    got=$("$A" "$D/run" "$U" 3000); echo "$i: $got"; echo "$got" >> "$D/all"
    sleep 0.3; released
    [ "$i" = 10 ] || sleep "${GAP:-6.5}"
done
echo "answers:"; sed 's/ .*//' "$D/all" | sort | uniq -c
echo "sorted match times in ms: $(sed -n 's/^MATCH \([0-9]*\)ms/\1/p' "$D/all" | sort -n | tr '\n' ' ')"
grep -q '^MATCH' "$D/all" || fail "no match at all"
echo "PASS: the camera was released after every attempt"
