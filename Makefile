# Build rt_loop for Linux (native gcc) or QNX 8.0 aarch64 (qcc).
#
#   make            # Linux build with the host/target gcc -> build/linux/rt_loop
#   make qnx        # QNX build (source ~/qnx800/qnxsdp-env.sh first) -> build/qnx/rt_loop

CFLAGS ?= -O2 -Wall -Wextra
SRC := src/rt_loop.c

.PHONY: all linux qnx clean

all: linux

linux: build/linux/rt_loop
qnx: build/qnx/rt_loop

build/linux/rt_loop: $(SRC)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -o $@ $< -lpthread

build/qnx/rt_loop: $(SRC)
	@mkdir -p $(dir $@)
	qcc -Vgcc_ntoaarch64le $(CFLAGS) -o $@ $<

clean:
	rm -rf build
