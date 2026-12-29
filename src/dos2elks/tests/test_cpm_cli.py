#!/usr/bin/env python3
from pathlib import Path
import subprocess,sys
exe,folder=sys.argv[1],Path(sys.argv[2])
for name in ("CPHELLO.CMD","CPSMALL.CMD","CPSTACK.CMD","CPFILES.CMD"):
    p=subprocess.run([exe,"--check",str(folder/name)],capture_output=True,text=True)
    assert p.returncode==0,(name,p.stderr)
for name in ("CPTRUNC.CMD","CPABS.CMD","CPFIX.CMD","CPMIN.CMD","CPDUP.CMD","CPTEXT.CMD"):
    p=subprocess.run([exe,"--check",str(folder/name)],capture_output=True,text=True)
    assert p.returncode==1,(name,p.returncode,p.stderr)
p=subprocess.run([exe,str(folder/"CPHELLO.CMD")],capture_output=True,text=True)
assert p.returncode==2 and "cannot execute" in p.stderr,p
print("PASS: CP/M CLI 4 valid guests, 6 rejected guests, host execution refused")
