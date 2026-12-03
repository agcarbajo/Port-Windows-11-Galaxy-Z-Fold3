"""RELEASE-build UEFI image for q2q (2026-11-17): same Mu-Silicium tree as the DEBUG FD inside fc8a35e9 (build/mu, every
open-source module of fc8a35e9 is byte-identical to build/mu DEBUG output, see q2q_uefi_module_match.py), built with
`build_uefi.py -d q2q -r RELEASE` -> SerialPortLib/DebugLib Null: no framebuffer debug text (and no per-line delay), and
the DXE modules shrink, which frees FVMAIN space for all the extra SSDTs.

The Android boot header (v3), BootShim and DTB are taken from fc8a35e9 exactly; only the FD differs, then each SSDT is
appended to the AcpiTables FFS with the existing audited repack (repack_image + verify_repack, one step per table).
The manifest uses kind q2q-default-uefi-v1, so `q2q_default_uefi.py apply|revert --build <dir>` flashes it like any
default build (exact predecessor, tmpfs staging, ONE readback).
usage: q2q_release_uefi.py <RELEASE SILICIUM_UEFI.fd> --ssdt <aml> [...] --note "..."
"""
import argparse
import gzip
import hashlib
import json
import struct
import sys
from datetime import datetime, timezone
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'scripts'))
import prepare_q2q_bluetooth_trial as p  # noqa: E402
from prepare_boot_trial import validate_image  # noqa: E402
from flash_q2q_bluetooth_trial import validate_padded_image  # noqa: E402
import q2q_default_uefi as d  # noqa: E402

sha = lambda b: hashlib.sha256(b).hexdigest()  # noqa: E731


def base_image(fd):
    tree, tree_sha = d.tree()
    raw = tree.read_bytes()
    header, ks, ramdisk, payload, dtb = p.split_image(raw)
    shim = (ROOT / 'build/mu/BootShim/BootShim.bin').read_bytes()
    if not payload.startswith(shim) or len(payload) - len(shim) != len(fd) or fd[40:44] != b'_FVH':
        raise ValueError('FD geometry differs from fc8a35e9')
    kernel = gzip.compress(shim + fd, compresslevel=9, mtime=0) + dtb
    new_header = bytearray(header)
    struct.pack_into('<I', new_header, 8, len(kernel))
    image = bytes(new_header) + kernel + bytes((-len(kernel)) % 4096) + ramdisk + bytes((-len(ramdisk)) % 4096)
    validate_image(image, p.SIZE)
    image += bytes(p.SIZE - len(image))
    h2, ks2, rd2, payload2, dtb2 = p.split_image(image)
    if payload2 != shim + fd or dtb2 != dtb or rd2 != ramdisk or h2[12:] != header[12:]:
        raise ValueError('base image round trip failed')
    return image, tree_sha


def acpi_record(image_raw):
    from package_gpio_trial import extract_fvmain
    _, _, _, payload, _ = p.split_image(image_raw)
    shim = (ROOT / 'build/mu/BootShim/BootShim.bin').read_bytes()
    files, _ = p.ffs_list(extract_fvmain(payload[len(shim):]))
    recs = [r for _, _, g, r in files if g == p.ACPI_GUID]
    if len(recs) != 1:
        raise ValueError('AcpiTables FFS not found once')
    p.ffs_integrity(recs[0])
    return recs[0]


def swap_acpi(fd, record, workdir):
    """FVMAIN of the RELEASE FD with its AcpiTables FFS replaced by `record` (exact bytes of another image's FFS, e.g.
    the verified default): files before it identical, files after it re-laid with the same 8-byte rule, every other
    file byte-identical, FV length unchanged (fixed 0x640 blocks, slack absorbs the size change)."""
    from package_gpio_trial import extract_fvmain
    fv = extract_fvmain(fd)
    files, end = p.ffs_list(fv)
    rebuilt = bytearray(fv[:files[0][0]])
    for offset, ftype, guid, rec in files:
        rebuilt += b'\xff' * ((-len(rebuilt)) & 7)
        new = record if guid == p.ACPI_GUID else rec
        if not p.ffs_alignment_ok(len(rebuilt), new):
            raise ValueError('alignment broken for ' + guid)
        rebuilt += new
    if len(rebuilt) > len(fv):
        raise ValueError('FVMAIN overflow')
    rebuilt += b'\xff' * (len(fv) - len(rebuilt))
    new_files, _ = p.ffs_list(bytes(rebuilt))
    old = {g: r for _, _, g, r in files}
    if [g for _, _, g, _ in new_files] != [g for _, _, g, _ in files] or \
            any(r != (record if g == p.ACPI_GUID else old[g]) for _, _, g, r in new_files):
        raise ValueError('FFS swap verification failed')
    new_fd, log = p.repack_fd(fd, bytes(rebuilt), workdir)
    if extract_fvmain(new_fd) != bytes(rebuilt):
        raise ValueError('FD round trip failed')
    return new_fd


def main():
    a = argparse.ArgumentParser()
    a.add_argument('fd')
    a.add_argument('--acpi-from', help='boot image whose AcpiTables FFS is used verbatim (e.g. the verified default)')
    a.add_argument('--ssdt', nargs='*', default=[])
    a.add_argument('--note', default='')
    args = a.parse_args()
    fd = Path(args.fd).read_bytes()
    acpi_src = None
    if args.acpi_from:
        work = ROOT / 'build' / ('q2q-release-acpiswap-' + datetime.now(timezone.utc).strftime('%Y%m%dT%H%M%SZ'))
        work.mkdir()
        src = Path(args.acpi_from).read_bytes()
        fd = swap_acpi(fd, acpi_record(src), work)
        acpi_src = dict(image=str(Path(args.acpi_from).resolve()), image_sha256=sha(src))
    raw, tree_sha = base_image(fd)
    out = ROOT / 'build' / ('q2q-release-uefi-' + datetime.now(timezone.utc).strftime('%Y%m%dT%H%M%SZ'))
    out.mkdir()
    (out / 'base-release.img').write_bytes(raw)
    steps = []
    for i, path in enumerate(args.ssdt):
        aml = Path(path).read_bytes()
        if aml[:4] != b'SSDT' or sum(aml) & 255 or struct.unpack_from('<I', aml, 4)[0] != len(aml):
            raise ValueError('not a valid SSDT: ' + str(path))
        work = out / ('step%d' % i)
        work.mkdir()
        validator = lambda t: {'size': len(t), 'sha256': sha(t)}  # noqa: E731
        new, changes, log = p.repack_image(raw, aml, work, validator=validator)
        (work / 'lzma.log').write_bytes(log)
        p.verify_repack(raw, new, aml, validator=validator)
        steps.append(dict(ssdt=str(path), ssdt_sha256=sha(aml), oem_table=aml[16:24].decode(), before=sha(raw), after=sha(new)))
        raw = new
    validate_padded_image(raw)
    image = out / (out.name + '-boot-partition.img')
    image.write_bytes(raw)
    record = dict(kind='q2q-default-uefi-v1', base='RELEASE FD ' + str(Path(args.fd).resolve()), base_fd_sha256=sha(fd),
                  header_bootshim_dtb_from=tree_sha, acpi_ffs_from=acpi_src, steps=steps, image=str(image), image_sha256=sha(raw), note=args.note,
                  tool_sha256=sha(Path(__file__).read_bytes()))
    (out / 'manifest.json').write_text(json.dumps(record, indent=2))
    print('BUILT', out, record['image_sha256'])


main()
