# UltraFace face detector

`version-RFB-320.onnx` is the RFB-320 model from [Ultra-Light-Fast-Generic-Face-Detector-1MB](https://github.com/Linzaer/Ultra-Light-Fast-Generic-Face-Detector-1MB) (`models/onnx/version-RFB-320.onnx`, MIT licence, see `LICENSE` in this directory). `src/tracker/face_ort.c` runs it with ONNX Runtime when tracker is started with `-F`.

- Input `input`: 1x3x240x320 float, RGB, `(pixel - 127) / 128`.
- Outputs `scores` (1x4420x2, softmax of background and face) and `boxes` (1x4420x4, corners normalised to the image size).

One change from the original file: the weights were also listed as graph inputs, which the original exporter did and which stops ONNX Runtime from treating them as constants. They were removed from the input list, as ONNX Runtime's `remove_initializer_from_input.py` does. On random input the outputs differ from the original by less than 2e-6.

Original SHA-256: `34cd7e60aeff28744c657de7a3dc64e872d506741de66987f3426f2b79f88017`
This file: `b63e0028667fd9e7e5dcc56ebd91e85281b8df1498b4c3c5799de9229305c0b1`
