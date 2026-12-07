"""Join a split Qualcomm image (<name>.mdt + <name>.bNN) into one ELF .mbn, as the TrEE loader expects a single file
(2026-12-07, fingerprint path B). Each segment goes to its program-header file offset; nothing else is changed.
usage: q2q_mdt_squash.py <dir>/<name>.mdt <out.mbn>   (local use only: the result is OEM firmware, never publish it)"""
import hashlib
import struct
import sys
from pathlib import Path

mdt, out = Path(sys.argv[1]), Path(sys.argv[2])
head = mdt.read_bytes()
assert head[:4] == b'\x7fELF' and head[4] == 2
phoff = struct.unpack_from('<Q', head, 0x20)[0]
phes, phnum = struct.unpack_from('<HH', head, 0x36)
segs = []
for i in range(phnum):
    ptype, flags, off, va, pa, fsz, msz, al = struct.unpack_from('<IIQQQQQQ', head, phoff + i * phes)
    if fsz:
        segs.append((i, off, fsz))
size = max(off + fsz for _, off, fsz in segs)
img = bytearray(size)
for i, off, fsz in segs:
    part = mdt.with_suffix('.b%02d' % i)
    data = part.read_bytes() if part.exists() else head[off:off + fsz]
    if len(data) < fsz:
        raise SystemExit('segment %d short: %d < %d' % (i, len(data), fsz))
    img[off:off + fsz] = data[:fsz]
img[:len(head)] = head if len(head) <= segs[1][1] else head[:segs[1][1]]
out.parent.mkdir(parents=True, exist_ok=True)
out.write_bytes(img)
print('MBN', out, len(img), hashlib.sha256(img).hexdigest())
