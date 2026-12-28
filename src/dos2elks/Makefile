# From repo root: make -C src/dos2elks TOPDIR=/absolute/path/to/elks

.DEFAULT_GOAL := all
CC = ia16-elf-gcc
HOSTCC ?= cc
PYTHON ?= python3
TOPDIR ?= $(ELKS_TOPDIR)
NATIVE = -mcmodel=medium -melks-libc -msegment-relocation-stuff -march=i8086 -mtune=i8086 -Os -mregparmcall
INCLUDES = -I.. -I$(TOPDIR)/include -I$(TOPDIR)/libc/include -I$(TOPDIR)/elks/include
CFLAGS = $(NATIVE) $(INCLUDES) -DELKS=1 -DW16_COMPACT_LOG -Wall -Wextra -Wno-unused-parameter
# Standard IA16 medium-model ELKS executable (<64K per text group).
# ELKS toolchain's elf2elks must also be on PATH.
LDFLAGS = $(NATIVE) -maout-heap=8192 -maout-stack=6144
CORE = memory.c loader.c console.c services.c files_bridge.c
LOCAL = main.c backend_w16.c backend_kernel.c $(CORE)
OBJS = $(LOCAL:%.c=.native/%.o) .native/bios_hooks.o .native/w16-mem.o .native/w16-thunk.o .native/w16-int21.o .native/w16-int21-route.o
HOSTFLAGS = -DW16_HOST -D_DEFAULT_SOURCE -std=gnu99 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined -fno-omit-frame-pointer -fno-pie -no-pie -I..

.PHONY: all check-toolchain host test samples clean
all: dos2elks cpm2elks
check-toolchain:
	@test -n "$(TOPDIR)" && test -d "$(TOPDIR)/libc/include" || { echo "Set TOPDIR to a built ELKS source tree" >&2; exit 1; }
	@command -v "$(CC)" >/dev/null || { echo "ia16-elf-gcc missing; source ELKS env.sh" >&2; exit 1; }
	@command -v elf2elks >/dev/null || { echo "elf2elks missing; add ELKS tools/bin to PATH" >&2; exit 1; }
.native:
	mkdir -p $@
.native/%.o: %.c dos.h ../w16.h | .native check-toolchain
	$(CC) $(CFLAGS) -c $< -o $@
.native/files_bridge.o: ../files.c
.native/backend_w16.o: ../int21.h
.native/bios_hooks.o: bios_hooks.S | .native check-toolchain
	$(CC) $(CFLAGS) -c $< -o $@
.native/w16-mem.o: ../mem.c ../w16.h | .native check-toolchain
	$(CC) $(CFLAGS) -c $< -o $@
.native/w16-thunk.o: ../thunk.S ../api-slots.h ../int21.h | .native check-toolchain
	$(CC) $(CFLAGS) -c $< -o $@
.native/w16-int21.o: ../int21.c ../int21.h ../w16.h | .native check-toolchain
	$(CC) $(CFLAGS) -c $< -o $@
.native/w16-int21-route.o: ../int21-route.S ../int21.h | .native check-toolchain
	$(CC) $(CFLAGS) -c $< -o $@
dos2elks: $(OBJS) | check-toolchain
	$(CC) $(LDFLAGS) -o $@ $(OBJS)
cpm2elks: cpm2elks.c | check-toolchain
	$(CC) -melks-libc -mcmodel=small -march=i8086 -Os $(INCLUDES) -o $@ $<
host: dos2elks-host tests/test-core
dos2elks-host: $(LOCAL) tests/host_memory.c dos.h ../files.c ../w16.h
	$(HOSTCC) $(HOSTFLAGS) -o $@ $(LOCAL) tests/host_memory.c
tests/test-core: $(CORE) tests/test_core.c tests/host_memory.c dos.h ../files.c ../w16.h
	$(HOSTCC) $(HOSTFLAGS) -o $@ $(CORE) tests/test_core.c tests/host_memory.c
samples:
	$(PYTHON) tests/make_samples.py tests/generated
test: host samples
	./tests/test-core tests/generated
	$(PYTHON) tests/test_cli.py ./dos2elks-host tests/generated
clean:
	rm -rf .native dos2elks cpm2elks dos2elks-host tests/test-core tests/generated
