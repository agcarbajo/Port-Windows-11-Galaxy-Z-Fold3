#!/usr/bin/env python3
"""Reproducible build of the Galaxy Z Fold3 (q2q) UEFI image.

Clones the q2q branch of agcarbajo/Mu-Silicium at a pinned commit, builds it, then adds the q2q ACPI tables and the
IPA firmware loader the same way as the image in daily use (tools/q2q_image.py). The result is a boot image ready to
be written to the phone's `boot` partition.

Run it on Linux or inside WSL. The work directory must not contain spaces (EDK2 limitation). Build dependencies: see
Mu-Silicium's `setup_env.sh` (git, clang, lld, llvm, nasm, mono, gcc-aarch64-linux-gnu, uuid-dev, python3-venv) plus
`iasl` (package `acpica-tools`).
"""

import argparse
import hashlib
import os
import shutil
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE / 'tools'))
import q2q_image  # noqa: E402

MU_URL = 'https://github.com/agcarbajo/Mu-Silicium.git'
MU_BRANCH = 'q2q'
MU_COMMIT = '71e5940051b4bbbe3813dfbeb6eeb64606c70489'
# RELEASE only: a DEBUG build does not leave room in FVMAIN (fixed at 0x640 blocks) for the extra tables.
TARGET = 'RELEASE'
ACPI = HERE / 'acpi'
# SSDTs of the daily image, in the order they sit in the AcpiTables FFS.
SSDTS = ['Q2QGPU64', 'Q2QTREE', 'Q2QBTUR', 'Q2QBATD', 'Q2QUSBH', 'Q2QVBUS', 'Q2QCTBB', 'Q2QGLNK', 'Q2QSSDD', 'Q2QPDSR',
         'Q2QMRFS', 'Q2QAMSS', 'Q2QMDSM', 'Q2QMDEP', 'Q2QIPA', 'Q2QPIPA', 'Q2QARPC', 'Q2QSCSN', 'Q2QSEN2', 'Q2QL1W', 'Q2QTZ']
Q2Q_ACPI = Path('Silicium-ACPI/Platforms/Samsung/q2q')
LAHAINA_APIC = Path('Silicium-ACPI/Silicon/Qualcomm/Lahaina/APIC.aml')
# Upstream Lahaina MADT and the q2q variant: the GICv3 MSI frame is reduced to SPI base 0x320 / count 0x40, matching
# both PCIe MSI windows of the device tree.
APIC_UPSTREAM_SHA256 = '55172d6653343ca62d53c05fbe6a66f735f328c3d4a9525557b5dd5f94fe3704'
APIC_Q2Q_SHA256 = '2a62102e26dbb59ace61675554c5b1d2875441084e9896b1e0304847861833b7'
APIC_MSI_SPI_FIELDS = slice(0x2E9, 0x2ED)  # GIC MSI frame: SPI count (u16), SPI base (u16)
IPA_PIL_OUTPUT = 'Build/Q2qIpaPil/RELEASE_CLANGPDB/AARCH64/q2qPkg/Drivers/Q2qIpaPilDxe/Q2qIpaPilDxe/OUTPUT'
LZMA_COMPRESS = 'Mu_Basecore/BaseTools/Bin/Mu-Basetools_extdep/Linux-x86/LzmaCompress'


def run(command, cwd=None, env=None):
    print('+', ' '.join(str(part) for part in command), flush=True)
    subprocess.run([str(part) for part in command], cwd=cwd, env=env, check=True)


def git(workdir, *args, check=True):
    return subprocess.run(['git', '-C', str(workdir), *args], check=check, capture_output=True, text=True)


def prepare_checkout(workdir):
    if not workdir.exists():
        run(['git', 'clone', '--branch', MU_BRANCH, MU_URL, workdir])
    commit = git(workdir, 'rev-parse', MU_COMMIT + '^{commit}', check=False).stdout.strip()
    if not commit or git(workdir, 'rev-parse', 'HEAD').stdout.strip() != commit:
        if git(workdir, 'status', '--porcelain', '--untracked-files=no', '--ignore-submodules=dirty').stdout.strip():
            sys.exit(f'{workdir} has local changes and is not at {MU_COMMIT}; use a clean work directory')
        run(['git', '-C', workdir, 'fetch', 'origin', MU_BRANCH])
        run(['git', '-C', workdir, 'checkout', '--detach', MU_COMMIT])


def python_env(workdir):
    venv = workdir / '.venv'
    if not (venv / 'bin' / 'python').exists():
        run([sys.executable, '-m', 'venv', venv])
        run([venv / 'bin' / 'python', '-m', 'pip', 'install', '-r', workdir / 'pip-requirements.txt'])
    env = dict(os.environ)
    env['PATH'] = f'{venv / "bin"}:{env.get("PATH", "")}'
    env.setdefault('CLANGPDB_AARCH64_PREFIX', 'aarch64-linux-gnu-')
    return venv / 'bin' / 'python', env


def iasl(source, output_dir):
    run(['iasl', '-p', output_dir / source.stem, source], cwd=source.parent)
    return (output_dir / source.stem).with_suffix('.aml')


def install_acpi(workdir):
    """DSDT into the q2q ACPI folder, q2q MADT into the Lahaina folder (both end up in the FD's AcpiTables FFS)."""
    build = workdir / 'Build' / 'q2q-acpi'
    shutil.rmtree(build, ignore_errors=True)
    build.mkdir(parents=True)
    shutil.copy2(iasl(ACPI / 'DSDT.asl', build), workdir / Q2Q_ACPI / 'DSDT.aml')

    apic = workdir / LAHAINA_APIC
    data = bytearray(apic.read_bytes())
    if hashlib.sha256(data).hexdigest() != APIC_Q2Q_SHA256:
        if hashlib.sha256(data).hexdigest() != APIC_UPSTREAM_SHA256:
            sys.exit('Unexpected upstream Lahaina APIC.aml; refusing to patch it')
        data[APIC_MSI_SPI_FIELDS] = bytes.fromhex('40002003')
        data[9] = 0
        data[9] = (-sum(data[:int.from_bytes(data[4:8], 'little')])) & 0xFF
        if hashlib.sha256(data).hexdigest() != APIC_Q2Q_SHA256:
            sys.exit('APIC.aml transformation did not produce the expected q2q table')
        apic.write_bytes(data)
    return [iasl(ACPI / 'ssdt' / f'SSDT-{name}.asl', build).read_bytes() for name in SSDTS]


def build_ipa_pil(workdir, env):
    """Q2qIpaPilDxe from its own DSC (RELEASE, own output directory); needs Conf/ from the main build."""
    clang = Path(os.path.realpath(shutil.which('clang'))).parent
    tools = workdir / 'Mu_Basecore' / 'BaseTools'
    env = dict(env, WORKSPACE=str(workdir), EDK_TOOLS_PATH=str(tools), CONF_PATH=str(workdir / 'Conf'),
               EDK_TOOLS_BIN=str(tools / 'Bin' / 'Mu-Basetools_extdep' / 'Linux-x86'),
               PYTHON_COMMAND=str(workdir / '.venv' / 'bin' / 'python'), CLANG_BIN=f'{clang}/',
               PACKAGES_PATH=':'.join(str(workdir / p) for p in ('', 'Platforms/Samsung', 'Common/Mu', 'Common/Mu_OEM_Sample',
                                                                 'Mu_Basecore', 'Silicon/Qualcomm', 'Silicon/Samsung',
                                                                 'Silicon/Silicium')))
    env['PATH'] = f'{env["EDK_TOOLS_BIN"]}:{tools / "BinWrappers" / "PosixLike"}:{env["PATH"]}'
    run(['build', '-p', 'q2qPkg/Q2qIpaPil.dsc', '-b', 'RELEASE', '-t', 'CLANGPDB', '-a', 'AARCH64'], cwd=workdir, env=env)
    out = workdir / IPA_PIL_OUTPUT
    return (out / 'Q2qIpaPilDxe.efi').read_bytes(), (out / 'Q2qIpaPilDxe.depex').read_bytes()


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--workdir', type=Path, default=Path.home() / 'Mu-Silicium-q2q', help='Mu-Silicium checkout (no spaces)')
    parser.add_argument('--output', type=Path, default=HERE / 'out')
    args = parser.parse_args()

    if sys.version_info < (3, 11):
        sys.exit('Python 3.11 or newer is required (Mu-Silicium uses tomllib)')
    workdir = args.workdir.expanduser().resolve()
    if ' ' in str(workdir):
        sys.exit('The work directory path must not contain spaces (EDK2 limitation)')
    for tool in ('iasl', 'clang'):
        if shutil.which(tool) is None:
            sys.exit(f'{tool} not found')

    prepare_checkout(workdir)
    python, env = python_env(workdir)
    device_build = Path('Platforms/Samsung/q2qPkg/DeviceBuild.py')
    run([python, device_build, '--setup', '-t', TARGET], cwd=workdir, env=env)
    run([python, device_build, '--update', '-t', TARGET], cwd=workdir, env=env)
    ssdts = install_acpi(workdir)
    (workdir / 'Build').mkdir(exist_ok=True)
    run([python, 'build_uefi.py', '-d', 'q2q', '-r', TARGET], cwd=workdir, env=env)
    efi, depex = build_ipa_pil(workdir, env)

    image = q2q_image.compose((workdir / 'Mu-q2q.img').read_bytes(), (workdir / 'BootShim' / 'BootShim.bin').read_bytes(),
                              (workdir / 'Binaries' / 'q2q' / 'RawFiles' / 'uefipil.cfg').read_bytes(), efi, depex, ssdts,
                              workdir / LZMA_COMPRESS)
    args.output.mkdir(parents=True, exist_ok=True)
    plain = args.output / f'q2q-uefi-{TARGET}.img'
    padded = args.output / f'q2q-uefi-{TARGET}-boot-partition.img'
    plain.write_bytes(image)
    padded.write_bytes(image + bytes(q2q_image.BOOT_PARTITION_SIZE - len(image)))
    for path in (plain, padded):
        print(f'{path}  {path.stat().st_size} bytes  sha256 {q2q_image.sha256(path.read_bytes())}')


if __name__ == '__main__':
    main()
