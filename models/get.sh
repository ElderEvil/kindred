#!/bin/sh
# Downloads the two public models from OpenCV's collection, checks them, and converts them. Needs curl and Python.
set -e
cd "$(dirname "$0")/.."
Z=https://github.com/opencv/opencv_zoo/raw/main/models
curl -fL -o models/yunet.onnx $Z/face_detection_yunet/face_detection_yunet_2023mar.onnx
curl -fL -o models/sface.onnx $Z/face_recognition_sface/face_recognition_sface_2021dec.onnx
(cd models && grep onnx SHA256SUMS | sha256sum -c)
[ -x ref/.venv/bin/python ] || { python3 -m venv ref/.venv && ref/.venv/bin/pip install -q -r ref/requirements.txt; }
ref/.venv/bin/python ref/export.py
(cd models && sha256sum -c SHA256SUMS)
