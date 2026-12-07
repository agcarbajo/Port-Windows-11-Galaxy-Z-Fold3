"""Fingerprint front (2026-12-07, path B): build QcTrEE_mdtlen.sys = the BSP QcTrEE.sys (1.0.3510.0700, sha256 b7375df9...) with
the QSEE APP_START metadata length filled in, re-signed with your own test certificate (Q2Q_SIGN_THUMBPRINT) and the PE CheckSum fixed.

Why (fpa2/fpa3, QcTrEE WPP read raw): TzOsAppLoad (RVA 0x21628) issues SMC 0x32000101 (TZ_OS_APP_START) with the three
arguments {mdt_len = 0, img_len = file size, pa}; Samsung's TZ answers -2 (EINVAL_ARG) both for the fingerprint TA securefp and
for the phone's own small hdcpsrm, i.e. this TZ refuses the 'whole .mbn, mdt_len 0' form. Linux (qseecom, the path that works
on Android) loads <app>.mdt followed by <app>.b00 .. .bNN back to back and passes mdt_len = size of the .mdt (= b00 + b01, ELF
header + program headers + hash segment). With this patch QcTrEE passes mdt_len = phdr[0].p_filesz + phdr[1].p_filesz of the
image it read, so a file laid out the Linux way (mdt ++ b00 ++ .. ++ bNN, scripts/q2q_mdt_linux.py) is handed to TZ exactly as
qseecom does.

Patch (two places, everything else byte-identical):
  0x21668  mov x20, x2         -> str x2, [sp, #0x18]   keep the image VA in the (already zeroed) args[0] slot
  0x2175c..0x21798 (the three name checks that refuse 'qcom.tz.winsecapp/tpm/uefisecapp' from a file: not used by our
           services) -> args[0] = phdr0.p_filesz + phdr1.p_filesz computed from that VA, then NOPs.
The 'cbz x20' null check at 0x216b8 then sees the caller's (non-zero) x20; the caller already rejected a null buffer.
Output: build/q2q-tree-mdtlen-<stamp>/QcTrEE.sys + manifest.json. Host only; nothing installed.
"""
from datetime import datetime, timezone
import hashlib
import json
import os
from pathlib import Path
import struct
import subprocess
import sys

import capstone

ROOT = Path.cwd()   # output goes to ./build
SRC = Path(os.environ.get('Q2Q_QCTREE', 'QcTrEE.sys'))   # the BSP QcTrEE.sys 1.0.3510.0700 from your driver package
SRC_SHA = 'b7375df9f6a42b66'
SIGNTOOL = os.environ.get('Q2Q_SIGNTOOL', 'signtool.exe')   # Windows SDK signtool
THUMBPRINT = os.environ.get('Q2Q_SIGN_THUMBPRINT', '')   # SHA1 thumbprint of your own test-signing certificate
EXPECT = {0x21668: 0xAA0203F4,   # mov x20, x2
          0x2175c: 0xF94006B4,   # ldr x20, [x21, #8]
          0x2179c: 0xA9024FF8}   # stp x24, x19, [sp, #0x20]
NOP = 0xD503201F
CODE = [0xF9400FE9,   # ldr  x9,  [sp, #0x18]   image VA
        0xF940112A,   # ldr  x10, [x9, #0x20]   e_phoff
        0x8B0A012A,   # add  x10, x9, x10       &phdr[0]
        0x79406D2B,   # ldrh w11, [x9, #0x36]   e_phentsize
        0xF940114C,   # ldr  x12, [x10, #0x20]  phdr[0].p_filesz
        0x8B0B014A,   # add  x10, x10, x11      &phdr[1]
        0xF940114D,   # ldr  x13, [x10, #0x20]  phdr[1].p_filesz
        0x8B0D018C,   # add  x12, x12, x13      mdt_len
        0xF9000FEC]   # str  x12, [sp, #0x18]   args[0]
PATCHES = {0x21668: [0xF9000FE2]}   # str x2, [sp, #0x18]
PATCHES[0x2175c] = CODE + [NOP] * (16 - len(CODE))


def sha(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def rva_to_off(raw, rva):
    pe = struct.unpack_from('<I', raw, 0x3c)[0]
    count = struct.unpack_from('<H', raw, pe + 6)[0]
    table = pe + 24 + struct.unpack_from('<H', raw, pe + 20)[0]
    for i in range(count):
        e = table + 40 * i
        vsize, va, rsize, rptr = struct.unpack_from('<IIII', raw, e + 8)
        if va <= rva < va + max(vsize, rsize):
            return rva - va + rptr
    raise ValueError('RVA outside sections')


def fix_checksum(path):
    import pefile
    pe = pefile.PE(str(path))
    pe.OPTIONAL_HEADER.CheckSum = pe.generate_checksum()
    data = pe.write()
    pe.close()
    Path(path).write_bytes(data)


def run(cmd, log):
    r = subprocess.run([str(c) for c in cmd], capture_output=True, text=True)
    log.append(' '.join(map(str, cmd)) + '\n' + r.stdout + r.stderr)
    if r.returncode:
        raise SystemExit('failed: ' + ' '.join(map(str, cmd)) + '\n' + r.stdout + r.stderr)


def main():
    if not sha(SRC).startswith(SRC_SHA):
        raise SystemExit('unchanged BSP QcTrEE.sys required')
    raw = bytearray(SRC.read_bytes())
    for rva, want in EXPECT.items():
        got = struct.unpack_from('<I', raw, rva_to_off(raw, rva))[0]
        if got != want:
            raise SystemExit('unexpected instruction at 0x%x: 0x%08x (want 0x%08x)' % (rva, got, want))
    for rva, words in PATCHES.items():
        for i, w in enumerate(words):
            struct.pack_into('<I', raw, rva_to_off(raw, rva + 4 * i), w)
    md = capstone.Cs(capstone.CS_ARCH_ARM64, capstone.CS_MODE_ARM)
    listing = []
    for rva, words in PATCHES.items():
        blob = bytes(raw[rva_to_off(raw, rva):rva_to_off(raw, rva) + 4 * len(words)])
        listing += ['%x: %s %s' % (i.address, i.mnemonic, i.op_str) for i in md.disasm(blob, rva)]
    print('\n'.join(listing))
    out = ROOT / 'build' / ('q2q-tree-mdtlen-' + datetime.now(timezone.utc).strftime('%Y%m%dT%H%M%SZ'))
    out.mkdir()
    sysf = out / 'QcTrEE.sys'
    sysf.write_bytes(bytes(raw))
    log = []
    run([SIGNTOOL, 'remove', '/s', sysf], log)
    unsigned = sha(sysf)
    run([SIGNTOOL, 'sign', '/fd', 'SHA256', '/sha1', THUMBPRINT, sysf], log)
    fix_checksum(sysf)
    final = sysf.read_bytes()
    for rva, words in PATCHES.items():
        for i, w in enumerate(words):
            if struct.unpack_from('<I', final, rva_to_off(final, rva + 4 * i))[0] != w:
                raise SystemExit('patch lost after signing')
    (out / 'build.log').write_text('\n'.join(log), encoding='utf-8')
    manifest = dict(state='built-signed-pe-checksum-fixed-not-installed', source=str(SRC), source_sha256=sha(SRC),
                    patches={'0x%x' % r: ['0x%08x' % w for w in ws] for r, ws in PATCHES.items()}, listing=listing,
                    unsigned_sha256=unsigned, sys_sha256=sha(sysf), size=len(final), certificate_thumbprint=THUMBPRINT, installed=False)
    (out / 'manifest.json').write_text(json.dumps(manifest, indent=1), encoding='utf-8')
    print('BUILT', out, manifest['sys_sha256'])


if __name__ == '__main__':
    main()
