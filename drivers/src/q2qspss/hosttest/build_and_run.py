"""Build and run the host test of the q2qspss sec_nvm server (x64 user mode; 2026-12-09. The NVM files go to a
fresh temporary directory given on the command line (never C:\\ProgramData)."""
import os, subprocess, sys, tempfile, shutil
from pathlib import Path
HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
sys.path.insert(0, str(ROOT / 'scripts'))
import build_q2qbatt as base  # noqa: E402
tools = base.VC / 'bin/Hostx64/x64'
sdk = base.PACKAGES / ('Microsoft.Windows.SDK.CPP.' + base.VERSION) / 'c'
sdkx = base.PACKAGES / ('Microsoft.Windows.SDK.CPP.x64.' + base.VERSION) / 'c'
inc = [HERE / 'inc', base.VC / 'include', sdk / 'Include/10.0.26100.0/shared', sdk / 'Include/10.0.26100.0/ucrt',
       sdk / 'Include/10.0.26100.0/um']
libs = [base.VC / 'lib/x64', sdkx / 'ucrt/x64', sdkx / 'um/x64']
work = Path(tempfile.mkdtemp(prefix='q2qspss-host-'))
nvm = work / 'nvm'
nvm.mkdir()
exe = work / 'test.exe'
res = subprocess.run([str(tools / 'cl.exe'), '/nologo', '/W4', '/wd4100', '/wd4189', '/Zi', '/Od', *['/I' + str(p) for p in inc],
                      str(HERE / 'test.c'), '/Fe' + str(exe), '/Fo' + str(work) + '\\', '/link',
                      *['/LIBPATH:' + str(p) for p in libs], 'ntdll.lib'], capture_output=True, text=True, cwd=work)
print(res.stdout[-4000:], res.stderr[-2000:])
if res.returncode:
    raise SystemExit('build failed')
run = subprocess.run([str(exe), '\\??\\' + str(nvm), str(work / 'log.txt')], capture_output=True, text=True)
print(run.stdout)
print('--- driver log ---')
print((work / 'log.txt').read_text(errors='replace')[-6000:])
print('files:', sorted((p.name, p.stat().st_size) for p in nvm.iterdir()))
shutil.rmtree(work, ignore_errors=True)
sys.exit(run.returncode)
