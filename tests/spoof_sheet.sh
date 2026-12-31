#!/bin/sh
# Makes captures/sheet.png, one saved infrared picture of you scaled so the face prints about
# 15 cm wide on A4. It is a picture of your face: it stays in the private captures folder. Destroy the print.
cd "$(dirname "$0")/.." || exit 1
umask 077
exec ref/.venv/bin/python -I - "${1:-me}" <<'PY'
import os, struct, subprocess, sys, tempfile, zlib
import cv2, numpy as np
a = cv2.imread(f"captures/{sys.argv[1]}-1-1.pgm", 0)
if a is None: sys.exit("no saved picture")
with tempfile.TemporaryDirectory() as t:
    a.tofile(t + "/in")
    subprocess.run(["./kindred", "face", t + "/in", "340", "340", t + "/out"], check=True, stdout=subprocess.DEVNULL)
    r = np.fromfile(t + "/out", "<f4")
if r[0] != 1: sys.exit("the saved picture does not show exactly one face")
x, y, w, h = r[1:5]
k = 1772 / w                                          # 15 cm at 300 dpi
m = np.float32([[k, 0, 1240 - k * (x + w / 2)], [0, k, 1754 - k * (y + h / 2)]])
page = cv2.warpAffine(a, m, (2480, 3508), flags=cv2.INTER_CUBIC, borderValue=0)
ok, png = cv2.imencode(".png", page)
b = png.tobytes()
phys = b"pHYs" + struct.pack(">IIB", 11811, 11811, 1) # 300 dpi, so it prints at A4 size
b = b[:33] + struct.pack(">I", 9) + phys + struct.pack(">I", zlib.crc32(phys)) + b[33:]
open("captures/sheet.png", "wb").write(b)
print("made captures/sheet.png: print it at 100% size on A4, then destroy the print after the test")
PY
