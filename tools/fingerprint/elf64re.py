"""Static AArch64 ELF helper for reverse engineering split Qualcomm images (<name>.mdt + .bNN) or plain ELF files (2026-12-07,
fingerprint front). Read-only; local analysis only (never publish the analysed images or parts of them).

Commands:
  strings <img> [regex]        strings with their VA
  xref <img> <va|"text">       code sites that build the VA (ADRP+ADD / ADRP+LDR) ; "text" = first string matching it
  dis <img> <va> [count]       disassemble, annotating ADRP+ADD targets with strings and BL targets with known names
  func <img> <va>              disassemble from <va> until RET (max 3000)
  callers <img> <va>           BL sites to <va>
  named <img>                  functions named by a __func__-style string used in their body (heuristic: name strings
                               referenced inside the function that also look like identifiers)
<img> = path to .mdt (segments .bNN next to it) or an ELF file.
"""
import re
import struct
import sys
from pathlib import Path

import capstone

MD = capstone.Cs(capstone.CS_ARCH_ARM64, capstone.CS_MODE_ARM)
MD.detail = False


class Image:
    def __init__(self, path):
        p = Path(path)
        head = p.read_bytes()
        assert head[:4] == b'\x7fELF' and head[4] == 2
        phoff = struct.unpack_from('<Q', head, 0x20)[0]
        phes, phnum = struct.unpack_from('<HH', head, 0x36)
        self.segs = []
        for i in range(phnum):
            ptype, flags, off, va, pa, fsz, msz, al = struct.unpack_from('<IIQQQQQQ', head, phoff + i * phes)
            if ptype != 1 or msz == 0:
                continue
            if p.suffix == '.mdt':
                data = (p.with_suffix('.b%02d' % i)).read_bytes()[:fsz]
            else:
                data = head[off:off + fsz]
            data = data + b'\0' * (msz - len(data))
            self.segs.append((va, data, flags))
        self.segs.sort()
        self.code = [(va, data) for va, data, fl in self.segs if fl & 1]

    def read(self, va, n):
        for base, data, _ in self.segs:
            if base <= va < base + len(data):
                return data[va - base:va - base + n]
        return None

    def cstr(self, va, maxlen=200):
        b = self.read(va, maxlen)
        if not b:
            return None
        z = b.find(b'\0')
        if z <= 0:
            return None
        s = b[:z]
        if all(32 <= c < 127 or c in (9, 10) for c in s) and len(s) >= 3:
            return s.decode()
        return None

    def strings(self, minlen=4):
        for base, data, _ in self.segs:
            for m in re.finditer(rb'[\x20-\x7e\t\n]{%d,}\x00' % minlen, data):
                yield base + m.start(), m.group()[:-1].decode()

    def insns(self):
        for base, data in self.code:
            for off in range(0, len(data) - 3, 4):
                yield base + off, struct.unpack_from('<I', data, off)[0]


def decode_adrp(va, w):
    if (w & 0x9F000000) != 0x90000000:
        return None
    rd = w & 31
    immlo = (w >> 29) & 3
    immhi = (w >> 5) & 0x7FFFF
    imm = (immhi << 2) | immlo
    if imm & (1 << 20):
        imm -= 1 << 21
    return rd, (va & ~0xFFF) + (imm << 12)


def add_imm(w):
    # ADD Xd, Xn, #imm (64-bit, shift 0/12)
    if (w & 0xFF800000) == 0x91000000:
        sh = (w >> 22) & 1
        imm = ((w >> 10) & 0xFFF) << (12 if sh else 0)
        return w & 31, (w >> 5) & 31, imm
    return None


def ldr_imm(w):
    # LDR/STR (unsigned offset) 64/32-bit and LDRB etc: return (rn, scaled offset)
    if (w & 0x3B000000) == 0x39000000:
        size = (w >> 30) & 3
        imm = ((w >> 10) & 0xFFF) << size
        return (w >> 5) & 31, imm
    return None


def xrefs(img, target):
    out = []
    prev = {}
    for va, w in img.insns():
        a = decode_adrp(va, w)
        if a:
            prev[a[0]] = (va, a[1])
            continue
        ad = add_imm(w)
        if ad and ad[1] in prev and prev[ad[1]][0] >= va - 1024:
            if prev[ad[1]][1] + ad[2] == target:
                out.append(va)
        ld = ldr_imm(w)
        if ld and ld[0] in prev and prev[ld[0]][0] >= va - 1024:
            if prev[ld[0]][1] + ld[1] == target:
                out.append(va)
    return out


def bl_target(va, w):
    if (w & 0xFC000000) == 0x94000000:
        imm = w & 0x3FFFFFF
        if imm & (1 << 25):
            imm -= 1 << 26
        return va + imm * 4
    return None


def dis(img, va, count=None, until_ret=False, names=None):
    names = names or {}
    regs = {}
    n = 0
    while True:
        b = img.read(va, 4)
        if not b or len(b) < 4:
            break
        w = struct.unpack('<I', b)[0]
        ins = list(MD.disasm(b, va))
        txt = (ins[0].mnemonic + ' ' + ins[0].op_str) if ins else '.word 0x%08x' % w
        note = ''
        a = decode_adrp(va, w)
        if a:
            regs[a[0]] = a[1]
        ad = add_imm(w)
        if ad and ad[1] in regs:
            t = regs[ad[1]] + ad[2]
            s = img.cstr(t)
            note = ' ; =0x%x' % t + (' "%s"' % s[:90].replace('\n', '\\n') if s else '')
            regs[ad[0]] = t
        bt = bl_target(va, w)
        if bt is not None:
            note = ' ; -> 0x%x %s' % (bt, names.get(bt, ''))
        print('%08x: %08x  %-40s%s' % (va, w, txt, note))
        n += 1
        va += 4
        if count and n >= count:
            break
        if until_ret and (w == 0xD65F03C0 or n >= 3000):
            break


def func_start(img, va):
    """walk back to a likely prologue (STP X29, X30 / SUB SP / PACIASP) within 0x4000"""
    for back in range(0, 0x4000, 4):
        b = img.read(va - back, 4)
        if not b:
            break
        w = struct.unpack('<I', b)[0]
        if w == 0xD503233F:  # paciasp
            return va - back
        if (w & 0xFFC07FFF) == 0xA9807BFD or (w & 0xFFC07FFF) == 0xA9007BFD:  # stp x29,x30,[sp,#-n]! / stp x29,x30,[sp,#n]
            # look for a preceding sub sp / stp pre-index
            c = va - back
            for k in range(1, 8):
                pb = img.read(c - 4 * k, 4)
                pw = struct.unpack('<I', pb)[0]
                if pw == 0xD65F03C0 or (pw & 0xFC000000) == 0x14000000:
                    return c - 4 * (k - 1)
            return c
    return None


def main():
    cmd, path = sys.argv[1], sys.argv[2]
    img = Image(path)
    if cmd == 'strings':
        rx = re.compile(sys.argv[3]) if len(sys.argv) > 3 else None
        for va, s in img.strings():
            if not rx or rx.search(s):
                print('%08x %s' % (va, s[:160].replace('\n', '\\n')))
    elif cmd == 'xref':
        t = sys.argv[3]
        if not re.fullmatch(r'(0x)?[0-9a-fA-F]+', t):
            hits = [va for va, s in img.strings() if s == t] or [va for va, s in img.strings() if t in s]
            print('string at', [hex(h) for h in hits[:5]])
            tv = hits[0]
        else:
            tv = int(t, 16)
        for x in xrefs(img, tv):
            fs = func_start(img, x)
            print('xref %08x (func ~%s)' % (x, hex(fs) if fs is not None else '?'))
    elif cmd == 'dis':
        dis(img, int(sys.argv[3], 16), int(sys.argv[4]) if len(sys.argv) > 4 else 40)
    elif cmd == 'func':
        dis(img, int(sys.argv[3], 16), until_ret=True)
    elif cmd == 'callers':
        t = int(sys.argv[3], 16)
        for va, w in img.insns():
            if bl_target(va, w) == t:
                fs = func_start(img, va)
                print('bl %08x (func ~%s)' % (va, hex(fs) if fs is not None else '?'))


if __name__ == '__main__' and sys.argv[1] != 'calls':
    main()


def load_syms(path):
    """<img>.syms next to the image (written by the 'syms' dump): 'va size info shn name' lines"""
    p = Path(str(path).rsplit('.', 1)[0] + '.syms')
    names = {}
    if p.exists():
        for line in p.read_text().splitlines():
            f = line.split()
            if len(f) >= 5 and int(f[0], 16):
                names[int(f[0], 16)] = (f[4], int(f[1], 16))
    return names


def calls_main():
    path, va = sys.argv[2], int(sys.argv[3], 16)
    img = Image(path)
    syms = load_syms(path)
    size = syms.get(va, (None, 0x1000))[1]
    regs = {}
    for a in range(va, va + size, 4):
        w = struct.unpack('<I', img.read(a, 4))[0]
        ad = decode_adrp(a, w)
        if ad:
            regs[ad[0]] = ad[1]
            continue
        x = add_imm(w)
        if x and x[1] in regs:
            regs[x[0]] = regs[x[1]] + x[2]
            s = img.cstr(regs[x[0]])
            if s and len(sys.argv) > 4:
                print('%08x   str "%s"' % (a, s[:100].replace('\n', '\n')))
        t = bl_target(a, w)
        if t is not None:
            print('%08x bl %08x %s' % (a, t, syms.get(t, ('?',))[0]))


if __name__ == '__main__' and sys.argv[1] == 'calls':
    calls_main()
