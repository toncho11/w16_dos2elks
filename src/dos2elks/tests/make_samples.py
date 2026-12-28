#!/usr/bin/env python3
"""Original 8086 smoke programs. No MASM/NASM or third-party DOS binary required."""
from pathlib import Path
import struct
import sys
out = Path(sys.argv[1])
out.mkdir(parents=True, exist_ok=True)
# COM loads at PSP:0100. PRINT then RET => PSP:0000 INT 20h.
code = bytes.fromhex("ba 08 01 b4 09 cd 21 c3")
(out/"HELLO.COM").write_bytes(code+b"Hello from COM!\r\n$")
(out/"EXIT.COM").write_bytes(bytes.fromhex("b8 2a 4c cd 21"))
# MZ uses a relocated immediate to set DS to load segment, then prints.
def mz(image, relocations, ss=2, sp=0x100, cs=0, ip=0, minimum=0x20, maximum=0x80):
    header = ((28+len(relocations)*4+15)//16)*16
    total=header+len(image)
    h=struct.pack("<14H",0x5a4d,total%512,(total+511)//512,len(relocations),
                  header//16,minimum,maximum,ss,sp,0,ip,cs,28,0)
    return (h+b"".join(struct.pack("<HH",off,seg) for off,seg in relocations)).ljust(header,b"\0")+image
image=bytes.fromhex("b8 00 00 8e d8 ba 11 00 b4 09 cd 21 b8 2a 4c cd 21")+b"Hello from MZ EXE!\r\n$"
good=mz(image,[(1,0)])
(out/"HELLO.EXE").write_bytes(good)
# A plain 8086 MZ can cross a 64KB boundary. Relocation at linear 0x10002.
big=bytearray(0x10020)
big[:5]=bytes.fromhex("b8 00 4c cd 21")
big[0x10002:0x10004]=b"\x05\x00"
(out/"BIG.EXE").write_bytes(mz(big,[(2,0x1000)],ss=0x1000,sp=0x100))
(out/"TRUNC.EXE").write_bytes(good[:-2])
(out/"BADREL.EXE").write_bytes(mz(image,[(0xffff,0xffff)]))
(out/"BADSTACK.EXE").write_bytes(mz(image,[(1,0)],sp=2))
(out/"BADIP.EXE").write_bytes(mz(image,[(1,0)],ip=0xffff))
(out/"NOTMZ.EXE").write_bytes(b"this is not MZ")
(out/"TOOBIG.COM").write_bytes(b"\x90"*0xfeff)
# Native keyboard test: status twice without consuming, then read. After a
# pending byte is consumed, exits 0. No specific key is needed.
(out/"KEY.COM").write_bytes(bytes.fromhex(
    "b4 01 cd 16 74 fa 89 c3 b4 01 cd 16 39 d8 75 0d "
    "b4 00 cd 16 39 d8 75 05 b8 00 4c cd 21 b8 01 4c cd 21"))
print("Generated original COM/MZ fixtures in",out)
