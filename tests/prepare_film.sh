#!/bin/sh
# Turns captures/spoof/raw.mp4 and raw.jpg (a video and a photo of the enrolled person) into face.mp4 and
# face.png for a 2560x1600 laptop screen 34.5 cm wide, with the face 15 cm wide in the middle.
# Finds the face with Kindred itself and prints numbers only.
cd "$(dirname "$0")/.." || exit 1
umask 077
F=captures/spoof; T=$(mktemp -d) || exit 1; trap 'rm -rf "$T"' EXIT
FACE=1113 # 15 cm in screen pixels
# Width in screen pixels of the face in a finished 2560x1600 picture.
width() {
    ffmpeg -v error -y -i "$1" -frames:v 1 -vf "scale=640:400,format=gray" "$T/c.pgm" && tail -c 256000 "$T/c.pgm" > "$T/in" &&
    ./kindred dev face "$T/in" 640 400 "$T/out" >/dev/null && od -An -v -tf4 -N20 -w20 "$T/out" | awk '$1 == 1 { print int($4 * 4) }'
}
# Prints the ffmpeg filter that puts the face of one frame in the middle. $1 file, $2 seconds in.
fit() {
    ffmpeg -v error -y -ss "$2" -i "$1" -frames:v 1 -vf "scale=640:640:force_original_aspect_ratio=decrease:force_divisible_by=2,format=gray" "$T/g.pgm" || return 1
    set -- $(ffprobe -v error -show_entries stream=width,height -of csv=p=0 "$T/g.pgm" | tr ',' ' ')
    w=$1; h=$2
    tail -c $((w * h)) "$T/g.pgm" > "$T/in"
    ./kindred dev face "$T/in" "$w" "$h" "$T/out" >/dev/null || return 1
    set -- $(od -An -v -tf4 -N20 -w20 "$T/out")
    [ "${1%%.*}" = 1 ] || { echo "need exactly one face, found ${1%%.*}" >&2; return 1; }
    awk -v x="$2" -v y="$3" -v fw="$4" -v fh="$5" -v w="$w" -v h="$h" -v F=$FACE 'BEGIN {
        k = F / fw; W = int(w * k / 2) * 2; H = int(h * k / 2) * 2
        printf "scale=%d:%d:flags=lanczos,pad=%d:%d:2560:1600:black,crop=2560:1600:%d:%d", W, H, W + 5120, H + 3200,
            (x + fw / 2) * k + 1280, (y + fh / 2) * k + 800 }'
}
len=$(ffprobe -v error -show_entries format=duration -of csv=p=0 $F/raw.mp4) || exit 1
v=$(fit $F/raw.mp4 "$(awk -v l="$len" 'BEGIN { print l / 2 }')") || { echo "video: no usable face"; exit 1; }
p=$(fit $F/raw.jpg 0) || { echo "photo: no usable face"; exit 1; }
ffmpeg -v error -y -i $F/raw.mp4 -t 30 -an -vf "$v,fps=30" -c:v libx264 -preset veryfast -crf 16 -pix_fmt yuv420p $F/face.mp4 & enc=$!
ffmpeg -v error -y -i $F/raw.jpg -frames:v 1 -vf "$p" $F/face.png || exit 1
# The finder's box depends a little on the scale it sees, so measure the result and correct once.
got=$(width $F/face.png); [ -n "$got" ] || { echo "photo: no face after cutting"; exit 1; }
if [ "$got" -lt 1000 ] || [ "$got" -gt 1230 ]; then
    FACE=$((FACE * 1113 / got)); p=$(fit $F/raw.jpg 0) || exit 1
    ffmpeg -v error -y -i $F/raw.jpg -frames:v 1 -vf "$p" $F/face.png || exit 1
fi
wait $enc || { echo "video: cutting failed"; exit 1; }
ffmpeg -v error -y -f lavfi -i color=black:size=2560x1600 -frames:v 1 $F/black.png
# Check the results the same way.
for f in face.mp4 face.png; do
    for at in 0 1 3 6 10; do
        [ $f = face.png ] && [ $at != 0 ] && continue
        ffmpeg -v error -y -ss $at -i $F/$f -frames:v 1 -vf "scale=640:400,format=gray" "$T/c.pgm" || exit 1
        tail -c 256000 "$T/c.pgm" > "$T/in"; ./kindred dev face "$T/in" 640 400 "$T/out" >/dev/null || exit 1
        od -An -v -tf4 -N20 -w20 "$T/out" | awk -v n="$f at $at s" '{ c = $4 / 640 * 34.5
            printf "%s: faces %d, %.1f cm wide, %.1f cm from the middle\n", n, $1, c, ($2 + $4 / 2 - 320) / 640 * 34.5
            exit !($1 == 1 && c > 11 && c < 20) }' || { echo "$f is not usable"; exit 1; }
    done
done
