# Build rt_loop for Linux (native gcc) or QNX 8.0 aarch64 (qcc).
#
#   make            # Linux build with the host/target gcc -> build/linux/{rt_loop,memload}
#   make qnx        # QNX build (source ~/qnx800/qnxsdp-env.sh first) -> build/qnx/...
#   make build/udpblast  # host-side UDP traffic generator (any Linux machine)

CFLAGS ?= -O2 -Wall -Wextra
PROGS := rt_loop memload membench cpufreq kernload crickit

.PHONY: all linux qnx clean

all: linux

linux: $(addprefix build/linux/,$(PROGS))
qnx: $(addprefix build/qnx/,$(PROGS))

build/linux/%: src/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -o $@ $< -lpthread

build/qnx/%: src/%.c
	@mkdir -p $(dir $@)
	qcc -Vgcc_ntoaarch64le $(CFLAGS) -o $@ $< $(QNX_LIBS)

build/qnx/kernload: QNX_LIBS = -lsocket

TRACKER_COMMON := src/tracker/tracker.c src/tracker/servo.c
linux: build/linux/tracker
qnx: build/qnx/tracker

build/linux/tracker: $(TRACKER_COMMON) src/tracker/cam_v4l2.c src/tracker/tracker.h
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -o $@ $(TRACKER_COMMON) src/tracker/cam_v4l2.c -lpthread

build/qnx/tracker: $(TRACKER_COMMON) src/tracker/cam_qnx.c src/tracker/tracker.h
	@mkdir -p $(dir $@)
	qcc -Vgcc_ntoaarch64le $(CFLAGS) -o $@ $(TRACKER_COMMON) src/tracker/cam_qnx.c -lcamapi

qnx: build/qnx/servod
build/qnx/servod: src/servod/servod.c src/tracker/servo.c src/tracker/tracker.h
	@mkdir -p $(dir $@)
	qcc -Vgcc_ntoaarch64le $(CFLAGS) -o $@ src/servod/servod.c src/tracker/servo.c

build/udpblast: tools/udpblast.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -o $@ $<

clean:
	rm -rf build
