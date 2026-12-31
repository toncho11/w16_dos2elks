#!/usr/bin/env python3
"""Original 8086 COM smoke test for physical Alt state and scan codes."""
from pathlib import Path
import struct
import sys
out=Path(sys.argv[1])
out.mkdir(parents=True,exist_ok=True)
code=bytearray()
labels={}
rel=[]
absolute=[]
def emit(hexstring):
    code.extend(bytes.fromhex(hexstring))
def label(name):
    labels[name]=len(code)
def jump(op,name):
    code.append(op)
    rel.append((len(code),name))
    code.append(0)
def message(name):
    emit("ba")
    absolute.append((len(code),name))
    emit("0000 b409 cd21")
def bail_if_escape():
    emit("b401 cd16")        # peek
    jump(0x74,"no_key_"+str(len(code)))
    lab=rel[-1][1]
    emit("3d1b01")
    jump(0x74,"abort")
    label(lab)
message("prompt")
label("down")
bail_if_escape()
emit("b402 cd16 a808")     # poll actual Alt state
jump(0x74,"down")
message("held")
label("f")
emit("b401 cd16")
jump(0x74,"f")
emit("b400 cd16 3d1b01")
jump(0x74,"abort")
emit("3d0021")             # F scan with zero ASCII
jump(0x75,"f")
message("read")
label("up")
bail_if_escape()
emit("b402 cd16 a808")
jump(0x75,"up")
message("success")
label("wait")
emit("b400 cd16")
emit("3d1b01")
jump(0x75,"wait")
emit("b8004c cd21")
label("abort")
emit("b8014c cd21")
for name,data in [
    ("prompt",b"RAWKEY: hold Alt alone until the next message (Esc cancels).\r\n$"),
    ("held",b"Alt DOWN detected. Keep Alt held and press F.\r\n$"),
    ("read",b"Alt+F AX=2100h received. Release Alt.\r\n$"),
    ("success",b"PASS: Alt UP detected. Press Esc to exit.\r\n$"),
]:
    label(name);code.extend(data)
for pos,name in rel:
    delta=labels[name]-pos-1
    assert -128<=delta<=127,(name,delta)
    code[pos]=delta&255
for pos,name in absolute:
    struct.pack_into("<H",code,pos,0x100+labels[name])
(out/"RAWKEY.COM").write_bytes(code)
print("Generated original RAWKEY.COM physical Alt-state smoke test")
