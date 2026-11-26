#!/bin/sh
# Fetch ONNX Runtime 1.24.4 (headers + library) for building tracker's face detector.
#
#   sh tools/fetch_onnxruntime.sh        -> third_party/onnxruntime-qnx, third_party/onnxruntime-linux
#
# QNX 8.0 (aarch64): the onnxruntime and onnxruntime-dev packages from the QNX open-source
#   package repository, the same build `apk add onnxruntime` installs on the target.
# Linux (aarch64): libonnxruntime from the official onnxruntime 1.24.4 wheel on PyPI (it
#   links its dependencies statically); the C API headers are the same files as for QNX.
# Every download is checked against a pinned SHA-256. third_party/ is not committed.
#
# Copyright 2026 Chanseok Kang
# SPDX-License-Identifier: Apache-2.0
set -eu
VER=1.24.4
TOP=$(cd "$(dirname "$0")/.." && pwd)
TP=$TOP/third_party
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT

fetch() { # url file sha256
    curl -fsSL -o "$2" "$1"
    echo "$3  $2" | sha256sum -c --quiet - || { echo "checksum mismatch: $1" >&2; exit 1; }
}

QREPO=https://repo.oss.qnx.com/8.0.5/extra/aarch64
fetch "$QREPO/onnxruntime-$VER-r0.apk" "$TMP/ort.apk" 151e4cf54ba2fecd6366704ce64ffe4a292de5f971aefc0afe71bc99129be0ae
fetch "$QREPO/onnxruntime-dev-$VER-r0.apk" "$TMP/ort-dev.apk" 4c635df2d6accf217158c8e68d8c3a7e4bb415d9c159c840fa114a053c6ba741
mkdir -p "$TMP/ort" "$TMP/ort-dev"
tar -xzf "$TMP/ort.apk" -C "$TMP/ort" 2>/dev/null || true       # apk = tar.gz with extra headers
tar -xzf "$TMP/ort-dev.apk" -C "$TMP/ort-dev" 2>/dev/null || true
Q=$TP/onnxruntime-qnx
rm -rf "$Q" && mkdir -p "$Q/include" "$Q/lib"
cp -R "$TMP/ort-dev/usr/include/onnxruntime/." "$Q/include/"
cp -P "$TMP/ort/usr/lib/libonnxruntime.so.$VER" "$TMP/ort/usr/lib/libonnxruntime.so.1" "$Q/lib/"
ln -sf libonnxruntime.so.1 "$Q/lib/libonnxruntime.so"
echo "QNX:   $Q"

WHL=https://files.pythonhosted.org/packages/8b/25/d7908de8e08cee9abfa15b8aa82349b79733ae5865162a3609c11598805d/onnxruntime-$VER-cp313-cp313-manylinux_2_27_aarch64.manylinux_2_28_aarch64.whl
fetch "$WHL" "$TMP/ort.whl" dc4aaed1e5e1aaacf2343c838a30a7c3ade78f13eeb16817411f929d04040a13
L=$TP/onnxruntime-linux
rm -rf "$L" && mkdir -p "$L/include" "$L/lib"
cp -R "$Q/include/." "$L/include/"
python3 -c 'import sys, zipfile; z = zipfile.ZipFile(sys.argv[1]); open(sys.argv[2], "wb").write(z.read(sys.argv[3]))' \
    "$TMP/ort.whl" "$L/lib/libonnxruntime.so.$VER" "onnxruntime/capi/libonnxruntime.so.$VER"
ln -sf "libonnxruntime.so.$VER" "$L/lib/libonnxruntime.so.1"
ln -sf libonnxruntime.so.1 "$L/lib/libonnxruntime.so"
echo "Linux: $L"
