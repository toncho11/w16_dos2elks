#!/usr/bin/env python3
"""Original 8086 test programs, not extracted CP/M software.
No assembler required. CMD header follows CP/M-86 1.x system guide."""
from pathlib import Path
import struct
import sys

out = Path(sys.argv[1])
out.mkdir(parents=True, exist_ok=True)
def cmd(groups):
    header = bytearray(128)
    data = bytearray()
    for i, (kind, image, minimum, maximum) in enumerate(groups):
        image = image + bytes(-len(image) % 16)
        struct.pack_into("<BHHHH", header, i*9, kind, len(image)//16, 0, minimum, maximum)
        data += image
    return bytes(header + data)

def put(name, data):
    (out / name).write_bytes(data)

# Single code/data group (historically called the "8080 model", actually 8086).
# Switch to DS as SS, then print and terminate. Reserved memory below SP.
msg = b"Hello from CP/M-86!\r\n$"
code = bytes.fromhex("8c d8 fa 8e d0 bc 00 08 fb b1 09 ba 00 00 cd e0 31 d2 b1 00 cd e0")
code = code[:12]+struct.pack("<H",0x100+len(code))+code[14:]
single = cmd([(1,bytes(256)+code+msg,0x80,0x100)])
put("CPHELLO.CMD",single)

# Separated code/data, RETF through the synthetic CCP return frame.
smallcode = bytes.fromhex("b1 09 ba 00 01 cd e0 cb")
small = cmd([(1,smallcode,1,1),(2,bytes(256)+b"Small model RETF OK\r\n$",32,32)])
put("CPSMALL.CMD",small)

# Compact: DS base page contains the independently allocated stack group.
stackcode = bytes.fromhex("a1 15 00 fa 8e d0 bc 00 02 fb b1 09 ba 00 01 cd e0 31 d2 b1 00 cd e0")
compact = cmd([(1,stackcode,2,2),(2,bytes(256)+b"Compact stack OK\r\n$",32,32),(4,b"",32,32)])
put("CPSTACK.CMD",compact)

# Automated FCB test. On a disposable disk / directory, allocate a new file,
# write a 128-byte record, reopen/read/compare, close and delete it.
# A near JNZ trampoline is encoded as JZ +3; JMP near fail (8086 only).
code = bytearray()
jumps = []
def emit(hexstr): code.extend(bytes.fromhex(hexstr))
def dx_i(n): code.extend(b"\xba"+struct.pack("<H",n))
def bdos(fn,dx=None):
    if dx is not None: dx_i(dx)
    code.extend(bytes([0xb1,fn,0xcd,0xe0]))
def ok():
    emit("3c 00 74 03 e9 00 00")
    jumps.append(len(code)-2)
fcboff=0x300
dmabuf=0x380
fcb = bytearray(36)
fcb[1:12] = b"CPTEST  $$$"
bdos(22,fcboff);ok()
bdos(26,dmabuf);ok()
bdos(21,fcboff);ok()
bdos(16,fcboff);ok()
# reset current record, re-open
emit("c6 06 20 03 00")
bdos(15,fcboff);ok()
emit("c6 06 80 03 00")
bdos(20,fcboff);ok()
emit("80 3e 80 03 5a 74 03 e9 00 00");jumps.append(len(code)-2)
bdos(16,fcboff);ok()
bdos(19,fcboff);ok()
bdos(9,0x200);bdos(0,0)
fail=len(code)
bdos(9,0x240);bdos(0,0)
for pos in jumps: struct.pack_into("<h",code,pos,fail-(pos+2))
assert len(code)<256
image=bytearray(0x400)
image[0x100:0x100+len(code)]=code
image[0x200:0x200+len(b"CP/M FCB PASS\r\n$")]=b"CP/M FCB PASS\r\n$"
image[0x240:0x240+len(b"CP/M FCB FAIL\r\n$")]=b"CP/M FCB FAIL\r\n$"
image[fcboff:fcboff+36]=fcb
image[dmabuf:dmabuf+128]=bytes([0x5a])*128
put("CPFILES.CMD",cmd([(1,bytes(image),0x80,0x80)]))

# Malformed / unsupported headers: fail before execution or allocation leak.
put("CPTRUNC.CMD",single[:140])
bad=bytearray(single);bad[3]=0x20;put("CPABS.CMD",bad)
bad=bytearray(single);bad[0x7f]=0x80;put("CPFIX.CMD",bad)
bad=bytearray(single);bad[5:9]=struct.pack("<HH",0x100,0x80);put("CPMIN.CMD",bad)
bad=bytearray(small);bad[9]=1;put("CPDUP.CMD",bad)
put("CPTEXT.CMD",b"echo not a CP/M program".ljust(128,b" "))
print("Generated 4 original CP/M-86 CMD fixtures and 6 rejection fixtures")
