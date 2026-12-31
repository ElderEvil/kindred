#!/bin/sh
# Guided session with a second person. Run it yourself in a normal terminal. The camera comes on
# only after you press Enter for a part. `people.sh --replay NAME` rehearses on saved frames. Saves scores and times to ref/people/, never a picture.
cd "$(dirname "$0")/.." || exit 1
umask 077
REPLAY=
if [ "$1" = --replay ] && [ -n "$2" ]; then REPLAY="--from $2"; elif [ $# -gt 0 ]; then echo "usage: people.sh [--replay NAME]"; exit 2; fi
mkdir -p ref/people || exit 1
OUT=ref/people/$(date +%Y%m%d-%H%M%S).txt
T=$(mktemp -d) || exit 1
bad=0
echo "source: ${REPLAY:-live camera}" > "$OUT"
trap 'rm -rf "$T"' EXIT
trap 'exit 1' INT TERM HUP
cc -std=c11 -O1 tests/ask.c -o "$T/ask" 2>"$T/err" || { cat "$T/err"; exit 1; }
part() { # name, instructions, command...
    printf '\n%s\n%s\nPress Enter to turn the camera on, or type s to skip: ' "$1" "$2"
    read -r answer || exit 1
    [ "$answer" = s ] && { echo "skipped"; echo "$1: skipped" >> "$OUT"; return; }
    echo "$1" >> "$OUT"; shift 2
    { "$@" 2>&1; echo $? > "$T/code"; } | tee -a "$OUT"
    code=$(cat "$T/code"); echo "exit $code" >> "$OUT"
    [ "$code" = 0 ] || { bad=1; echo "This part FAILED."; }
}
echo "Kindred: test with a second person. About 4 minutes. Only scores are saved, no pictures."
part "PART 1 of 3: your guest alone, about 35 seconds" \
     "Your guest sits in front of the camera. You stay out of view. Follow the five instructions." \
     ./kindred dev people alone me $REPLAY
part "PART 2 of 3: both of you, about 7 seconds" \
     "Sit side by side so the camera sees both faces." \
     ./kindred dev people together me $REPLAY
part "PART 3 of 3: you alone, about 90 seconds" \
     "Your guest moves out of view. Sit as usual. The camera blinks on ten times." \
     env -u REPLAY -u GAP tests/live.sh ./kindred "$T/ask" me
[ $bad = 0 ] && printf '\nAll done, thank you both. ' || printf '\nFinished, but a part failed. '
echo "Scores saved in $OUT"
exit $bad
