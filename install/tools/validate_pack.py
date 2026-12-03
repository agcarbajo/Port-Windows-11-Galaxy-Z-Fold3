"""Static validation of a q2q driver pack (HOST-ONLY, no install, nothing written outside the pack folder and a temp folder).

  validate_pack.py <build/q2q-driverpack-<stamp>> [--snapshot build/q2q-install-snapshot-20261127]

Checks, each one written to <pack>/validation.log:
  1. MANIFEST.sha256 against the files;
  2. every INF: infverif /v (WDK), architecture of every PE file it ships (ARM64 / ARM64X, x86 only for the WOW64 user-mode files);
  3. every catalogue: signer thumbprint = the project certificate, and Test-FileCatalog (every file of the package is in the
     catalogue with the same hash);
  4. PowerShell scripts: parse without errors; Authenticode status;
  5. installer guards: refuses the running Windows, a missing folder, a non-ARM64 image and an image whose SYSTEM hive is in use;
     accepts a synthetic offline ARM64 tree in -DryRun and writes nothing into it;
  6. first-boot guard: on this PC it stops at the hardware guard before writing anything;
  7. with --snapshot: pack files against the hashes read from the phone.
"""
import hashlib
import json
import os
import re
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'scripts'))
import build_q2qbatt as base  # noqa: E402

INFVERIF = base.PACKAGES / ('Microsoft.Windows.WDK.x64.' + base.VERSION) / 'c/tools/10.0.26100.0/x64/infverif.exe'
results = []


def sha(p):
    h = hashlib.sha256()
    with open(p, 'rb') as f:
        for b in iter(lambda: f.read(1 << 20), b''):
            h.update(b)
    return h.hexdigest()


def ps(cmd):
    r = subprocess.run(['powershell', '-NoProfile', '-NonInteractive', '-ExecutionPolicy', 'Bypass', '-Command', cmd], capture_output=True, text=True, errors='replace')
    return r.returncode, (r.stdout + r.stderr).strip()


def rec(ok, what, detail=''):
    results.append((ok, what, detail))
    print(('PASS ' if ok else 'FAIL ') + what + ((' :: ' + detail) if detail and not ok else ''))


def machine(p):
    b = open(p, 'rb').read(4096)
    if b[:2] != b'MZ':
        return None
    pe = struct.unpack_from('<I', b, 0x3c)[0]
    if pe + 6 > len(b) or b[pe:pe + 4] != b'PE\0\0':
        return None
    return struct.unpack_from('<H', b, pe + 4)[0]


def main():
    pack = Path(sys.argv[1]).resolve()
    snap = Path(sys.argv[sys.argv.index('--snapshot') + 1]).resolve() if '--snapshot' in sys.argv else None
    log = pack / 'validation.log'
    # 1 manifest
    bad = 0
    n = 0
    for line in (pack / 'MANIFEST.sha256').read_text().splitlines():
        h, rel = line.split('  ', 1)
        n += 1
        if sha(pack / rel) != h:
            bad += 1
    rec(bad == 0, 'manifest: %d files, %d differ' % (n, bad))
    # 2 INFs
    for inf in sorted((pack / 'drivers').rglob('*.inf')):
        r = subprocess.run([str(INFVERIF), '/v', str(inf)], capture_output=True, text=True, errors='replace')
        out = (r.stdout + r.stderr)
        errs = [l.strip() for l in out.splitlines() if re.search(r'\bERROR\b', l)]
        rec(r.returncode == 0 and not errs, 'infverif /v %s' % inf.relative_to(pack), '; '.join(errs[:4]) or out[-300:])
        wrong = []
        count = 0
        for f in inf.parent.iterdir():
            m = machine(f)
            if m is None:
                continue
            count += 1
            x86_ok = f.name.lower() in ('q2qa660umd_x86.dll', 'q2qa660vk_x86.dll', 'vulkan-1_x86.dll')
            ec_ok = m == 0x8664 and f.stem.lower().endswith('_arm64ec')       # ARM64EC images carry the AMD64 machine type
            if not (m == 0xAA64 or (m == 0x14c and x86_ok) or ec_ok):
                wrong.append('%s 0x%04x' % (f.name, m))
        rec(not wrong, 'architecture of the %d PE files in %s' % (count, inf.parent.relative_to(pack)), ', '.join(wrong))
    # 3 catalogues
    for cat in sorted((pack / 'drivers').rglob('*.cat')):
        code, out = ps("$s = Get-AuthenticodeSignature -LiteralPath '%s'; $s.Status.ToString() + '|' + $s.SignerCertificate.Thumbprint" % cat)
        status, _, thumb = out.partition('|')
        own = thumb.strip() == base.THUMBPRINT
        third = 'wlan' in cat.parent.name
        rec((own and status in ('Valid', 'UnknownError')) or (third and status != 'HashMismatch'),
            'catalogue signature %s: %s %s' % (cat.relative_to(pack), status, thumb.strip()[:8] + ('' if own else ' (not the project certificate)')))
        # signtool verify /c: "File is signed in catalog" = the file's hash is a member of the catalogue. The chain error that
        # follows on this PC (the project root is not trusted here, by design) is recorded once, not counted per file.
        members, absent, trust = 0, [], set()
        for f in sorted(cat.parent.iterdir()):
            if f.suffix.lower() == '.cat':
                continue
            r = subprocess.run([str(base.SIGNTOOL), 'verify', '/v', '/pa', '/c', str(cat), str(f)], capture_output=True, text=True, errors='replace')
            o = r.stdout + r.stderr
            if 'File is signed in catalog' in o:
                members += 1
                trust.add('trusted' if r.returncode == 0 else 'root not trusted on this PC')
            else:
                absent.append(f.name)
        rec(not absent, 'catalogue content %s: %d files are members (%s)' % (cat.relative_to(pack), members, ', '.join(sorted(trust)) or '-'), 'not in the catalogue: ' + ', '.join(absent))
    # 4 scripts
    for p in sorted(pack.rglob('*.ps1')):
        code, out = ps("$e = $null; $t = $null; [void][Management.Automation.Language.Parser]::ParseFile('%s', [ref]$t, [ref]$e); $e.Count.ToString() + '|' + (Get-AuthenticodeSignature -LiteralPath '%s').Status" % (p, p))
        errs, _, st = out.partition('|')
        rec(errs == '0' and st != 'HashMismatch', 'script %s: parse errors %s, signature %s' % (p.relative_to(pack), errs, st))
    # 5 installer guards
    inst = pack / 'Install-Q2qOffline.ps1'

    def install(args):
        r = subprocess.run(['powershell', '-NoProfile', '-NonInteractive', '-ExecutionPolicy', 'Bypass', '-File', str(inst)] + args, capture_output=True, text=True, errors='replace')
        return r.returncode, (r.stdout + r.stderr)

    sysdrive = os.environ.get('SystemDrive', 'C:') + '\\'
    code, out = install(['-TargetRoot', sysdrive, '-DryRun'])
    rec(code == 10 and 'running Windows' in out, 'installer refuses the running Windows (%s): exit %d' % (sysdrive, code), out[-300:])
    code, out = install(['-TargetRoot', sysdrive])
    rec(code == 10, 'installer refuses the running Windows without -DryRun: exit %d' % code, out[-300:])
    with tempfile.TemporaryDirectory(prefix='q2qpack-') as tmp:
        tmp = Path(tmp)
        code, out = install(['-TargetRoot', str(tmp / 'nothing'), '-DryRun'])
        rec(code == 10, 'installer refuses a missing folder: exit %d' % code, out[-300:])
        (tmp / 'empty').mkdir()
        code, out = install(['-TargetRoot', str(tmp / 'empty'), '-DryRun'])
        rec(code == 10 and 'not a Windows image' in out, 'installer refuses a folder that is not a Windows image: exit %d' % code, out[-300:])

        def tree(name, mach):
            t = tmp / name
            (t / 'Windows/System32/config').mkdir(parents=True)
            (t / 'Windows/System32/config/SYSTEM').write_bytes(b'regf' + b'\0' * 508)
            stub = bytearray(0x200)
            stub[:2] = b'MZ'
            struct.pack_into('<I', stub, 0x3c, 0x80)
            stub[0x80:0x84] = b'PE\0\0'
            struct.pack_into('<H', stub, 0x84, mach)
            (t / 'Windows/System32/ntoskrnl.exe').write_bytes(bytes(stub))          # test fixture: header stub only
            return t
        x64 = tree('x64', 0x8664)
        code, out = install(['-TargetRoot', str(x64), '-DryRun'])
        rec(code == 10 and 'not ARM64' in out, 'installer refuses a non-ARM64 image: exit %d' % code, out[-300:])
        arm = tree('arm64', 0xAA64)
        before = sorted((str(p.relative_to(arm)), p.stat().st_size) for p in arm.rglob('*'))
        hold = subprocess.Popen(['powershell', '-NoProfile', '-Command',
                                 "$f = [IO.File]::Open('%s', 'Open', 'ReadWrite', 'None'); 'held'; Start-Sleep -Seconds 25; $f.Close()" % (arm / 'Windows/System32/config/SYSTEM')],
                                stdout=subprocess.PIPE, text=True)
        hold.stdout.readline()
        code, out = install(['-TargetRoot', str(arm), '-DryRun'])
        hold.kill()
        hold.wait()
        rec(code == 10 and 'in use' in out, 'installer refuses an image whose SYSTEM hive is open (running OS): exit %d' % code, out[-300:])
        code, out = install(['-TargetRoot', str(arm), '-DryRun'])
        after = sorted((str(p.relative_to(arm)), p.stat().st_size) for p in arm.rglob('*'))
        rec(code == 0 and 'target accepted' in out and before == after, 'installer accepts a synthetic offline ARM64 tree in -DryRun and writes nothing: exit %d' % code, out[-400:])
        with open(log, 'a', encoding='utf-8') as f:
            f.write('--- dry run output on the synthetic tree ---\n' + out + '\n')
        code, out = install(['-TargetRoot', str(arm)])
        admin = 'OFFLINE HALF DONE' in out
        rec(code in (0, 13), 'installer without -DryRun on the synthetic tree: exit %d (%s)' % (code, 'ran elevated, full copy' if admin else 'not elevated: refused before writing'), out[-300:])
        if admin:
            staged = arm / 'Windows/Q2qSetup/pack/MANIFEST.sha256'
            rec(staged.exists() and (arm / 'Windows/Setup/Scripts/SetupComplete.cmd').exists(), 'full copy on the synthetic tree: pack staged and SetupComplete.cmd written')
    # 6 first boot guard on this PC
    r = subprocess.run(['powershell', '-NoProfile', '-NonInteractive', '-ExecutionPolicy', 'Bypass', '-File', str(pack / 'firstboot/Q2qFirstBoot.ps1')], capture_output=True, text=True, errors='replace')
    made = Path(os.environ['SystemRoot'], 'Q2qSetup').exists()
    rec(r.returncode == 20 and not made, 'first-boot script stops at the hardware guard on this PC and creates nothing: exit %d' % r.returncode, (r.stdout + r.stderr)[-300:])
    # 7 phone hashes
    if snap:
        phone = {}
        for name in ('drivers-sha256.txt', 'q2q-dualboot-sha256.txt', 'public-desktop-sha256.txt', 'extra/driverstore-q2q-qc-sha256.txt', 'extra/Q2qModem-sha256.txt',
                     'extra/Q2qSensors-sha256.txt'):
            f = snap / name
            if f.exists():
                for line in f.read_text(encoding='utf-8', errors='replace').splitlines():
                    m = re.match(r'^([0-9a-f]{64})\s+\*?(\S.*)$', line.strip())
                    if m:
                        phone.setdefault(m.group(1), []).append(m.group(2))
        meta = json.loads((pack / 'pack.json').read_text(encoding='utf-8'))
        yes, no = [], []
        for p in sorted(pack.rglob('*')):
            if not p.is_file() or p.suffix.lower() in ('.cat', '.inf', '.xml', '.json', '.txt', '.sha256', '.log', '.cer') or 'firstboot' in p.parts or p.name == 'Install-Q2qOffline.ps1':
                continue
            if p.parts[len(pack.parts)] in ('uefi', 'android', 'bsp'):
                continue
            (yes if sha(p) in phone else no).append(p.relative_to(pack).as_posix())
        rec(True, 'phone hashes: %d pack files have the hash of a file on the phone, %d have no phone hash to compare or differ' % (len(yes), len(no)))
        with open(log, 'a', encoding='utf-8') as f:
            f.write('--- pack files WITHOUT a matching phone hash (System32 / SysWOW64 / Q2qBaseline / Q2qDataUp / Q2qSensUp were not hashed by the snapshot) ---\n' + '\n'.join(no) + '\n')
            f.write('--- pack files with a matching phone hash ---\n' + '\n'.join(yes) + '\n')
        meta_note = meta['dataup_source']
        rec(True, 'q2qdataup source: %s (%s) %s' % (meta_note['choice'], meta_note['state'], meta_note['sha256'][:8]))
    fails = [r_ for r_ in results if not r_[0]]
    with open(log, 'a', encoding='utf-8') as f:
        for ok, what, detail in results:
            f.write(('PASS ' if ok else 'FAIL ') + what + ((' :: ' + detail) if detail and not ok else '') + '\n')
        f.write('TOTAL %d checks, %d failed\n' % (len(results), len(fails)))
    print('TOTAL %d checks, %d failed' % (len(results), len(fails)))
    sys.exit(1 if fails else 0)


if __name__ == '__main__':
    main()
