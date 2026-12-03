"""Plan the ADD (or, with --undo, the exact REMOVAL) of REG_SZ values of ONE existing key on LOCAL copies of the phone's SYSTEM hive.

Host only: it never touches the phone. It is the path for a session without an elevated shell (the project tool over TWRP + mass
storage is scripts/q2q_offline_setsz.py, same request). Modelled on build/q2q-dataup-switcharm-20261127/test-hooks/p5_flag_edit.py:
the pulled SYSTEM + LOGs are backed up under backups/<tag>-<stamp>/config, copied to working/, the transactions are replayed on
that copy, the values are changed on ANOTHER copy (SYSTEM-planned) by the hivex copy-only worker, and the logical fingerprints
before / after must differ in exactly the named value paths. Nothing is written back here: the phone-owning agent pushes
working/SYSTEM-planned over Windows/System32/config/SYSTEM only if the phone's SYSTEM and LOGs still have the sha256 recorded in
manifest.json, then checks the sha256 of the written file once.

  python plan_sz_values.py <folder with SYSTEM, SYSTEM.LOG1, SYSTEM.LOG2> <key under ControlSet001> NAME=TEXT [...] --tag <tag> [--undo]
     add : every value must be absent.        --undo : every value must equal TEXT; it is deleted.
"""
import argparse
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'scripts'))
sys.path.insert(0, str(ROOT / 'build' / 'windows-acpi-tools'))


def sz(text):
    return [1, (text + '\0').encode('utf-16-le').hex()]


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('source')
    p.add_argument('key')
    p.add_argument('values', nargs='+')
    p.add_argument('--tag', required=True)
    p.add_argument('--undo', action='store_true')
    a = p.parse_args()
    import q2q_user_test_boot as utb
    from Registry import Registry
    from prepare_acpi_diagnostics import fingerprint_tree, changed_paths
    from q2q_replay_known_cases import replay_copy
    key = 'ControlSet001\\' + a.key.strip('\\')
    wanted = dict(item.split('=', 1) for item in a.values)
    source = Path(a.source).resolve()
    names = ('SYSTEM', 'SYSTEM.LOG1', 'SYSTEM.LOG2')
    if any(not (source / n).is_file() for n in names):
        raise SystemExit('Complete SYSTEM/LOGs required')
    backup = ROOT / 'backups' / (a.tag + '-' + utb.now())
    working = backup / 'working'
    (backup / 'config').mkdir(parents=True)
    working.mkdir()
    files = {}
    for n in names:
        shutil.copyfile(source / n, backup / 'config' / n)
        shutil.copyfile(backup / 'config' / n, working / n)
        files[n] = utb.sha(backup / 'config' / n)
        if utb.sha(source / n) != files[n] or utb.sha(working / n) != files[n]:
            raise SystemExit('copy of ' + n + ' not verified')
    replay = replay_copy(working / 'SYSTEM', ROOT)
    before_fp = fingerprint_tree(working / 'SYSTEM')
    hive = Registry.Registry(str(working / 'SYSTEM'))
    if any(hive.open('Select').value(n).value() != 1 for n in ('Current', 'Default')):
        raise SystemExit('Unexpected active control set')
    current = utb.reg_values(hive, key)
    sets = []
    for name, text in wanted.items():
        if a.undo:
            if current.get(name) != sz(text):
                raise SystemExit('Current %s\\%s = %r, expected %r; nothing planned' % (key, name, current.get(name), sz(text)))
            sets.append(dict(key=key, name=name, type=1, before=sz(text), after=None))
        else:
            if name in current:
                raise SystemExit('%s\\%s already exists (%r); nothing planned' % (key, name, current[name]))
            sets.append(dict(key=key, name=name, type=1, before=None, after=sz(text)))
    expected = sorted('\\' + key + '\\@' + name for name in wanted)
    request = dict(source=(working / 'SYSTEM').relative_to(ROOT).as_posix(), output=(working / 'SYSTEM-planned').relative_to(ROOT).as_posix(), set=sets)
    utb.write(backup / 'request.json', request)
    wsl = lambda q: '/mnt/c/' + str(Path(q).resolve().relative_to(Path('C:/'))).replace('\\', '/')
    result = subprocess.run(['wsl', '--exec', '/usr/bin/python3', wsl(utb.WORKER), wsl(backup / 'request.json')], cwd=ROOT, capture_output=True)
    (backup / 'hivex.log').write_bytes(result.stdout + result.stderr)
    if result.returncode:
        raise SystemExit('Copy-only worker failed; see ' + str(backup / 'hivex.log'))
    planned = working / 'SYSTEM-planned'
    after_fp = fingerprint_tree(planned)
    delta = sorted(changed_paths(before_fp, after_fp))
    utb.write(backup / 'before-fingerprint.json', before_fp)
    utb.write(backup / 'after-fingerprint.json', after_fp)
    if delta != expected:
        raise SystemExit('Planned delta differs; do NOT write anything back: %r expected %r' % (delta, expected))
    got = utb.reg_values(Registry.Registry(str(planned)), key)
    for name, text in wanted.items():
        if (name in got) != (not a.undo) or (not a.undo and got[name] != sz(text)):
            raise SystemExit('Planned value %s is wrong; do NOT write anything back' % name)
    utb.write(backup / 'manifest.json', dict(state='planned-not-applied', tag=a.tag, undo=a.undo, key=key, values=wanted, phone_files_sha256=files,
                                             replay=replay, delta=delta, planned=str(planned), planned_sha256=utb.sha(planned),
                                             other_values_of_key=sorted(n for n in got if n not in wanted)))
    print('SZ-PLANNED', 'undo' if a.undo else 'add', key, sorted(wanted), 'delta', delta)
    print('PHONE', files['SYSTEM'], files['SYSTEM.LOG1'], files['SYSTEM.LOG2'])
    print('PLANNED', utb.sha(planned), planned)


if __name__ == '__main__':
    main()
