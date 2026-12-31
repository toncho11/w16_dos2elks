#!/usr/bin/env python3
from pathlib import Path
import subprocess,sys
exe,folder=sys.argv[1],Path(sys.argv[2])
for name in ("HELLO.COM","EXIT.COM","HELLO.EXE","BIG.EXE","API3.COM","ZSTACK.EXE","HISTACK.EXE","PSPBASE.EXE","MZSTACK.EXE","SSWITCH.COM","EDITAPI.COM"):
    p=subprocess.run([exe,"--check",str(folder/name)],capture_output=True,text=True)
    assert p.returncode==0,(name,p.stderr)
for name in ("TRUNC.EXE","BADREL.EXE","BADSTACK.EXE","BADIP.EXE","NOTMZ.EXE","TOOBIG.COM","BADMAX.EXE","BADSS.EXE","BADPSP.EXE"):
    p=subprocess.run([exe,"--check",str(folder/name)],capture_output=True,text=True)
    assert p.returncode==1,(name,p.returncode,p.stderr)
p=subprocess.run([exe,"--backend=kernel",str(folder/"HELLO.COM")],capture_output=True,text=True)
assert p.returncode==2 and "unavailable" in p.stderr,p
p=subprocess.run([exe,str(folder/"HELLO.COM")],capture_output=True,text=True)
assert p.returncode==2,p
print("PASS: CLI accepts 11 valid guests, rejects 9 malformed guests; unavailable backends fail closed")

for name in ("VGATEST.COM","VGA13.COM","VGASW.COM",
             "VGA0D.COM","VGA0DT.COM","VGA0E.COM","VGA0ET.COM",
             "VGA10.COM","VGA10T.COM","VGA12.COM","VGA12T.COM"):
    p=subprocess.run([exe,"--vga","--check",str(folder/name)],capture_output=True,text=True)
    assert p.returncode==0,(name,p.stderr)
    p=subprocess.run([exe,"--vga",str(folder/name)],capture_output=True,text=True)
    assert p.returncode==2 and "unavailable" in p.stderr,p
print("PASS: VGA COM fixtures load; native VGA execution refused on host")

for switches in ([],["--raw-keyboard"],["--no-raw-keyboard"],
                 ["--raw-keyboard","--no-raw-keyboard"],
                 ["--no-raw-keyboard","--raw-keyboard"]):
    p=subprocess.run([exe,*switches,"--check",str(folder/"RAWKEY.COM")],capture_output=True,text=True)
    assert p.returncode==0,p
    p=subprocess.run([exe,*switches,str(folder/"RAWKEY.COM")],capture_output=True,text=True)
    assert p.returncode==2 and "unavailable" in p.stderr,p
p=subprocess.run([exe,"--help"],capture_output=True,text=True)
assert p.returncode==0 and "--no-raw-keyboard" in p.stderr,p
print("PASS: automatic/explicit raw keyboard options and RAWKEY.COM load; host execution refused")
