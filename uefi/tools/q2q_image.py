"""Compose the daily q2q UEFI image from a Mu-Silicium build.

Takes the boot image that `build_uefi.py -d q2q` writes (Android boot header v3, gzip(BootShim + FD) + DTB) and
changes only FVMAIN inside the FD:

1. AcpiTables FFS: the SSDTs are appended in the given order (one RAW section each, before the UI section) and the
   DSDT gets the one-name edit \\_SB.PEP0.STND {"DMPB"} -> {"DMQL"}, so qcpep loads the device list of Q2QL1W
   (\\_SB.PEP0.LQMD). PREL keeps "DMPB". Same length, checksum fixed.
2. uefipil.cfg (FREEFORM 21E9BDD9-...): rewritten in place with the same length: the commented-out NPU blocks are
   dropped, IPA is added to [RETAIL] and an [IPA] section is appended (IPA GSI firmware, PAS 15).
3. Q2qIpaPilDxe: one DRIVER FFS appended after the last file.

Every other FFS file keeps its bytes; files after the AcpiTables FFS move with the 8-byte rule. FVMAIN keeps its size
(the q2q fdf fixes it at 0x640 blocks), is compressed again with EDK2's LzmaCompress and the FD keeps its size.

usage: q2q_image.py <Mu-q2q.img> <BootShim.bin> <uefipil.cfg> <Q2qIpaPilDxe.efi> <Q2qIpaPilDxe.depex>
                    <LzmaCompress> <out.img> --ssdt <aml> [<aml> ...]
"""
import argparse
import gzip
import hashlib
import lzma
import struct
import subprocess
import tempfile
import uuid
import zlib
from pathlib import Path

BOOT_PARTITION_SIZE = 100663296
FD_SIZE = 0x200000
ACPI_GUID = '7e374e25-8e01-4fee-87f2-390c23c606cd'
FV_IMAGE_FFS_GUID = '9e21fd93-9c72-4c15-8c4b-e77f1db2d792'
UEFIPIL_CFG_GUID = '21e9bdd9-6c3f-4f10-84a5-bbec322741f1'
IPA_PIL_GUID = '7c3a9f2e-5b14-4d6a-8e21-3f9b0c6d4a75'
IPA_PIL_UI = 'Q2qIpaPilDxe'
LZMA_GUID = uuid.UUID('EE4E5898-3914-4259-9D6E-DC7BD79403CF').bytes_le
# EFI FFS data alignment exponents (BaseTools GenFvInternalLib.c ReadFfsAlignment)
ALIGNMENT_TABLE = [0, 4, 7, 9, 10, 12, 15, 16]
IPA_SECTION = ('[IPA]\r\nType = elf_split\r\nPartiGuid = "C12A7328 F81F 11D2 BA4B 00A0C93EC93B"\r\n'
               'ImagePath = \\image\\ipa_fws\r\nSubsysID = 15\r\nResvMemoryStart = 0x8B510000\r\nResvMemorySize = 0xA000\r\n'
               'ImageLoadInfo = No\r\nOverrideElfAddr = Yes\r\n')


def sha256(data):
    return hashlib.sha256(data).hexdigest()


# Android boot image (header v3, page size 4096)

def split_boot(raw):
    if raw[:8] != b'ANDROID!' or struct.unpack_from('<I', raw, 40)[0] != 3:
        raise ValueError('not an Android boot image with header v3')
    kernel_size, ramdisk_size = struct.unpack_from('<II', raw, 8)
    ramdisk_offset = 4096 + (kernel_size + 4095) // 4096 * 4096
    decoder = zlib.decompressobj(16 + zlib.MAX_WBITS)
    payload = decoder.decompress(raw[4096:4096 + kernel_size]) + decoder.flush()
    if not decoder.eof:
        raise ValueError('kernel is not one gzip stream')
    return raw[:4096], payload, decoder.unused_data, raw[ramdisk_offset:ramdisk_offset + ramdisk_size]


def join_boot(header, payload, dtb, ramdisk):
    kernel = gzip.compress(payload, compresslevel=9, mtime=0) + dtb
    header = bytearray(header)
    struct.pack_into('<II', header, 8, len(kernel), len(ramdisk))
    image = bytes(header) + kernel + bytes(-len(kernel) % 4096) + ramdisk + bytes(-len(ramdisk) % 4096)
    if len(image) > BOOT_PARTITION_SIZE:
        raise ValueError('boot image larger than the boot partition')
    return image


# Firmware volume and FFS files

def checksum_header(header):
    # PI spec: the header sums to zero with State (23) and File checksum (17) taken as zero.
    header = bytearray(header)
    header[16] = 0
    header[16] = -(sum(header) - header[17] - header[23]) & 0xFF
    return bytes(header)


def ffs_check(record):
    header = record[:24]
    if len(record) < 24 or header[16] != -(sum(header) - header[16] - header[17] - header[23]) & 0xFF:
        raise ValueError('bad FFS header checksum')
    if int.from_bytes(header[20:23], 'little') != len(record):
        raise ValueError('FFS size field mismatch')
    if header[19] & 0x40:
        if header[17] != -sum(record[24:]) & 0xFF:
            raise ValueError('bad FFS data checksum')
    elif header[17] != 0xAA:
        raise ValueError('FFS checksum byte must be 0xAA without FFS_ATTRIB_CHECKSUM')


def ffs_alignment_ok(offset, record):
    attributes = record[19]
    index = (attributes >> 3) & 7
    exponent = index + 17 if attributes & 2 else ALIGNMENT_TABLE[index]
    return exponent == 0 or (offset + 24) % (1 << exponent) == 0


def ffs_list(fv):
    """[(offset, type, guid, record)], end of the last file."""
    if fv[40:44] != b'_FVH' or struct.unpack_from('<Q', fv, 32)[0] != len(fv):
        raise ValueError('bad firmware volume header')
    offset = (struct.unpack_from('<H', fv, 48)[0] + 7) & ~7
    files = []
    while offset + 24 <= len(fv):
        header = fv[offset:offset + 24]
        if header == b'\xff' * 24:
            return files, offset
        size = int.from_bytes(header[20:23], 'little')
        if size == 0xFFFFFF or size < 24 or offset + size > len(fv):
            raise ValueError('unsupported or bad FFS file at %#x' % offset)
        files.append((offset, header[18], str(uuid.UUID(bytes_le=header[:16])), fv[offset:offset + size]))
        offset = (offset + size + 7) & ~7
    raise ValueError('unterminated FFS file list')


def sections(record):
    """[(start, end, type, data)] of an FFS file."""
    offset, result = 24, []
    while offset < len(record):
        size = int.from_bytes(record[offset:offset + 3], 'little')
        header = 4
        if size == 0xFFFFFF:
            size, header = struct.unpack_from('<I', record, offset + 4)[0], 8
        if size < header or offset + size > len(record):
            raise ValueError('bad FFS section')
        result.append((offset, offset + size, record[offset + 3], record[offset + header:offset + size]))
        offset += (size + 3) & ~3
    return result


def section(kind, payload):
    if 4 + len(payload) >= 0xFFFFFF:
        raise ValueError('oversized section')
    return (4 + len(payload)).to_bytes(3, 'little') + bytes([kind]) + payload


def with_body(record, body):
    header = bytearray(record[:24])
    header[20:23] = (24 + len(body)).to_bytes(3, 'little')
    if header[19] & 0x40:
        header[17] = -sum(body) & 0xFF
    new = checksum_header(header) + body
    ffs_check(new)
    return new


def lzma_sections(blob):
    """Guided LZMA sections in blob: [(start, size, data offset)]."""
    found, position = [], 0
    while (position := blob.find(LZMA_GUID, position)) >= 0:
        start = position - 4
        if start >= 0 and blob[start + 3] == 2:
            size = int.from_bytes(blob[start:start + 3], 'little')
            data_offset = struct.unpack_from('<H', blob, position + 16)[0]
            if 24 <= data_offset < size and start + size <= len(blob):
                found.append((start, size, data_offset))
        position += len(LZMA_GUID)
    return found


def fv_image_file(fd):
    """Offset and size of the FV image file that carries FVMAIN (the last file of the outer FD volume)."""
    if len(fd) != FD_SIZE or fd[40:44] != b'_FVH' or struct.unpack_from('<Q', fd, 32)[0] != len(fd):
        raise ValueError('unexpected FD')
    offset = (struct.unpack_from('<H', fd, 48)[0] + 7) & ~7
    last = None
    while offset + 24 <= len(fd) and fd[offset:offset + 24] != b'\xff' * 24:
        size = int.from_bytes(fd[offset + 20:offset + 23], 'little')
        last = (offset, size, str(uuid.UUID(bytes_le=fd[offset:offset + 16])))
        offset = (offset + size + 7) & ~7
    if last is None or last[2] != FV_IMAGE_FFS_GUID or fd[offset:] != b'\xff' * (len(fd) - offset):
        raise ValueError('FV image file is not the last outer file before erased space')
    return last[0], last[1]


def fd_stream(fd):
    offset, size = fv_image_file(fd)
    guided = lzma_sections(fd[offset:offset + size])
    if len(guided) != 1 or guided[0][0] != 24 or guided[0][1] + 24 != size:
        raise ValueError('FV image file must hold exactly one LZMA section')
    start, sec_size, data_offset = guided[0]
    decoder = lzma.LZMADecompressor(format=lzma.FORMAT_ALONE)
    stream = decoder.decompress(fd[offset + start + data_offset:offset + start + sec_size])
    if not decoder.eof or decoder.unused_data:
        raise ValueError('bad LZMA stream')
    return stream


def stream_parts(stream):
    parts, offset = [], 0
    while offset < len(stream):
        size = int.from_bytes(stream[offset:offset + 3], 'little')
        header = 4
        if size == 0xFFFFFF:
            size, header = struct.unpack_from('<I', stream, offset + 4)[0], 8
        if size < header or offset + size > len(stream):
            raise ValueError('bad encapsulation section')
        parts.append((offset, stream[offset + 3], stream[offset + header:offset + size]))
        offset += (size + 3) & ~3
    return parts


def extract_fvmain(fd):
    fvs = [data for _, kind, data in stream_parts(fd_stream(fd)) if kind == 0x17]
    if len(fvs) != 1:
        raise ValueError('expected one FVMAIN')
    return fvs[0]


def repack_fd(fd, new_fv, lzma_compress):
    """FD with FVMAIN replaced by new_fv (same size), compressed with EDK2's LzmaCompress."""
    stream = fd_stream(fd)
    parts = [p for p in stream_parts(stream) if p[1] == 0x17]
    if len(parts) != 1 or len(parts[0][2]) != len(new_fv) or len(new_fv) + 4 >= 0xFFFFFF:
        raise ValueError('FVMAIN size must not change')
    start = parts[0][0]
    end = (start + 4 + len(new_fv) + 3) & ~3
    new_part = section(0x17, new_fv)
    new_stream = stream[:start] + new_part + bytes(-len(new_part) % 4) + stream[end:]
    with tempfile.TemporaryDirectory() as tmp:
        source, target = Path(tmp) / 'fv.bin', Path(tmp) / 'fv.lzma'
        source.write_bytes(new_stream)
        subprocess.run([str(lzma_compress), '-e', '-o', str(target), str(source)], check=True, capture_output=True)
        compressed = target.read_bytes()
    decoder = lzma.LZMADecompressor(format=lzma.FORMAT_ALONE)
    if decoder.decompress(compressed) != new_stream or not decoder.eof:
        raise ValueError('LzmaCompress output does not round-trip')
    guided = (24 + len(compressed)).to_bytes(3, 'little') + b'\x02' + LZMA_GUID + struct.pack('<HH', 24, 1) + compressed
    offset, _ = fv_image_file(fd)
    header = bytearray(fd[offset:offset + 24])
    header[20:23] = (24 + len(guided)).to_bytes(3, 'little')
    record = checksum_header(header) + guided
    ffs_check(record)
    new_fd = fd[:offset] + record + b'\xff' * (len(fd) - offset - len(record))
    if len(new_fd) != len(fd) or extract_fvmain(new_fd) != new_fv:
        raise ValueError('FD round trip failed')
    return new_fd


def relay(fv, replace, append=None):
    """FVMAIN with the files in `replace` (guid -> record) swapped in and `append` added after the last file."""
    files, _ = ffs_list(fv)
    out = bytearray(fv[:files[0][0]])
    for _, _, guid, record in files:
        out += b'\xff' * (-len(out) % 8)
        record = replace.get(guid, record)
        if not ffs_alignment_ok(len(out), record):
            raise ValueError('FFS alignment broken for ' + guid)
        out += record
    if append:
        out += b'\xff' * (-len(out) % 8)
        out += append
    if len(out) + 24 > len(fv):
        raise ValueError('FVMAIN is full')
    return bytes(out) + b'\xff' * (len(fv) - len(out))


# The three changes

def check_table(aml, signature):
    if aml[:4] != signature or struct.unpack_from('<I', aml, 4)[0] != len(aml) or sum(aml) & 0xFF:
        raise ValueError('not a valid %s table' % signature.decode())


def patch_dsdt(dsdt):
    """\\_SB.PEP0.STND {"DMPB"} -> {"DMQL"}; PREL keeps "DMPB"."""
    check_table(dsdt, b'DSDT')
    stnd = b'\x14\x10STND\x08\xa4\x12\x08\x01\x0dDMPB\x00'
    prel = b'\x14\x10PREL\x08\xa4\x12\x08\x01\x0dDMPB\x00'
    if dsdt.count(stnd) != 1 or dsdt.count(prel) != 1 or b'DMQL' in dsdt or b'LQMD' in dsdt:
        raise ValueError('STND/PREL layout of the DSDT is not the expected one')
    at = dsdt.index(stnd) + len(stnd) - 3
    new = bytearray(dsdt)
    new[at:at + 2] = b'QL'
    new[9] = 0
    new[9] = -sum(new) & 0xFF
    return bytes(new)


def patch_acpi(record, ssdts):
    ffs_check(record)
    secs = sections(record)
    if secs[-1][2] != 0x15 or any(s[2] != 0x19 for s in secs[:-1]):
        raise ValueError('AcpiTables FFS must hold RAW tables and its UI name')
    dsdts = [s for s in secs if s[3][:4] == b'DSDT']
    if len(dsdts) != 1 or int.from_bytes(record[dsdts[0][0]:dsdts[0][0] + 3], 'little') == 0xFFFFFF:
        raise ValueError('expected one DSDT')
    start, end, _, old = dsdts[0]
    body = bytearray(record[24:secs[-1][0]])
    body[start + 4 - 24:end - 24] = patch_dsdt(old)
    tables = [s[3] for s in secs[:-1]]
    for aml in ssdts:
        check_table(aml, b'SSDT')
        if any(t[16:24] == aml[16:24] for t in tables):
            raise ValueError('table %s already present' % aml[16:24].decode())
        body += section(0x19, aml) + bytes(-(4 + len(aml)) % 4)
        tables.append(aml)
    body += record[secs[-1][0]:]
    return with_body(record, bytes(body))


def patch_uefipil_cfg(record, old):
    """uefipil.cfg RAW section rewritten in place, same length."""
    ffs_check(record)
    at = record.find(old)
    if at < 28 or record.find(old, at + 1) != -1 or record[at - 1] != 0x19 \
            or int.from_bytes(record[at - 4:at - 1], 'little') != len(old) + 4:
        raise ValueError('uefipil.cfg RAW section not found')
    text = old.decode('ascii')
    nl = '\r\n' if '\r\n' in text else '\n'
    lines, skip = [], False
    for line in text.split(nl):
        if line.startswith('#[FULL_NPU]') or line.startswith('#[CORE_NPU]'):
            skip = True
            continue
        if skip and line.startswith('#'):
            continue
        skip = False
        lines.append(line)
    text = nl.join(lines)
    if '[RETAIL]' not in text or 'CORE_MODEM' + nl + nl not in text or '[IPA]' in text:
        raise ValueError('unexpected uefipil.cfg layout')
    text = text.replace('CORE_MODEM' + nl + nl, 'CORE_MODEM' + nl + 'IPA' + nl + nl, 1)
    body = text.rstrip(nl + ' ') + nl + nl + IPA_SECTION.replace('\r\n', nl) + nl
    pad = len(old) - len(body)
    if pad < 4:
        raise ValueError('no room for the IPA section')
    while pad > 72 + len(nl):                  # padding as short comment lines
        body += '#' * 72 + nl
        pad -= 72 + len(nl)
    body += '#' * (pad - len(nl)) + nl
    new = body.encode('ascii')
    if len(new) != len(old):
        raise ValueError('uefipil.cfg length changed')
    record = bytearray(record)
    record[at:at + len(old)] = new
    if record[19] & 0x40:
        record[17] = -sum(record[24:]) & 0xFF
    ffs_check(bytes(record))
    return bytes(record)


def driver_ffs(efi, depex, guid, ui_name, state):
    if efi[:2] != b'MZ':
        raise ValueError('not a PE image')
    pe = struct.unpack_from('<I', efi, 0x3C)[0]
    if efi[pe:pe + 4] != b'PE\0\0' or struct.unpack_from('<H', efi, pe + 4)[0] != 0xAA64 \
            or struct.unpack_from('<H', efi, pe + 24 + 68)[0] != 11:
        raise ValueError('not an ARM64 EFI boot service driver')
    body = b''
    for kind, payload in ((0x13, depex), (0x10, efi), (0x15, (ui_name + '\0').encode('utf-16le'))):
        body += bytes(-len(body) % 4) + section(kind, payload)
    header = uuid.UUID(guid).bytes_le + b'\0\xaa' + bytes([0x07, 0x00]) + (24 + len(body)).to_bytes(3, 'little') + bytes([state])
    record = checksum_header(header) + body
    ffs_check(record)
    return record


def compose(image, shim, cfg, efi, depex, ssdts, lzma_compress):
    header, payload, dtb, ramdisk = split_boot(image)
    if not payload.startswith(shim):
        raise ValueError('kernel does not start with BootShim')
    fd = payload[len(shim):]
    fv = extract_fvmain(fd)
    files, _ = ffs_list(fv)
    by_guid = {guid: record for _, _, guid, record in files}
    if len(by_guid) != len(files) or ACPI_GUID not in by_guid or UEFIPIL_CFG_GUID not in by_guid or IPA_PIL_GUID in by_guid:
        raise ValueError('unexpected FVMAIN file set')
    states = {record[23] for _, kind, _, record in files if kind == 0x07}
    if len(states) != 1:
        raise ValueError('driver FFS states differ')
    replace = {ACPI_GUID: patch_acpi(by_guid[ACPI_GUID], ssdts),
               UEFIPIL_CFG_GUID: patch_uefipil_cfg(by_guid[UEFIPIL_CFG_GUID], cfg)}
    driver = driver_ffs(efi, depex, IPA_PIL_GUID, IPA_PIL_UI, states.pop())
    new_fv = relay(fv, replace, driver)
    new_files, _ = ffs_list(new_fv)
    if [g for _, _, g, _ in new_files] != [g for _, _, g, _ in files] + [IPA_PIL_GUID] or \
            any(r != replace.get(g, by_guid.get(g, driver)) for _, _, g, r in new_files):
        raise ValueError('FVMAIN delta is not the expected one')
    new_fd = repack_fd(fd, new_fv, lzma_compress)
    new_image = join_boot(header, shim + new_fd, dtb, ramdisk)
    check = split_boot(new_image)
    if check[1] != shim + new_fd or check[2] != dtb or check[3] != ramdisk or check[0][12:] != header[12:]:
        raise ValueError('boot image round trip failed')
    return new_image


def acpi_tables(image, shim):
    """(signature, OEM table id, sha256) of every table in the AcpiTables FFS of a boot image or FD."""
    if image[:8] == b'ANDROID!':
        image = split_boot(image)[1][len(shim):]
    files, _ = ffs_list(extract_fvmain(image))
    record = [r for _, _, g, r in files if g == ACPI_GUID][0]
    return [(d[:4].decode(), d[16:24].decode('latin1').rstrip('\0 '), sha256(d)) for _, _, k, d in sections(record) if k == 0x19]


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    for name in ('image', 'bootshim', 'uefipil_cfg', 'efi', 'depex', 'lzma_compress', 'output'):
        parser.add_argument(name, type=Path)
    parser.add_argument('--ssdt', type=Path, nargs='+', required=True)
    args = parser.parse_args()
    shim = args.bootshim.read_bytes()
    image = compose(args.image.read_bytes(), shim, args.uefipil_cfg.read_bytes(), args.efi.read_bytes(),
                    args.depex.read_bytes(), [p.read_bytes() for p in args.ssdt], args.lzma_compress)
    args.output.write_bytes(image)
    print(args.output, len(image), 'bytes  sha256', sha256(image))


if __name__ == '__main__':
    main()
