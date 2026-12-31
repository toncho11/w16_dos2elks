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
CORE = memory.c loader.c console.c raw_keyboard.c services.c files_bridge.c vga.c vga_hw.c
LOCAL = main.c backend_w16.c backend_kernel.c $(CORE)
OBJS = $(LOCAL:%.c=.native/%.o) .native/bios_hooks.o .native/vga_bios.o .native/w16-mem.o .native/w16-thunk.o .native/w16-int21.o .native/dos-int21-route.o
CPM_CORE = cpm_memory.c cpm_loader.c cpm_services.c cpm_files.c console.c raw_keyboard.c
CPM_LOCAL = cpm2elks.c cpm_backend.c $(CPM_CORE)
CPM_OBJS = $(CPM_LOCAL:%.c=.native/%.o) .native/cpm_hooks.o .native/w16-mem.o .native/w16-thunk.o
HOSTFLAGS = -DW16_HOST -D_DEFAULT_SOURCE -std=gnu99 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined -fno-omit-frame-pointer -fno-pie -no-pie -I..

.PHONY: all check-toolchain host test test-router samples cpm-test cpm-samples clean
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
.native/console.o .native/raw_keyboard.o: raw_keyboard.h
.native/backend_w16.o: ../int21.h
.native/main.o .native/services.o .native/vga.o .native/vga_hw.o: vga.h
.native/main.o: $(wildcard $(TOPDIR)/include/autoconf.h)
.native/vga_bios.o: vga_bios.S | .native check-toolchain
	$(CC) $(CFLAGS) -c $< -o $@
.native/bios_hooks.o: bios_hooks.S | .native check-toolchain
	$(CC) $(CFLAGS) -c $< -o $@
.native/w16-mem.o: ../mem.c ../w16.h | .native check-toolchain
	$(CC) $(CFLAGS) -c $< -o $@
.native/w16-thunk.o: ../thunk.S ../api-slots.h ../int21.h | .native check-toolchain
	$(CC) $(CFLAGS) -c $< -o $@
.native/w16-int21.o: ../int21.c ../int21.h ../w16.h | .native check-toolchain
	$(CC) $(CFLAGS) -c $< -o $@
.native/dos-int21-route.o: int21-route-dos.S int21-dos.h ../int21.h | .native check-toolchain
	$(CC) $(CFLAGS) -DDOS2ELKS_RANGE_ROUTER -c $< -o $@
dos2elks: $(OBJS) | check-toolchain
	$(CC) $(LDFLAGS) -o $@ $(OBJS)
$(CPM_LOCAL:%.c=.native/%.o): cpm.h
.native/cpm_files.o: ../files.c
.native/cpm_hooks.o: cpm_hooks.S | .native check-toolchain
	$(CC) $(CFLAGS) -c $< -o $@
cpm2elks: $(CPM_OBJS) | check-toolchain
	$(CC) $(LDFLAGS) -o $@ $(CPM_OBJS)
cpm2elks-host: $(CPM_LOCAL) tests/host_memory.c cpm.h dos.h raw_keyboard.h ../files.c ../w16.h
	$(HOSTCC) $(HOSTFLAGS) -o $@ $(CPM_LOCAL) tests/host_memory.c
tests/test-cpm: $(CPM_CORE) tests/test_cpm.c tests/host_memory.c cpm.h dos.h raw_keyboard.h ../files.c ../w16.h
	$(HOSTCC) $(HOSTFLAGS) -o $@ $(CPM_CORE) tests/test_cpm.c tests/host_memory.c
cpm-samples:
	$(PYTHON) tests/make_cpm_samples.py tests/generated
cpm-test: cpm2elks-host tests/test-cpm cpm-samples
	./tests/test-cpm tests/generated
	$(PYTHON) tests/test_cpm_cli.py ./cpm2elks-host tests/generated
tests/test-vga: $(filter-out vga_hw.c,$(CORE)) tests/test_vga.c tests/host_memory.c dos.h raw_keyboard.h vga.h ../files.c ../w16.h
	$(HOSTCC) $(HOSTFLAGS) -o $@ $(filter-out vga_hw.c,$(CORE)) tests/test_vga.c tests/host_memory.c
tests/test-compat: $(CORE) tests/test_compat.c tests/host_memory.c dos.h raw_keyboard.h vga.h ../files.c ../w16.h
	$(HOSTCC) $(HOSTFLAGS) -o $@ $(CORE) tests/test_compat.c tests/host_memory.c
tests/test-compat-reopen: $(CORE) tests/test_compat.c tests/host_memory.c dos.h raw_keyboard.h vga.h ../files.c ../w16.h
	$(HOSTCC) $(HOSTFLAGS) -DDOS2ELKS_TEST_REOPEN_TRUNCATE -o $@ $(CORE) tests/test_compat.c tests/host_memory.c
tests/test-raw-keyboard: $(CORE) tests/test_raw_keyboard.c tests/host_memory.c dos.h raw_keyboard.h vga.h ../files.c ../w16.h
	$(HOSTCC) $(HOSTFLAGS) -o $@ $(CORE) tests/test_raw_keyboard.c tests/host_memory.c
tests/test-alt-keys: $(CORE) tests/test_alt_keys.c tests/host_memory.c dos.h raw_keyboard.h vga.h ../files.c ../w16.h
	$(HOSTCC) $(HOSTFLAGS) -I. -o $@ $(CORE) tests/test_alt_keys.c tests/host_memory.c
host: dos2elks-host tests/test-core cpm2elks-host tests/test-cpm tests/test-vga tests/test-compat tests/test-compat-reopen tests/test-raw-keyboard tests/test-alt-keys
dos2elks-host: $(LOCAL) tests/host_memory.c dos.h raw_keyboard.h vga.h ../files.c ../w16.h
	$(HOSTCC) $(HOSTFLAGS) -o $@ $(LOCAL) tests/host_memory.c
tests/test-core: $(CORE) tests/test_core.c tests/host_memory.c dos.h raw_keyboard.h vga.h ../files.c ../w16.h
	$(HOSTCC) $(HOSTFLAGS) -o $@ $(CORE) tests/test_core.c tests/host_memory.c
samples: cpm-samples
	$(PYTHON) tests/make_samples.py tests/generated
	$(PYTHON) tests/make_vga_samples.py tests/generated
	$(PYTHON) tests/make_raw_key_sample.py tests/generated
test: host samples cpm-test
	./tests/test-core tests/generated
	./tests/test-vga
	./tests/test-raw-keyboard
	./tests/test-alt-keys
	./tests/test-compat tests/generated
	./tests/test-compat-reopen tests/generated
	$(PYTHON) tests/test_cli.py ./dos2elks-host tests/generated
# Optional: requires GNU as/ld/objcopy/nm and Python Unicorn.
test-router:
	HOSTCC="$(HOSTCC)" $(PYTHON) tests/test_routes.py
clean:
	rm -rf .native dos2elks cpm2elks dos2elks-host cpm2elks-host tests/test-core tests/test-cpm tests/test-vga tests/test-compat tests/test-compat-reopen tests/test-raw-keyboard tests/test-alt-keys tests/generated
