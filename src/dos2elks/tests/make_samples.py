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
# API3.COM: original 8086 smoke test for INT 21h/29, INT 21h/36,
# and INT 10h/08. Exits 0 on success; 11=FCB, 12=disk, 13=text.
(out/"API3.COM").write_bytes(bytes.fromhex(
    "0e 1f 0e 07 be 90 01 bf 99 01 b8 01 29 cd 21 3c 01 75 6e 81 fe 98 01 75"
    "68 80 3e 99 01 03 75 61 81 3e 9a 01 41 3f 75 59 81 3e a2 01 54 58 75 51"
    "ba 03 00 b4 36 cd 21 83 f8 ff 74 4a 81 f9 00 02 75 44 09 d2 74 40 39 d3"
    "77 3c ba 01 00 b4 36 cd 21 83 f8 ff 75 30 b8 03 00 cd 10 bb 00 00 ba 06"
    "05 b4 02 cd 10 b8 5a 09 bb 07 00 b9 01 00 cd 10 b8 00 08 31 db cd 10 3d"
    "5a 07 75 0f b8 00 4c cd 21 b8 0b 4c cd 21 b8 0c 4c cd 21 b8 0d 4c cd 21"
    "43 3a 41 2a 2e 54 58 54 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00"
    "00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00"
))
print("Generated original COM/MZ fixtures in",out)

# Old MZ executables may declare zero MINALLOC and SP=0 (64 KiB top).
exit42=bytes.fromhex("b8 2a 4c cd 21")
(out/"ZSTACK.EXE").write_bytes(mz(exit42,[],ss=0,sp=0,minimum=0,maximum=0xffff))
(out/"HISTACK.EXE").write_bytes(mz(exit42,[],ss=0x20,sp=0x800,minimum=0,maximum=0x100))
(out/"PSPBASE.EXE").write_bytes(mz(exit42,[],ss=0xfff0,sp=0xfffe,cs=0xfff0,ip=0x100,minimum=0,maximum=0xffff))
(out/"BADMAX.EXE").write_bytes(mz(exit42,[],ss=0,sp=0,minimum=0,maximum=0))
(out/"BADSS.EXE").write_bytes(mz(exit42,[],ss=0xffef,sp=0x800,minimum=0,maximum=0xffff))
(out/"BADPSP.EXE").write_bytes(mz(exit42,[],ss=0xfff0,sp=0x100,minimum=0,maximum=0xffff))

def smoke(prefix, guard_exit, end):
    # Shared 8086 smoke sequence; short conditional jumps target failure.
    code=bytearray(prefix)
    branches=list(guard_exit)
    def check(hexbytes, cond):
        code.extend(bytes.fromhex(hexbytes))
        code.append(cond)
        branches.append(len(code))
        code.append(0)
    check("b8 00 30 cd 21 3c 03",0x75)  # DOS version
    check("b8 00 0f cd 10 80 fc 50",0x75) # 80-column mode query
    code.extend(bytes.fromhex("b8 00 01 cd 16 31 c0 cd 1a")) # BIOS keyboard peek and ticks
    check("b8 00 16 cd 2f 3c 00",0x75) # Windows readiness query
    code.extend(end)
    fail=len(code)
    code.extend(bytes.fromhex("b8 01 4c cd 21"))
    for at in branches:
        assert 0<=fail-at-1<128
        code[at]=fail-at-1
    return bytes(code)

# Relocate a stack-segment immediate in a Freemacs-style EXE.
code=smoke(bytes.fromhex("b8 20 00 8e d0 bc 00 04"),[],exit42)
(out/"MZSTACK.EXE").write_bytes(mz(code,[(1,0)],ss=0,sp=0,minimum=0,maximum=0xffff))

# COM: shrink initial block, allocate a second block, and run every hooked
# interrupt on that new stack. Try freeing the live stack (must fail).
prefix=bytes.fromhex("0e 07 bb 00 10 b4 4a cd 21 72 00 "
                     "bb 40 00 b4 48 cd 21 72 00 "
                     "8e c0 8e d0 bc 00 04 b4 49 cd 21 73 00 3d 09 00 75 00")
# Find guard branches by their instruction offsets, not arbitrary zero bytes.
branches=[10,19,32,37]
assert all(prefix[i]==0 and prefix[i-1] in (0x72,0x73,0x75) for i in branches)
(out/"SSWITCH.COM").write_bytes(smoke(prefix,branches,bytes.fromhex("cd 20")))
print("Generated MZ stack/allocation and switched-stack smoke fixtures")

# Original EDITAPI.COM, assembled from editapi.s (8086). Exit 0 on success.
(out/"EDITAPI.COM").write_bytes(bytes.fromhex(
    "0e 1f 31 c0 bb ff ff cd 33 09 c0 74 03 e9 a5 00 09 db 74 03 e9 9e 00 b8 "
    "80 16 cd 2f 3d 00 16 74 03 e9 96 00 31 c9 ba bf 01 b8 00 5b cd 21 73 02 "
    "eb 7e 89 c6 89 f3 ba cb 01 b9 03 00 b8 00 40 cd 21 72 5e 83 f8 03 75 59 "
    "89 f3 31 c9 31 d2 b8 00 42 cd 21 72 4c 89 f3 31 c9 b8 00 40 cd 21 72 41 "
    "09 c0 75 3d 89 f3 31 c9 31 d2 b8 02 42 cd 21 72 30 09 c2 75 2c 89 f3 ba "
    "cb 01 b9 02 00 b8 00 40 cd 21 72 1d 83 f8 02 75 18 89 f3 b8 00 3e cd 21 "
    "72 16 ba bf 01 b8 00 41 cd 21 72 14 b8 00 4c cd 21 89 f3 b8 00 3e cd 21 "
    "ba bf 01 b8 00 41 cd 21 b8 17 4c cd 21 b8 15 4c cd 21 b8 16 4c cd 21 44 "
    "32 45 54 45 53 54 2e 54 4d 50 00 61 62 63 "
))
print("Generated EDITAPI.COM mouse, idle and file truncation smoke fixture")
