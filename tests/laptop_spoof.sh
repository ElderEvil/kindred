#!/bin/sh
# laptop_spoof.sh SSH_HOST: tests whether a photo and a video of you, shown life-size on a laptop, fool
# Kindred. They come from captures/spoof/ (raw.jpg and raw.mp4, cut by prepare_film.sh) and are in the
# laptop's memory only during the test.
cd "$(dirname "$0")/.." || exit 1
H=$1; [ -n "$H" ] || { echo "usage: laptop_spoof.sh SSH_HOST"; exit 2; }
for f in face.mp4 face.png black.png; do [ -s captures/spoof/$f ] || { echo "run tests/prepare_film.sh first"; exit 1; }; done
ssh -o BatchMode=yes -o ConnectTimeout=6 "$H" 'command -v mpv >/dev/null && command -v hyprctl >/dev/null' || { echo "cannot use the laptop $H"; exit 1; }
exec tests/spoof.sh --laptop "$H"
