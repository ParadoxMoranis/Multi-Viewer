#!/usr/bin/env python3
import argparse
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import zipfile

parser=argparse.ArgumentParser()
parser.add_argument('archive',type=Path)
parser.add_argument('--fixtures',type=Path,required=True)
args=parser.parse_args()
with tempfile.TemporaryDirectory(prefix='workbench-package-') as temporary:
    root=Path(temporary)
    if sys.platform=='darwin':
        subprocess.run(['ditto','-x','-k',str(args.archive.resolve()),str(root)],check=True)
    else:
        with zipfile.ZipFile(args.archive) as archive: archive.extractall(root)
    if sys.platform=='win32':
        executable=next(root.glob('*/bin/study-workbench.exe'))
    else:
        executable=next(root.glob('*/study-workbench.app/Contents/MacOS/study-workbench'))
        app=executable.parents[2]
        for binary in (app/'Contents/MacOS').iterdir():
            binary.chmod(binary.stat().st_mode|0o111)
    env=os.environ.copy()
    env.update(QT_QPA_PLATFORM='offscreen',XDG_CONFIG_HOME=str(root/'config'),XDG_CACHE_HOME=str(root/'cache'),XDG_DATA_HOME=str(root/'data'))
    if sys.platform=='darwin':
        env['QT_PLUGIN_PATH']=str(app/'Contents/PlugIns')
        env['QT_QPA_PLATFORM_PLUGIN_PATH']=str(app/'Contents/PlugIns/platforms')
    def run_checked(label, command, timeout):
        try:
            result=subprocess.run(command,env=env,timeout=timeout,capture_output=True,text=True)
        except subprocess.TimeoutExpired as error:
            sys.stderr.write(f'{label} timed out after {timeout}s\n')
            for output in (error.stdout, error.stderr):
                if output:
                    sys.stderr.write(output.decode(errors='replace') if isinstance(output,bytes) else output)
            raise SystemExit(1)
        if result.returncode:
            sys.stderr.write(f'{label} exited with status {result.returncode}\n')
            sys.stderr.write(result.stdout)
            sys.stderr.write(result.stderr)
            raise SystemExit(result.returncode)
        return result

    help_result=run_checked('Packaged --help',[str(executable),'--help'],10)
    help_output=help_result.stdout+help_result.stderr
    if 'Usage:' not in help_output or '--help' not in help_output:
        sys.stderr.write('Packaged --help returned success without recognizable usage text\n')
        sys.stderr.write(help_result.stdout)
        sys.stderr.write(help_result.stderr)
        raise SystemExit(1)
    smoke=run_checked('Packaged four-format smoke',[str(executable),'--smoke',str(args.fixtures.resolve()),'--video-preview'],180)
    sys.stdout.write(smoke.stdout)
    sys.stderr.write(smoke.stderr)
print('Extracted native package actual four-format smoke passed')
