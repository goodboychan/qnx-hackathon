# Build Nova's programs for QNX 8.0 aarch64 (qcc), or the tracker for Linux (native gcc).
#
#   make qnx        # QNX build (source ~/qnx800/qnxsdp-env.sh first) -> build/qnx/{tracker,servod,crickit}
#   make            # Linux build with the host/target gcc -> build/linux/{tracker,crickit}

CFLAGS ?= -O2 -Wall -Wextra
PROGS := crickit

.PHONY: all linux qnx clean

all: linux

linux: $(addprefix build/linux/,$(PROGS))
qnx: $(addprefix build/qnx/,$(PROGS))

build/linux/%: src/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -o $@ $< -lpthread

build/qnx/%: src/%.c
	@mkdir -p $(dir $@)
	qcc -Vgcc_ntoaarch64le $(CFLAGS) -o $@ $<

TRACKER_COMMON := src/tracker/tracker.c src/tracker/servo.c

# Face detection (tracker -F) needs ONNX Runtime: sh tools/fetch_onnxruntime.sh puts the
# headers and library in third_party/. Without them tracker builds without -F.
ORT_QNX ?= third_party/onnxruntime-qnx
ORT_LINUX ?= third_party/onnxruntime-linux
ifneq ($(wildcard $(ORT_QNX)/include/onnxruntime_c_api.h),)
# the target resolves libonnxruntime's own dependencies at run time (apk add onnxruntime)
QNX_FACE = -DHAVE_ORT -I$(ORT_QNX)/include src/tracker/face_ort.c -L$(ORT_QNX)/lib -lonnxruntime \
           -Wl,--allow-shlib-undefined
endif
ifneq ($(wildcard $(ORT_LINUX)/include/onnxruntime_c_api.h),)
ifeq ($(shell uname -m),aarch64)   # the library is for aarch64: build natively on the Pi
LINUX_FACE = -DHAVE_ORT -I$(ORT_LINUX)/include src/tracker/face_ort.c -L$(ORT_LINUX)/lib -lonnxruntime \
             -Wl,-rpath,'$$ORIGIN/../../$(ORT_LINUX)/lib'
endif
endif
linux: build/linux/tracker
qnx: build/qnx/tracker

build/linux/tracker: $(TRACKER_COMMON) src/tracker/cam_v4l2.c src/tracker/face_ort.c src/tracker/tracker.h
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -o $@ $(TRACKER_COMMON) src/tracker/cam_v4l2.c $(LINUX_FACE) -lpthread -lm

build/qnx/tracker: $(TRACKER_COMMON) src/tracker/cam_qnx.c src/tracker/face_ort.c src/tracker/tracker.h
	@mkdir -p $(dir $@)
	qcc -Vgcc_ntoaarch64le $(CFLAGS) -o $@ $(TRACKER_COMMON) src/tracker/cam_qnx.c $(QNX_FACE) -lcamapi -lm

qnx: build/qnx/servod
build/qnx/servod: src/servod/servod.c src/tracker/servo.c src/tracker/tracker.h
	@mkdir -p $(dir $@)
	qcc -Vgcc_ntoaarch64le $(CFLAGS) -o $@ src/servod/servod.c src/tracker/servo.c

clean:
	rm -rf build
