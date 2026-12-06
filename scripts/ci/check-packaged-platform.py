#!/usr/bin/env python3
import argparse
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import zipfile

p=argparse.ArgumentParser()
p.add_argument('archive',type=Path)
p.add_argument('--fixtures',type=Path,required=True)
a=p.parse_args()
with tempfile.TemporaryDirectory(prefix='workbench-package-') as d:
 root=Path(d)
 if sys.platform=='darwin':subprocess.run(['ditto','-x','-k',str(a.archive.resolve()),str(root)],check=True)
 else:
  with zipfile.ZipFile(a.archive) as z:z.extractall(root)
 if sys.platform=='win32':exe=next(root.glob('*/bin/study-workbench.exe'))
 else:
  exe=next(root.glob('*/study-workbench.app/Contents/MacOS/study-workbench'))
  for f in exe.parent.iterdir():f.chmod(f.stat().st_mode|0o111)
 env=os.environ.copy();env.update(QT_QPA_PLATFORM='offscreen',XDG_CONFIG_HOME=str(root/'config'),XDG_CACHE_HOME=str(root/'cache'),XDG_DATA_HOME=str(root/'data'))
 subprocess.run([str(exe),'--help'],env=env,check=True,timeout=20)
 subprocess.run([str(exe),'--smoke',str(a.fixtures.resolve()),'--video-preview'],env=env,check=True,timeout=150)
print('Extracted native package actual four-format smoke passed')
