"""Build the L1 rail vote candidate (2026-11-23, USB-C video), host only, NOT flashed: EU3e + one same-length DSDT edit + the SSDT Q2QL1V.

qcpep loads its device tables from the names returned by \\_SB.PEP0.STND, byte-reversed ("DMPB" = BPMD), and an SSDT cannot change that method. The edit is STND "DMPB" ->
"DMQL" (= LQMD, defined in Q2QL1V); PREL keeps "DMPB". DSDT size unchanged. Uses the audited pieces of q2q_release_uefi.py (swap_acpi, base_image, repack_image).
usage: q2q_uefi_l1_candidate.py <E1 RELEASE FD> <EU3e boot image> <base DSDT .aml> <Q2QL1V.aml>
"""
from datetime import datetime, timezone
import hashlib
import json
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'scripts'))
TOOL = ROOT / 'scripts' / 'q2q_release_uefi.py'
STND_OFFSET = 0xd60    # 'STND' in the 10751-byte DSDT
NAME_OFFSET = 0xd6a    # its only package element, "DMPB"
PREL_NAME_OFFSET = 0xd7b


def sha(b):
    return hashlib.sha256(b).hexdigest()


def load_release_tool():
    """q2q_release_uefi.py calls main() at import; its text is not modified on disk."""
    text = TOOL.read_text(encoding='utf-8').replace('\r\n', '\n')
    if not text.endswith('\n\nmain()\n'):
        raise SystemExit('unexpected end of q2q_release_uefi.py')
    ns = {'__file__': str(TOOL), '__name__': 'q2q_release_uefi_lib'}
    exec(compile(text[:-len('main()\n')], str(TOOL), 'exec'), ns)
    return ns


def patch_dsdt(old):
    d = bytearray(old)
    if len(d) != 10751 or d[:4] != b'DSDT' or sum(d) & 255:
        raise SystemExit('unexpected DSDT')
    # Method (STND) { Return (Package (1) { "DMPB" }) } = 'STND' 08 A4 12 08 01 0D "DMPB" 00; PREL has the same body
    if bytes(d[STND_OFFSET:NAME_OFFSET + 5]) != b'STND\x08\xa4\x12\x08\x01\x0dDMPB\x00'[:15]:
        raise SystemExit('STND not where expected')
    if bytes(d[PREL_NAME_OFFSET - 10:PREL_NAME_OFFSET + 5]) != b'PREL\x08\xa4\x12\x08\x01\x0dDMPB\x00'[:15]:
        raise SystemExit('PREL not where expected')
    if b'LQMD' in d:
        raise SystemExit('LQMD already in the DSDT')
    d[NAME_OFFSET + 2:NAME_OFFSET + 4] = b'QL'
    d[9] = 0
    d[9] = (-sum(d)) & 255
    if sum(d) & 255 or len(d) != len(old):
        raise SystemExit('checksum')
    return bytes(d)


def main():
    fd_path, eu3e_path, dsdt_path, aml_path = sys.argv[1:5]
    ns = load_release_tool()
    p = ns['p']
    fd = Path(fd_path).read_bytes()
    eu3e = Path(eu3e_path).read_bytes()
    old = Path(dsdt_path).read_bytes()
    aml = Path(aml_path).read_bytes()
    if aml[:4] != b'SSDT' or sum(aml) & 255 or int.from_bytes(aml[4:8], 'little') != len(aml):
        raise SystemExit('not a valid SSDT')
    record = ns['acpi_record'](eu3e)
    if record.count(old) != 1:
        raise SystemExit('base DSDT not found exactly once in the EU3e AcpiTables FFS')
    new = patch_dsdt(old)
    rec = bytearray(record.replace(old, new))
    if rec[19] & 0x40:
        rec[17] = (-sum(rec[24:])) & 0xff
    rec = bytes(rec)
    p.ffs_integrity(rec)
    stamp = datetime.now(timezone.utc).strftime('%Y%m%dT%H%M%SZ')
    work = ROOT / 'build' / ('q2q-release-acpiswap-' + stamp)
    work.mkdir()
    swapped = ns['swap_acpi'](fd, rec, work)
    raw, tree_sha = ns['base_image'](swapped)
    out = ROOT / 'build' / ('q2q-release-uefi-' + stamp)
    out.mkdir()
    (out / 'base-release.img').write_bytes(raw)
    step = out / 'step0'
    step.mkdir()
    validator = lambda t: {'size': len(t), 'sha256': sha(t)}  # noqa: E731
    image, changes, log = p.repack_image(raw, aml, step, validator=validator)
    (step / 'lzma.log').write_bytes(log)
    p.verify_repack(raw, image, aml, validator=validator)
    ns['validate_padded_image'](image)
    target = out / (out.name + '-boot-partition.img')
    target.write_bytes(image)
    record_json = dict(kind='q2q-default-uefi-v1', base='RELEASE FD ' + str(Path(fd_path).resolve()), base_fd_sha256=sha(swapped), header_bootshim_dtb_from=tree_sha,
                       acpi_ffs_from=dict(image=str(Path(eu3e_path).resolve()), image_sha256=sha(eu3e)),
                       dsdt_edit=dict(offset=hex(NAME_OFFSET), old='DMPB', new='DMQL', before=sha(old), after=sha(new)),
                       steps=[dict(ssdt=str(aml_path), ssdt_sha256=sha(aml), oem_table=aml[16:24].decode(), before=sha(raw), after=sha(image))],
                       image=str(target), image_sha256=sha(image), state='built-not-flashed',
                       note='L1 vote candidate = EU3e + STND DMPB->DMQL + Q2QL1V. Not run: waits for the user and the USB test.', tool_sha256=sha(Path(__file__).read_bytes()))
    (out / 'manifest.json').write_text(json.dumps(record_json, indent=2))
    print('BUILT', out, record_json['image_sha256'])


if __name__ == '__main__':
    main()
