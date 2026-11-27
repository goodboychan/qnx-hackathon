# SFace face recognition model

`sface-2021dec.onnx` is `face_recognition_sface_2021dec.onnx` from the [OpenCV Zoo](https://github.com/opencv/opencv_zoo/tree/main/models/face_recognition_sface) (Apache 2.0, see `LICENSE` in this directory; the OpenCV Zoo README: "All files in this directory are licensed under Apache 2.0 License"). `src/tracker/face_ort.c` runs it with ONNX Runtime when tracker is started with `-R`.

- Input `data`: 1x3x112x112 float, RGB, 0..255 (the model subtracts and scales internally).
- Output `fc1`: a 128-float embedding; tracker normalises it, and two faces are compared by their dot product (cosine similarity).

One change from the original file: the weights were also listed as graph inputs, which stops ONNX Runtime from treating them as constants; they were removed from the input list, as for UltraFace.

Original SHA-256: `0ba9fbfa01b5270c96627c4ef784da859931e02f04419c829e83484087c34e79`
This file: `ae6a6ac44d2bdc87924e75fb23d8212430dd24f037f5e035c21deff99afc8b61`

SFace expects faces aligned to five landmarks; UltraFace gives only a box, so tracker feeds a square crop around the box with a 15% margin. On a first check with the robot owner's frames against two other people's photos, that crop gave a same-person similarity of 0.33 to 0.60 (mean) and at most 0.27 for other people; tracker averages 5 frames before deciding, and the threshold (`-m`, default 0.30) should be checked with the people who will use it.
