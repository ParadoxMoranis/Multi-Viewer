#!/usr/bin/env python3
"""Run identical native acceptance on Windows/macOS/Linux using actual processes."""
import argparse
import os
from pathlib import Path
import subprocess
import sys
import tempfile

parser=argparse.ArgumentParser()
parser.add_argument("build",type=Path)
parser.add_argument("--gui",action="store_true")
args=parser.parse_args()
repo=Path(__file__).resolve().parents[2]
build=args.build.resolve()
exe=build/("study-workbench.exe" if sys.platform=="win32" else "study-workbench")
if sys.platform=="darwin":exe=build/"study-workbench.app/Contents/MacOS/study-workbench"
with tempfile.TemporaryDirectory(prefix="workbench-ci-") as temporary:
    base=Path(temporary)
    env=os.environ.copy()
    env.update(XDG_CONFIG_HOME=str(base/"config"),XDG_CACHE_HOME=str(base/"cache"),XDG_DATA_HOME=str(base/"data"),QT_QPA_PLATFORM="offscreen")
    result=subprocess.run(["ctest","--test-dir",str(build),"--output-on-failure"],env=env,timeout=240)
    for logfile in build.glob("*tests.txt"):
        print(logfile.read_text(encoding="utf-8",errors="replace"),flush=True)
    result.check_returncode()
    subprocess.run([str(exe),"--smoke",str(repo/"tests/fixtures"),"--video-preview","--screenshot",str(build/"native-smoke.png")],env=env,check=True,timeout=150)
    if args.gui:
        env.pop("QT_QPA_PLATFORM",None)
        env.update(XDG_CONFIG_HOME=str(base/"gui-config"),XDG_CACHE_HOME=str(base/"gui-cache"),XDG_DATA_HOME=str(base/"gui-data"))
        env["WORKBENCH_VERIFY_NATIVE_VIDEO"]="1"
        subprocess.run([str(exe),"--smoke",str(repo/"tests/fixtures"),"--video-preview","--screenshot",str(build/"native-platform-smoke.png")],env=env,check=True,timeout=150)
print("Complete native tests, offscreen smoke and requested platform GUI passed.")
