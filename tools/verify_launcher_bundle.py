#!/usr/bin/env python3
"""Check a staged native launcher using its own Python/GTK, without game launch."""
import argparse
import json
import os
from pathlib import Path
import subprocess

parser=argparse.ArgumentParser(description=__doc__)
parser.add_argument("root",type=Path)
args=parser.parse_args()
root=args.root.resolve()
env=dict(os.environ,PYTHONHOME=str(root/"payload/python"),PYTHONPATH=str(root/"payload/python/lib/python3.10/site-packages"),
         PYTHONNOUSERSITE="1",LD_LIBRARY_PATH=str(root/"payload/gtk/lib")+":"+str(root/"payload/python/lib"))
python=root/"payload/python/bin/python3"
code='''
import importlib.util,json,pathlib,sys
root=pathlib.Path(sys.argv[1]);s=importlib.util.spec_from_file_location("boot",root/"linux/bootstrap.py");m=importlib.util.module_from_spec(s);s.loader.exec_module(m);m.configure(root)
import gi
gi.require_version("Gtk","3.0");gi.require_version("PangoCairo","1.0")
from gi.repository import Gtk,PangoCairo
assert pathlib.Path(sys.prefix)==root/"payload/python"
assert pathlib.Path(gi.__file__).is_relative_to(root/"payload/python")
libraries=[]
for line in pathlib.Path("/proc/self/maps").read_text().splitlines():
    fields=line.split(maxsplit=5)
    if len(fields)==6 and fields[5].startswith("/") and ".so" in fields[5]:libraries.append(fields[5])
print(json.dumps(dict(python=sys.executable,prefix=sys.prefix,gi=gi.__file__,gtk=Gtk.get_major_version(),libraries=sorted(set(libraries)))))
'''
loaded=subprocess.run([str(python),"-B","-c",code,str(root)],env=env,text=True,capture_output=True)
if loaded.returncode:raise SystemExit(loaded.stdout+loaded.stderr)
details=json.loads(loaded.stdout)
allowed={"libc.so.6","libm.so.6","libpthread.so.0","libdl.so.2","librt.so.1","libresolv.so.2","libutil.so.1","ld-linux-x86-64.so.2","libstdc++.so.6","libgcc_s.so.1"}
outside=[name for name in details["libraries"] if not Path(name).is_relative_to(root) and Path(name).name not in allowed and "/gconv/" not in name]
if outside:raise SystemExit("Unexpected host GTK/Python libraries: "+repr(outside))
status=subprocess.run([str(python),"-B",str(root/"payload/setup_backend.py"),"--root",str(root),"status"],env=env,text=True,capture_output=True)
if status.returncode:raise SystemExit(status.stdout+status.stderr)
events=[json.loads(line) for line in status.stdout.splitlines() if line.strip()]
assert events[-1]["event"]=="result" and events[-1]["ok"] is True
details.update(backend=events,non_system_host_libraries=outside)
print(json.dumps(details,indent=2))
