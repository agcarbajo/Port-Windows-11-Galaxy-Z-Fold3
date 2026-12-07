"""Lay out a split Qualcomm TA the way Linux qseecom hands it to TZ (2026-12-07, fingerprint path B): <name>.mdt followed by
<name>.b00 .. .bNN (N = e_phnum - 1) back to back, as __qseecom_get_fw_data does; mdt_len for TZ_OS_APP_START = size of the .mdt
(= b00 + b01). For the patched QcTrEE (scripts/build_q2qtree_mdtlen.py), which computes that mdt_len from the program headers.
usage: q2q_mdt_linux.py <dir>/<name>.mdt <out>   (local use only: the result is OEM firmware, never publish it)"""
import hashlib
import struct
import sys
from pathlib import Path

mdt, out = Path(sys.argv[1]), Path(sys.argv[2])
head = mdt.read_bytes()
assert head[:4] == b'\x7fELF'
if head[4] == 2:
    phoff = struct.unpack_from('<Q', head, 0x20)[0]
    phes, phnum = struct.unpack_from('<HH', head, 0x36)
    fsz = [struct.unpack_from('<Q', head, phoff + i * phes + 0x20)[0] for i in range(phnum)]
else:
    raise SystemExit('ELF64 only (the QcTrEE patch reads 64-bit program headers)')
parts = [head]
for i in range(phnum):
    p = mdt.with_suffix('.b%02d' % i)
    d = p.read_bytes()
    if len(d) != fsz[i]:
        raise SystemExit('%s: %d bytes, program header says %d' % (p.name, len(d), fsz[i]))
    parts.append(d)
if len(head) != fsz[0] + fsz[1]:
    raise SystemExit('.mdt is not b00 + b01 (%d != %d)' % (len(head), fsz[0] + fsz[1]))
img = b''.join(parts)
out.parent.mkdir(parents=True, exist_ok=True)
out.write_bytes(img)
print('LNX', out, len(img), 'mdt_len', len(head), hashlib.sha256(img).hexdigest())
