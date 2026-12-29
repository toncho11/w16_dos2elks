#!/usr/bin/env python3
"""Original 8086 COM fixtures, with no external assembler dependency."""
from pathlib import Path
import sys
out = Path(sys.argv[1])
out.mkdir(parents=True, exist_ok=True)

def sample(pause):
    b = bytearray()
    labels, jumps = {}, []
    def emit(hexstr): b.extend(bytes.fromhex(hexstr))
    def mark(name): labels[name] = len(b)
    def jump(op, label):
        b.append(op)
        jumps.append((len(b), label))
        b.append(0)
    # First ensure mode 13h was really selected. Never touch A000 if not.
    emit("b8 13 00 cd 10 b4 0f cd 10 24 7f 3c 13")
    jump(0x75, "fail")
    # ES=A000; 200 rows of 320 pixels, different color per row.
    emit("b8 00 a0 8e c0 31 ff 31 c0 fc")
    mark("row")
    emit("b9 40 01 f3 aa fe c0 3c c8")
    jump(0x75, "row")
    # Set DAC entry 5 = red 16, green 32, blue 48; read it back.
    emit("b8 10 10 bb 05 00 b9 30 20 ba 00 10 cd 10")
    jump(0x72, "fail")
    emit("b8 15 10 bb 05 00 cd 10 81 f9 30 20")
    jump(0x75, "fail")
    emit("80 fe 10")
    jump(0x75, "fail")
    # BIOS pixel write at (319,199), verify direct VGA memory and readback.
    emit("b8 51 0c 31 db b9 3f 01 ba c7 00 cd 10")
    jump(0x72, "fail")
    emit("b8 00 a0 8e c0 26 80 3e ff f9 51")
    jump(0x75, "fail")
    emit("b8 00 0d 31 db b9 3f 01 ba c7 00 cd 10 3c 51")
    jump(0x75, "fail")
    if pause:
        # Wait for a key through ELKS tty-backed BIOS INT16.
        emit("31 c0 cd 16")
    # Deliberately exit in graphics mode to verify runtime restores text.
    emit("b8 00 4c cd 21")
    mark("fail")
    emit("b8 01 4c cd 21")
    for pos, target in jumps:
        displacement = labels[target] - (pos + 1)
        assert -128 <= displacement <= 127
        b[pos] = displacement & 255
    return b

(out / "VGATEST.COM").write_bytes(sample(False))
(out / "VGA13.COM").write_bytes(sample(True))
print("Generated original VGA mode 13h COM fixtures (automatic and key-wait)")

# Standard planar VGA smoke fixtures. The 8086 guest uses the actual
# sequencer/graphics controller ports and A000 window, not a host model.
# Each runs autonomously or (visual variant) waits after passing all checks.
def planar(mode, width, height, pages, pause):
    b = bytearray()

    def emit(hexstr):
        b.extend(bytes.fromhex(hexstr))

    def mov(reg, value):
        # 8086 MOV r16, imm16 (AX=0, CX=1, DX=2, BX=3, DI=7).
        b.extend((0xb8 + reg, value & 255, value >> 8))

    def finish(code):
        mov(0, 0x4c00 | code)
        emit("cd 21")

    def require_equal(code):
        # JE over the five-byte exit sequence; failure exits immediately.
        emit("74 05")
        finish(code)

    def require_ok(code):
        emit("73 05")
        finish(code)

    def int10(ax, bx=0, cx=0, dx=0):
        mov(0, ax)
        mov(3, bx)
        mov(1, cx)
        mov(2, dx)
        emit("cd 10")

    def pixel_read(x, y, color, page=0, code=3):
        int10(0x0d00, page << 8, x, y)
        require_ok(code)
        b.extend((0x3c, color))  # CMP AL, color
        require_equal(code)

    def pixel_write(x, y, color, page=0, code=3):
        int10(0x0c00 | color, page << 8, x, y)
        require_ok(code)

    def select_page(page):
        int10(0x0500 | page)
        require_ok(4)
        int10(0x0f00)
        b.extend((0x80, 0xff, page))  # CMP BH, page
        require_equal(4)

    # Refuse to touch VGA ports if the requested mode was not obtained.
    int10(mode)
    int10(0x0f00)
    emit("24 7f")  # AND AL, 7Fh
    b.extend((0x3c, mode))
    require_equal(1)

    # Configure the standard planar write mode 0, bit mask FF, no set/reset
    # or rotate, read map 0. BIOS mode set has already cleared the screen.
    mov(2, 0x3ce)
    for value in (0x0001, 0x0003, 0x0004, 0x0005, 0xff08):
        mov(0, value)
        emit("ef")  # OUT DX, AX (index + data at adjacent VGA ports)

    # Each horizontal band writes a different single plane through A000.
    mov(0, 0xa000)
    emit("8e c0 31 ff fc")  # MOV ES,AX; XOR DI,DI; CLD
    mov(2, 0x3c4)
    for plane in range(4):
        mov(0, ((1 << plane) << 8) | 2)
        emit("ef b0 ff")
        mov(1, (width // 8) * height // 4)
        emit("f3 aa")  # REP STOSB
    mov(0, 0x0f02)
    emit("ef")  # restore all-plane write mask
    pixel_read(0, 0, 1, code=2)
    pixel_read(width - 1, height // 4, 2, code=2)
    pixel_read(width - 1, height - 1, 8, code=2)

    # BIOS drawing must support the full resolution and planar XOR.
    pixel_write(width - 1, height - 1, 5)
    pixel_read(width - 1, height - 1, 5)
    pixel_write(width - 1, height - 1, 0x83)
    pixel_read(width - 1, height - 1, 6)

    # Check that a second hardware graphics page is genuinely independent.
    if pages > 1:
        select_page(1)
        pixel_write(0, 0, 14, page=1, code=4)
        pixel_read(0, 0, 14, page=1, code=4)
        select_page(0)
        pixel_read(0, 0, 1, code=4)

    # Attribute-controller palette entry, read back via BIOS.
    int10(0x1000, 0x1201)
    require_ok(5)
    int10(0x1007, 1)
    require_ok(5)
    emit("80 ff 12")  # CMP BH,12h
    require_equal(5)

    if pause:
        emit("31 c0 cd 16")  # wait on original BIOS keyboard personality
    finish(0)  # intentionally leave graphics mode active on exit
    return b


for mode, width, height, pages in (
    (0x0d, 320, 200, 8), (0x0e, 640, 200, 4),
    (0x10, 640, 350, 2), (0x12, 640, 480, 1),
):
    stem = f"VGA{mode:02X}"
    (out / f"{stem}.COM").write_bytes(planar(mode, width, height, pages, True))
    (out / f"{stem}T.COM").write_bytes(planar(mode, width, height, pages, False))

# Switch graphics modes repeatedly under a single lock before returning to
# text. This deliberately does not touch the hardware aperture or ports.
switch_test = bytearray()
for mode in (0x0d, 0x0e, 0x10, 0x12, 0x13, 0x03, 0x12, 0x03):
    switch_test.extend((0xb8, mode, 0, 0xcd, 0x10, 0xb4, 0x0f,
                        0xcd, 0x10, 0x24, 0x7f, 0x3c, mode,
                        0x74, 0x05, 0xb8, 1, 0x4c, 0xcd, 0x21))
switch_test.extend(bytes.fromhex("b8 00 4c cd 21"))
(out / "VGASW.COM").write_bytes(switch_test)
print("Generated 8 planar VGA COM fixtures and a mode-switch fixture")
