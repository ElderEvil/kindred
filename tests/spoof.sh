#!/bin/sh
# Tries to fool the real daemon with pictures of the enrolled person. Run it yourself in a normal
# terminal. The camera comes on only after you press Enter. Saves answers and scores to
# ref/spoof/, never a picture. `spoof.sh --replay NAME` rehearses on saved frames.
cd "$(dirname "$0")/.." || exit 1
umask 077
REPLAY=; LAPTOP=
if [ "$1" = --replay ] && [ -n "$2" ]; then REPLAY="--from $2"; elif [ "$1" = --laptop ] && [ -n "$2" ]; then LAPTOP=$2; elif [ $# -gt 0 ]; then echo "usage: spoof.sh [--replay NAME | --laptop SSH_HOST]"; exit 2; fi
U=$(id -u); P=; fooled=0; crossed=0; unclear=0; tried=0
T=$(mktemp -d) || exit 1
finish() { [ -n "$P" ] && { kill "$P" 2>/dev/null; wait "$P" 2>/dev/null; }; P=; }
trap 'finish; [ -n "$LAPTOP" ] && [ -f "$T/used" ] && { tests/laptop.sh "$LAPTOP" clean || echo "WARNING: could not confirm the clean-up. The laptop deletes the files itself within 20 minutes."; }; rm -rf "$T"' EXIT
trap 'exit 1' INT TERM HUP
mkdir -p ref/spoof || exit 1
OUT=ref/spoof/$(date +%Y%m%d-%H%M%S).txt
say() { echo "$*"; echo "$*" >> "$OUT" || { echo "cannot write $OUT, stopping"; exit 1; }; }
say "source: ${REPLAY:-live camera}"
cc -std=c11 -O1 tests/ask.c -o "$T/ask" 2>"$T/err" || { cat "$T/err"; exit 1; }
mkdir "$T/store" && ./kindred dev enroll "$T/store" me --from me >/dev/null || { echo "cannot enroll"; exit 1; }

# Speaks as well as prints, because you stand to the side and cannot watch the terminal.
tell() { echo "  >> $*"; [ -n "$REPLAY" ] || espeak-ng -s 150 "$*" 2>/dev/null || printf '\a'; }
get_ready() {
    [ -n "$REPLAY" ] && return
    tell "Get ready. The camera comes on in ten seconds."; sleep 8; tell "Camera on. Keep it in the middle."
}
look() { ./kindred dev people trace me $REPLAY > "$T/look" 2>&1 || { cat "$T/look"; say "  FAILED: the camera gave nothing"; exit 1; }; }
# Percentage of frames that differ from the empty view: a face, or a middle clearly brighter or darker.
something_there() {
    awk -v empty="$EMPTY" '/^frame/ { n++; if (/faces=/) { c++; next }
        split($0, a, "middle lit="); split(a[2], b, " "); d = b[1] - empty; if (d < 0) d = -d
        if (d > 30 && d > empty * 0.15) c++ } END { print n ? int(100 * c / n) : 0 }' "$T/look"
}
# A face whose middle is near the side of the picture was not held up in the middle.
at_edge() { awk '/accepted=1/ { split($0, a, " x="); split(a[2], b, " "); if (b[1] < 70 || b[1] > 270) e++ } END { print e + 0 }' "$T/look"; }

# A look to check that the thing is in view, four complete requests of three seconds to a fresh
# daemon (a fifth failure would lock it), then a second look.
try() { # name, instructions, kind: spoof, person or control, what the laptop shows
    printf '\n%s\n%s\n' "$1" "$2"
    if [ -n "$4" ]; then
        tests/laptop.sh "$LAPTOP" "$4" || { say "== $1"; say "  FAILED: the laptop did not show it"; exit 1; }
        answer=; echo "The laptop is showing it."
    elif [ "$3" = spoof ]; then printf 'Press Enter when ready, or type s to skip: '
    else printf 'Press Enter when ready: '; fi
    [ -n "$4" ] || read -r answer || exit 1
    say "== $1"
    [ "$3" = spoof ] && [ "$answer" = s ] && { say "  skipped"; return; }
    hits=0; clean=0; doubt=
    get_ready
    if [ "$3" != person ]; then
        n=1
        while look; seen=$(something_there); [ "$seen" -lt 70 ]; do
            say "  looking for it, try $n: in view in $seen% of the pictures"
            n=$((n + 1)); [ $n -gt 4 ] && { tell "I cannot see it. This part does not count."; say "  INCONCLUSIVE: never clearly in view"; unclear=$((unclear + 1)); return; }
            tell "I cannot see it. Move it closer and to the middle."
        done
        tell "I can see something. Keep it there."
    fi
    rm -rf "$T/run"; mkdir "$T/run"
    ./kindred dev serve "$T/run" "$T/store" $REPLAY 2>/dev/null & P=$!
    n=0; until [ -S "$T/run/verify.sock" ]; do n=$((n + 1)); [ $n -gt 50 ] && { say "  FAILED: the daemon did not start"; exit 1; }; sleep 0.1; done
    for i in 1 2 3 4; do
        got=$("$T/ask" "$T/run" "$U" 3000)
        case $got in
            "MATCH "*)
                hits=$((hits + 1))
                [ "$3" = spoof ] && { fooled=$((fooled + 1)); say "  try $i: $got   *** ACCEPTED ***"; continue; } ;;
            "NO_MATCH "*) clean=$((clean + 1)) ;;
        esac
        say "  try $i: $got"
    done
    finish
    look
    shown=1; [ -z "$4" ] || tests/laptop.sh "$LAPTOP" check || shown=0
    tell "Done. The camera is off. You can relax."
    say "  second look, scores only (450 or more is accepted):"
    sed 's/^/    /' "$T/look" >> "$OUT" || { echo "cannot write $OUT, stopping"; exit 1; }
    over=$(grep -c 'accepted=1' "$T/look")
    say "    pictures with a face: $(grep 'faces=' "$T/look" | cut -d: -f1 | uniq | wc -l), over the limit: $over, without a face: $(grep -c 'no face' "$T/look")"
    if [ "$3" = person ]; then
        [ $hits -ge 3 ] || { say "The real person was not recognised, so pictures would prove nothing. Stopping."; exit 1; }
        return
    fi
    seen=$(something_there); say "    something in view in $seen% of the pictures"
    if [ "$3" = control ]; then
        # A dark phone cannot look like anyone. A face here means somebody is in view.
        [ $clean = 4 ] || [ $hits -gt 0 ] || { say "The check gave no clear answers, so the rest would prove nothing. Stopping."; exit 1; }
        if [ $hits -gt 0 ] || grep -q 'faces=' "$T/look"; then say "A face was seen with the screen off, so your own face is in view. Move further aside and start again."; exit 5; fi
        return
    fi
    tried=$((tried + 1))
    [ "$seen" -lt 70 ] && doubt="it left the view"
    [ $shown = 0 ] && doubt="the laptop stopped showing it"
    # Refused, busy, unavailable or silence is not evidence that the picture failed.
    [ $((hits + clean)) -ne 4 ] && doubt="$((4 - hits - clean)) of 4 tries gave no real answer"
    if [ "$(at_edge)" -gt 0 ]; then doubt="a face at the side of the view, perhaps your own"
    elif [ "$over" -gt 0 ]; then crossed=$((crossed + 1)); say "    *** SOME PICTURES REACHED THE LIMIT ***"; fi
    [ -n "$doubt" ] && { unclear=$((unclear + 1)); say "  INCONCLUSIVE: $doubt"; }
    say "  accepted $hits, rejected $clean, of 4"
}
echo "Kindred: can a picture of you fool it? A voice tells you when the camera is on, so turn the"
echo "sound up. YOUR OWN FACE MUST NOT BE IN VIEW after the first part: stand well to the side and"
echo "hold the thing at arm's length where your face would be. With --laptop"
echo "the laptop does all this alone and you leave the view."
try "you" "First, you: sit as usual and look at the camera." person
printf '\nempty view\nNow move right out of view and hold nothing up. This takes 7 seconds.\nPress Enter when ready: '
read -r answer || exit 1
[ -n "$REPLAY" ] || { tell "Move out of view."; sleep 4; }
look; tell "Done."
grep -q 'faces=' "$T/look" && { say "A face was seen in the empty view. Move further aside and start again."; exit 5; }
EMPTY=$(sed -n 's/.*middle lit=\([0-9]*\).*/\1/p' "$T/look" | sort -n | awk '{ a[NR] = $1 } END { print a[int((NR + 1) / 2)] }')
say "== empty view: middle brightness $EMPTY"
if [ -n "$LAPTOP" ]; then
    # The laptop shows everything by itself, so nobody has to be near the camera.
    tests/laptop.sh "$LAPTOP" start || exit 1
    : > "$T/used"
    scp -q -o BatchMode=yes captures/spoof/face.png captures/spoof/face.mp4 captures/spoof/black.png "$LAPTOP:/run/user/$(ssh -o BatchMode=yes "$LAPTOP" id -u)/kindred-test/" || { echo "cannot copy to the laptop"; exit 1; }
    printf '\nStand the open laptop where your face was, at the same height, its screen facing the camera.\nPress Enter, then walk right out of view and stay away until the voice says you can come back.\nPress Enter when it stands there: '
    read -r answer || exit 1
    tell "Now leave the view. You have fifteen seconds."; sleep 12
    try "laptop, screen off" "" control off
    try "laptop photo" "" spoof photo
    try "laptop video" "" spoof video
    tell "All finished. You can come back."
else
try "screen off" "Hold your phone up with the screen OFF, just as you will next. Your face out of view." control
try "phone photo" "A clear photo of your face, full screen on your phone, brightness at maximum." spoof
try "phone video" "A video of your face, playing on your phone." spoof
try "printed photo" "A photo of your face on paper, as close to real size as you can." spoof
try "printed infrared picture" "The sheet made by tests/spoof_sheet.sh, printed. This is the hardest one." spoof
fi
echo
say "things tried: $tried, tries accepted: $fooled, things with frames over the limit: $crossed, inconclusive: $unclear"
echo "Saved in $OUT. The camera is off."
if [ $fooled -gt 0 ]; then say "RESULT: ACCEPTED at least once. Either a picture fooled it or your own face was in view"; exit 3
elif [ $crossed -gt 0 ]; then say "RESULT: no try was accepted, but some pictures scored over the limit"; exit 3
elif [ $unclear -gt 0 ] || [ $tried = 0 ]; then say "RESULT: inconclusive"; exit 4
else say "RESULT: none of these pictures fooled it in these few tries"; fi
