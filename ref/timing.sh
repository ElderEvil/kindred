#!/bin/sh
# Ten cold camera starts, about a minute. Sit in front of the camera. Saves timings only.
cd "$(dirname "$0")/.." || exit 1
for i in 1 2 3 4 5 6 7 8 9 10; do
  echo "start $i of 10"
  ./kindred dev timing /dev/video3 "${1:-me}" || echo "first_match_ms=failed"
  sleep 4   # long enough for the camera to power down
done | tee ref/timing.txt
echo "done, the camera is off"
