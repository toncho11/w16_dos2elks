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
