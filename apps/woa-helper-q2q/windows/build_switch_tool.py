"""Builds q2q_switch_to_android.exe (ARM64 for the phone, x64 for the host self-test only).

Same compiler, SDK and hardening flags as scripts/recovery_return.py build_service. The x64 build
runs --self-test (no disk opened) and must refuse every other operation. Nothing is run on the
ARM64 build. Output: build/q2q-switch-to-android-<stamp>/ with manifest.json.

  python apps/woa-helper-q2q/windows/build_switch_tool.py
"""
import hashlib
import json
import os
import struct
import subprocess
from datetime import datetime, timezone
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
SOURCE = HERE / 'q2q_switch_to_android.c'
VERSION = '10.0.26100.6584'
VC = Path('C:/Program Files/Microsoft Visual Studio/18/Enterprise/VC/Tools/MSVC/14.44.35207')


def sha256(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def main():
    packages = ROOT / 'build/wdk-packages'
    sdk = packages / ('Microsoft.Windows.SDK.CPP.' + VERSION) / 'c'
    build = ROOT / 'build' / ('q2q-switch-to-android-' + datetime.now(timezone.utc).strftime('%Y%m%dT%H%M%SZ'))
    build.mkdir(exist_ok=False)
    manifest = {'source_sha256': sha256(SOURCE), 'commands': [], 'outputs': {},
                'purpose': 'Windows-side switch to Android: one verified Android image to the q2q boot partition only; '
                           'x64 accepts --self-test only'}
    for arch, machine in (('x64', 0x8664), ('arm64', 0xaa64)):
        tools = VC / ('bin/Hostx64/' + arch)
        libs = packages / ('Microsoft.Windows.SDK.CPP.' + arch + '.' + VERSION) / 'c'
        includes = [VC / 'include', sdk / 'Include/10.0.26100.0/shared', sdk / 'Include/10.0.26100.0/um',
                    sdk / 'Include/10.0.26100.0/ucrt']
        libraries = [VC / ('lib/' + arch), libs / ('um/' + arch), libs / ('ucrt/' + arch)]
        if any(not p.is_dir() for p in includes + libraries):
            raise SystemExit('Verified local compiler/SDK paths missing')
        env = dict(os.environ)
        env['PATH'] = str(tools) + os.pathsep + env.get('PATH', '')
        output = build / ('q2q_switch_to_android-' + arch + '.exe')
        command = [str(tools / 'cl.exe'), '/nologo', '/TC', '/std:c11', '/O2', '/MT', '/GS', '/guard:cf', '/Qspectre',
                   '/W4', '/WX', '/DUNICODE', '/D_UNICODE', '/D_WIN32_WINNT=0x0A00',
                   *['/I' + str(p) for p in includes], '/Fo' + str(build / (arch + '.obj')), '/Fe' + str(output),
                   str(SOURCE), '/link', '/MACHINE:' + arch.upper(), '/DYNAMICBASE', '/NXCOMPAT', '/GUARD:CF',
                   *['/LIBPATH:' + str(p) for p in libraries], 'advapi32.lib', 'kernel32.lib', 'bcrypt.lib']
        manifest['commands'].append(command)
        result = subprocess.run(command, cwd=build, env=env, capture_output=True)
        with (build / 'build.log').open('ab') as log:
            log.write(result.stdout + result.stderr)
        print((result.stdout + result.stderr).decode('oem', errors='replace'))
        if result.returncode:
            raise SystemExit('Build failed; log preserved: ' + str(build))
        raw = output.read_bytes()
        pe = struct.unpack_from('<I', raw, 0x3c)[0]
        if raw[:2] != b'MZ' or raw[pe:pe + 4] != b'PE\0\0' or struct.unpack_from('<H', raw, pe + 4)[0] != machine:
            raise SystemExit('Actual executable architecture mismatch')
        manifest['outputs'][arch] = {'file': output.name, 'size': len(raw), 'sha256': sha256(output), 'machine': hex(machine)}
    host = build / 'q2q_switch_to_android-x64.exe'
    manifest['self_test'] = subprocess.check_output([str(host), '--self-test'], text=True).strip()
    refusal = subprocess.run([str(host), '--identify'], capture_output=True)
    if refusal.returncode != 50:   # ERROR_NOT_SUPPORTED
        raise SystemExit('x64 executable must refuse all non-self-test operation')
    manifest['x64_runtime_refused'] = True
    (build / 'manifest.json').write_text(json.dumps(manifest, indent=2), encoding='utf-8')
    print('BUILT', build)
    for arch, o in manifest['outputs'].items():
        print(arch, o['sha256'])
    print(manifest['self_test'])


if __name__ == '__main__':
    main()
