# Build rt_loop for Linux (native gcc) or QNX 8.0 aarch64 (qcc).
#
#   make            # Linux build with the host/target gcc -> build/linux/{rt_loop,memload}
#   make qnx        # QNX build (source ~/qnx800/qnxsdp-env.sh first) -> build/qnx/...
#   make build/udpblast  # host-side UDP traffic generator (any Linux machine)

CFLAGS ?= -O2 -Wall -Wextra
PROGS := rt_loop memload membench cpufreq kernload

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

build/udpblast: tools/udpblast.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -o $@ $<

clean:
	rm -rf build
