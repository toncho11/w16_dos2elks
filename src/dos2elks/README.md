# dos2elks - experimental native DOS API compatibility for ELKS

## What is it?

A DOS personality running 8086 instructions natively on **real-mode
ELKS** (not an 8086 emulator). A DOS .COM or plain MZ .EXE gets a PSP,
environment, paragraph memory arena, and native entry registers. DOS
and selected BIOS software interrupts are serviced in user space.

It has two backends: 
* an enhanced W16-based backend that requires no ELKS kernel modifications
* a future kernel-based backend that requires the implementation of an interrupt trampoline in the ELKS kernel
```
    DOS COM / MZ EXE
           |
           | native 8086, INT 21h / 20h / selected BIOS INTs
           |
    backend_w16.c      (default, real-mode ELKS)
           |
    existing W16 stack switch / interrupt router / far memory
           |
    services.c + console.c + memory.c + files_bridge.c
           |
    ELKS libc and system calls

    backend_kernel.c   (reserved future backend; currently ENOSYS)
    cpm2elks.c         (CP/M-86 support)
```
## Status

Early prototype that implements W16 backend for ELKS and uses previous work on a DOS API compatibility layer. 
The kernel backend is not yet implemented. dos2elks with w16 backend supports COM and MZ EXE loading, DOS memory management, file 
and directory operations, keyboard input, basic BIOS text-mode services and VGA support. It compiles and runs simple executables. Some DOS games should already be playable if they use only the DOS API. The CP/M-86 compatibility is 42 of 49 BDOS functions (86%).
The project require extensive testing. 

## Future kernel-assisted DOS compatibility

The kernel backend will use a kernel-assisted trampoline to intercept DOS interrupts, save CPU registers, invoke the DOS compatibility handler and resume guest execution. It will reuse the existing dos2elks loader and DOS services while supporting multiple stack segments, safer interrupt routing and automatic cleanup. ELKS kernel ABI extensions will be required, but no CPU emulation is needed.

## CP/M-86 compatibility

cpm2elks will target native execution of CP/M-86 CMD executables
under ELKS, reusing W16 interrupt routing, far-memory management
and execution infrastructure. A CMD loader and BDOS/BIOS service
translation (INT E0h) will be required. No CPU emulation is needed.

## Build

The Makefile supports two build modes: host regression testing on modern Linux or WSL2 using GCC and Python 3, and native ELKS execution using the IA16 toolchain.

For host compilation and testing:

    make -C src/dos2elks test

For the native build, first build the ELKS IA16 toolchain and libc. The kernel configuration must support medium-model binaries (CONFIG_EXEC_MMODEL=y). Run from the root of your W16 fork:

    export ELKS_ROOT=/absolute/path/to/elks
    source "$ELKS_ROOT/env.sh"
    make -C src/dos2elks TOPDIR="$ELKS_ROOT"

or:

    sh src/dos2elks/build.sh TOPDIR="$ELKS_ROOT"

The native build creates:

- `src/dos2elks/dos2elks`: native ELKS medium-model a.out executable for DOS applications.
- `src/dos2elks/cpm2elks`: native ELKS small-model placeholder executable for CP/M-86 applications.

NOTE: Host tests do not execute guest 8086 instructions.

## Run on ELKS

Copy dos2elks and cpm2elks to your ELKS filesystem, e.g. /bin. Start
from the directory to be exposed as DOS C:\\.

    dos2elks HELLO.COM
    dos2elks HELLO.EXE arg1 arg2
    dos2elks --backend=w16 --arena-kb 128 --trace MYAPP.EXE
    dos2elks --check MYAPP.EXE

- `--check` performs load/relocation/PSP validation without executing guest code or hooking interrupts.
- `--arena-kb N` specifies the preferred program and DOS heap budget (16–608 KiB, default 128 KiB). The loader adjusts it according to executable requirements and available memory. COM uses a 64 KiB initial stack window; MZ min/maxalloc limits its initial allocation. The physical arena is obtained through W16 `seg_alloc` (`_fmemalloc`).
- `--vga` enables native graphics support (enabled by default).
- `--raw-keyboard` enables raw keyboard input, including key presses, releases and modifier states (enabled by default on supported ELKS configurations).
- `--no-raw-keyboard` restores the standard terminal keyboard decoder.
- `--trace` enables DOS and BIOS interrupt diagnostics.
- `--backend=w16|kernel` selects the backend. The W16 backend is the default; the kernel backend is not yet implemented.

    dos2elks --backend=kernel HELLO.COM
    cpm2elks FILE.CMD

These two intentionally fail with exit status 2. They are yet to be implemented.

## Implemented DOS subset (not full DOS 3.30)

| INT 21h AH | Function / caveat |
| --- | --- |
| 00, 4C | Termination with unwind, exit status |
| 01, 02, 06, 07, 08, 09, 0A, 0B, 0C | Console I/O, non-consuming peek, $ strings, buffered input and flush |
| 0D, 0E, 19 | Sync, select-drive limit, fixed C: |
| 1A, 2F | Set/get DTA |
| 25, 35 | Virtual/shadow vector set/get ONLY; not executed |
| 2A, 2C, 30, 33 | Date, time, reported DOS 3.30 subset, stored break-check setting (no INT 23 handler) |
| 39, 3A, 3B | mkdir, rmdir, logical chdir |
| 3C, 3D, 3E, 3F, 40, 41, 42, 43 | Create/open/close/read/write/delete/seek/attributes |
| 44/00 | Device information |
| 45, 46 | Dup/force-dup (file destinations 5..19 only; no stdio redirection via force-dup) |
| 47 | Get current directory |
| 48, 49, 4A | Allocate/free/resize logical DOS blocks; largest free block on allocation error |
| 4E, 4F | FindFirst/FindNext, 43-byte DTA, four search contexts, 8.3 names |
| 51, 62 | Get current PSP |
| 56, 57/00, 59, 5B, 68 | Rename, get timestamp, extended error, create-new, sync/commit |

INT 20h maps to exit. BIOS INT 16h supports read/check, with corrected ZF
for AH=01/11h, extended key codes for common tty escape sequences, and
a shared DOS/BIOS buffer. INT 10h is a limited 80x25 ANSI terminal
approximation (mode 2/3 clear, cursor position, full-screen clear,
repeat character, teletype and query mode; no true screen-state read,
attributes or general window scrolling). INT 1Ah/00h returns approximate
BIOS ticks since local midnight. BIOS unsupported functions are not
implemented as real BIOS services.

Filesystem: the launch directory is C: root, W16 performs
case-insensitive lookup and rejects symlinks, escape paths and
unrepresentable names.

## Interrupt ownership and known risks

The default backend registers the initial **SS** with W16's existing
resident INT 21h/2Fh router. The new BIOS hook gates intercept INT
20h/10h/16h/1Ah only for that same SS and chain other callers to their
previous vectors. These gates use the actual W16 IRET frame, so DOS
CF and BIOS keyboard ZF can reach the guest. The previous BIOS vectors
are captured and installed in one CLI-protected transaction; restore
checks all four vector owners before changing any. W16's original
router handles its own INT21/2F restoration.

This approach requires a fixed guest SS. Programs that switch SS to a
different segment, install real ISRs, use hardware ports, access video
RAM directly, run protected-mode code, or execute INT 80h are NOT safe
native guests. Real-mode 8086 provides no memory protection. The
range checks protect the C-side syscall buffer handling, not the host
from arbitrary guest machine instructions.

Only one DOS/W16 root should run at a time; no automatic attachment to
an existing W16 session. Use a foreground terminal on a disposable disk
image. Do not send SIGKILL or externally kill a DOS task while global
vectors are installed. SIGKILL, crashes or reassigning the vectors
outside this runtime can leave dangling hooks and may require reboot.
Normal DOS exits remove hooks before freeing guest memory; if vector
ownership is lost the backend intentionally stays resident rather
than leave a dangling IVT entry. Catchable termination signals are
ignored around the guest because host C signal handlers cannot run
with arbitrary guest DS/SS. This is the reason for the future
backend_kernel.c: per-process routing across all SS, guaranteed kernel
teardown, and eventually a better DOS memory and device model.

## Tests 

### Host regression tests

dos2elks can be built and partially tested on modern Linux or WSL using GCC and Python 3 (without the ELKS toolchain or Nano-X):

```bash
make -C src/dos2elks test
```

Host tests validate COM/MZ loading, relocations, memory management, filesystem operations and DOS API behavior, but not native 8086 execution.

### Native ELKS tests

Generate the DOS test programs:

```bash
make -C src/dos2elks samples
```

Copy the generated programs from `tests/generated/` and the native dos2elks executable to ELKS and run:

```bash
dos2elks HELLO.COM
dos2elks EXIT.COM
dos2elks HELLO.EXE
dos2elks KEY.COM
```

These tests verify native COM/EXE execution, interrupt handling, console output, exit codes and keyboard input.
