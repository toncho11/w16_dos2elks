#!/usr/bin/env python3
"""Optional actual 8086 router-assembly tests on Linux (GNU binutils + Unicorn).

The emulator runs the assembled entry gates, not a C reimplementation.
Stubs stand in for the W16 thunk and previous vectors; this is not ELKS.
"""
import os
from pathlib import Path
import struct
import subprocess
import tempfile

try:
    from unicorn import Uc, UC_ARCH_X86, UC_MODE_16, UC_HOOK_CODE
    from unicorn.x86_const import (
        UC_X86_REG_AX, UC_X86_REG_BX, UC_X86_REG_CX, UC_X86_REG_DX,
        UC_X86_REG_SI, UC_X86_REG_DI, UC_X86_REG_BP, UC_X86_REG_DS,
        UC_X86_REG_ES, UC_X86_REG_SS, UC_X86_REG_SP, UC_X86_REG_CS,
        UC_X86_REG_IP, UC_X86_REG_EFLAGS,
    )
except ImportError as exc:
    raise SystemExit("Install Python unicorn for the optional test-router target") from exc

src = Path(__file__).resolve().parents[2]
CODE, TABLE, HOSTSS = 0x1000, 0x1800, 0x7000
LO, HI, KEY = 0x2000, 0x6000, 0x5ff0
VECTORS = (0x21, 0x2f, 0x20, 0x10, 0x16, 0x1a, 0x33)
REGS = (UC_X86_REG_AX, UC_X86_REG_BX, UC_X86_REG_CX, UC_X86_REG_DX,
        UC_X86_REG_SI, UC_X86_REG_DI, UC_X86_REG_BP, UC_X86_REG_DS,
        UC_X86_REG_ES)

def words(*v):
    return struct.pack("<" + "H"*len(v), *v)

def run_cmd(*args, **kw):
    return subprocess.check_output(args, **kw)

def build(tmp, dos):
    def assemble(name, path, *defines):
        pp = run_cmd(os.environ.get("HOSTCC", "cc"), "-E", "-P", "-x",
                     "assembler-with-cpp", *defines, str(path))
        subprocess.run(["as", "--32", "-o", str(tmp/name)],
                       input=b".code16\n"+pp, check=True)
    router = src/"dos2elks/int21-route-dos.S" if dos else src/"int21-route.S"
    assemble("router.o", router,
             *(("-DDOS2ELKS_RANGE_ROUTER",) if dos else ()))
    stub = tmp/"stub.S"
    stub.write_text(".code16\n.text\n.global w16_int21,old_entry,return_entry\n"
                    "w16_int21: hlt\nold_entry: hlt\nreturn_entry: hlt\n")
    assemble("stub.o", stub)
    objects = ["router.o", "stub.o"]
    if dos:
        assemble("bios.o", src/"dos2elks/bios_hooks.S")
        objects.append("bios.o")
    elf = tmp/"gates.elf"
    run_cmd("ld", "-m", "elf_i386", "-Ttext", "0", "-e", "w16_int21_router",
            "-o", str(elf), *(str(tmp/n) for n in objects))
    run_cmd("objcopy", "-O", "binary", "-j", ".text", str(elf), str(tmp/"gates.bin"))
    syms = {}
    for line in run_cmd("nm", "-n", str(elf)).decode().splitlines():
        fields = line.split()
        if len(fields) == 3:
            syms[fields[2]] = int(fields[0], 16)
    return (tmp/"gates.bin").read_bytes(), syms

class Machine:
    def __init__(self, binary, syms):
        self.u = Uc(UC_ARCH_X86, UC_MODE_16)
        self.u.mem_map(0, 0x110000)
        self.u.mem_write(CODE*16, binary)
        self.s = syms
        self.end = None
        self.stops = {CODE*16+syms[x]:x for x in
                      ("w16_int21","old_entry","return_entry")}
        self.u.hook_add(UC_HOOK_CODE,self.hook)
        for v in VECTORS:
            self.u.mem_write(v*4, words(syms["old_entry"],CODE))
    def hook(self,u,address,size,data):
        if address in self.stops:
            self.end = self.stops[address]
            u.emu_stop()
    def execute(self, seg, off):
        self.end = None
        self.u.reg_write(UC_X86_REG_CS,seg)
        self.u.reg_write(UC_X86_REG_IP,off)
        self.u.emu_start(seg*16+off,0,count=10000)
        assert self.end is not None, ("no return/chain",seg,off)
        return self.end
    def stack(self,ss,sp,data):
        self.u.reg_write(UC_X86_REG_SS,ss)
        self.u.reg_write(UC_X86_REG_SP,sp)
        # 8086 stack-offset wrapping is deliberately tested as a rejection.
        for i,b in enumerate(data):
            self.u.mem_write(ss*16+((sp+i)&0xffff),bytes([b]))
    def call(self,name,*args):
        self.stack(HOSTSS,0x4000,words(self.s["return_entry"],CODE,*args))
        self.u.reg_write(UC_X86_REG_DS,HOSTSS)
        self.u.reg_write(UC_X86_REG_ES,HOSTSS)
        self.u.reg_write(UC_X86_REG_EFLAGS,0x202)
        assert self.execute(CODE,self.s[name])=="return_entry",name
        return self.u.reg_read(UC_X86_REG_AX)&0xffff
    def vector(self,v):
        off,seg=struct.unpack("<HH", self.u.mem_read(4*v,4))
        return off,seg
    def install(self,dos):
        if dos:
            assert self.call("dos_range_set",LO,HI)==0
            assert self.call("dos_range_set",HI,LO)==0xffff
            assert self.call("dos_range_set",LO,0xa001)==0xffff
        self.u.mem_write(TABLE*16,words(1))
        old=self.vector(0x21)
        mux=self.vector(0x2f)
        assert self.call("w16_route_begin",TABLE,*old,*mux)==1
        assert self.call("w16_route_add",TABLE,KEY,self.s["w16_int21"],CODE,
                         self.s["w16_int21_router"],CODE,HOSTSS)==3
        sig=struct.unpack("<HHH",self.u.mem_read(CODE*16+self.s["w16_int21_router"]+2,6))
        assert sig==(0x3157,0x5236,0x8003 if dos else 3),sig
        if dos:
            assert self.call("dos_hooks_install")==0
    def interrupt(self,v,ss,q,ax=0x1234):
        # q is SP after the CPU pushed IP, CS, FLAGS, just as on ELKS.
        regs=[ax,0x5678,0x4321,0x7654,0x9876,0x3456,0x2468,0x3579,0x6543]
        for r,val in zip(REGS,regs):
            self.u.reg_write(r,val)
        frame=words(self.s["return_entry"],CODE,0x0247)
        self.stack(ss,q,frame)
        self.u.reg_write(UC_X86_REG_EFLAGS,0x0047)
        off,seg=self.vector(v)
        dest=self.execute(seg,off)
        assert [self.u.reg_read(r)&0xffff for r in REGS]==regs,(v,ss,q,dest)
        assert self.u.reg_read(UC_X86_REG_SS)==ss
        assert self.u.reg_read(UC_X86_REG_SP)==((q+6)&0xffff if dest=="return_entry" else q)
        assert bytes(self.u.mem_read(ss*16+((q+i)&0xffff),1)[0] for i in range(6))==frame
        return dest

def check_dos(tmp):
    m=Machine(*build(tmp,True))
    m.install(True)
    cases=[
        (KEY,0x80,True),            # registered original SS
        (0x3010,0x100,True),        # entirely different SS
        (0x1ff0,0x114,True),        # alias just below lower paragraph
        (0x2000,20,True),           # exact lower frame+scratch boundary
        (KEY,0xfa,True),            # last frame byte exactly arena end-1
        (0x2000,0xfffa,True),       # initial SP=0, contiguous frame
        (KEY,0xfb,False),           # crosses end despite original SS
        (0x1ff0,0x113,False),       # one byte below lower boundary
        (0x2000,19,False),          # thunk would wrap SP
        (0x2000,0xfffb,False),      # hardware frame would wrap SP
        (0xffff,0x100,False),       # paragraph arithmetic wraps 1 MiB
        (HOSTSS,0x4000,False),      # native ELKS stack
    ]
    n=0
    for ss,q,match in cases:
        for v in VECTORS:
            expect=("return_entry" if v==0x2f else "w16_int21") if match else "old_entry"
            got=m.interrupt(v,ss,q,0x1600 if v==0x2f else 0x1234)
            assert got==expect,(v,ss,q,got,expect)
            if match and v not in (0x21,0x2f):
                assert m.call("dos_take_vector")==v
                assert m.call("dos_take_vector")==0x21
            n+=1
        assert m.interrupt(0x2f,ss,q,0x1680)==("w16_int21" if match else "old_entry")
        if match:
            assert m.call("dos_take_vector")==0x2f
            assert m.call("dos_take_vector")==0x21
        n+=1
    assert m.interrupt(0x2f,0x3010,0x100,0x1601)=="old_entry"
    # If the mouse vector is reassigned externally, no other saved vector
    # may be removed until all five owners match again.
    saved={v:m.vector(v) for v in VECTORS}
    m.u.mem_write(0x33*4,words(m.s["old_entry"],CODE))
    assert m.call("dos_hooks_remove")==0xffff
    assert all(m.vector(v)==saved[v] for v in VECTORS if v!=0x33)
    m.u.mem_write(0x33*4,words(*saved[0x33]))
    # Restore BIOS vectors then router; nothing may still reference its code.
    assert m.call("dos_hooks_remove")==0
    m.u.mem_write(TABLE*16+2,words(0))
    assert m.call("w16_route_finish")==1
    assert m.call("dos_range_set",0,0)==0
    assert all(m.vector(v)==(m.s["old_entry"],CODE) for v in VECTORS)
    print(f"PASS: {n} actual DOS gate cases, INT2F filter, vector lifecycle")

def check_w16(tmp):
    m=Machine(*build(tmp,False))
    m.install(False)
    assert m.interrupt(0x21,KEY,0x80)=="w16_int21"
    assert m.interrupt(0x21,0x3010,0x100)=="old_entry"
    assert m.interrupt(0x2f,KEY,0x80,0x1600)=="return_entry"
    assert m.interrupt(0x2f,KEY,0x80,0x1680)=="old_entry"
    assert m.interrupt(0x2f,0x3010,0x100,0x1600)=="old_entry"
    print("PASS: original W16 exact-SS routing unchanged")

with tempfile.TemporaryDirectory(prefix="dos-gates-") as directory:
    tmp=Path(directory)
    check_dos(tmp)
    check_w16(tmp)
