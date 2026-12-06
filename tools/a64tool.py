"""Static ARM64 PE helper for driver reverse engineering (2026-12-06, microphone / APR front).

Commands:
  strings <pe> [regex]          ASCII and UTF-16LE strings with their RVA
  imports <pe>                  imports with IAT RVA
  xref <pe> <rva>               code sites that build <rva> (ADRP+ADD/LDR pairs) or load it from the IAT
  dis <pe> <rva> [count]        disassemble <count> instructions from <rva>, annotating ADRP+ADD targets with strings
  func <pe> <rva>               disassemble from <rva> until the first RET (max 2000 instructions)
  guids <pe>                    16-byte values in .rdata/.data that look like GUIDs next to xrefs (heuristic)
Needs pefile and capstone. Read-only.
"""
import re
import struct
import sys

import capstone
import pefile


def load(path):
    pe = pefile.PE(path, fast_load=False)
    img = pe.get_memory_mapped_image()
    return pe, img


def text_sections(pe):
    for s in pe.sections:
        if s.Characteristics & 0x20000000:
            yield s.VirtualAddress, s.VirtualAddress + max(s.Misc_VirtualSize, s.SizeOfRawData)


def cstr(img, rva):
    end = img.find(b'\0', rva, rva + 512)
    raw = img[rva:end if end >= 0 else rva + 64]
    if len(raw) >= 3 and all(32 <= c < 127 for c in raw):
        return raw.decode()
    # UTF-16LE
    out = []
    i = rva
    while i + 1 < len(img) and len(out) < 200:
        ch = struct.unpack_from('<H', img, i)[0]
        if ch == 0:
            break
        if not (32 <= ch < 127):
            return None
        out.append(chr(ch))
        i += 2
    return ''.join(out) if len(out) >= 3 else None


def strings(pe, img, rx=None):
    r = re.compile(rx, re.I) if rx else None
    for m in re.finditer(rb'[\x20-\x7e]{5,}', img):
        s = m.group().decode()
        if not r or r.search(s):
            print(f'{m.start():08x} A {s}')
    for m in re.finditer(rb'(?:[\x20-\x7e]\x00){5,}', img):
        s = m.group().decode('utf-16le')
        if not r or r.search(s):
            print(f'{m.start():08x} W {s}')


def imports(pe):
    out = {}
    for d in getattr(pe, 'DIRECTORY_ENTRY_IMPORT', []):
        for i in d.imports:
            rva = i.address - pe.OPTIONAL_HEADER.ImageBase
            out[rva] = f"{d.dll.decode()}!{i.name.decode() if i.name else i.ordinal}"
    return out


def md():
    m = capstone.Cs(capstone.CS_ARCH_ARM64, capstone.CS_MODE_ARM)
    m.skipdata = True
    return m


def scan(pe, img):
    """Yield (insn_rva, target_rva, kind) for ADRP+ADD/LDR/STR pairs and BL targets."""
    m = md()
    for lo, hi in text_sections(pe):
        code = bytes(img[lo:hi])
        regs = {}
        for off in range(0, len(code) - 3, 4):
            w = struct.unpack_from('<I', code, off)[0]
            rva = lo + off
            if (w & 0x9F000000) == 0x90000000:  # ADRP
                rd = w & 0x1F
                imm = ((w >> 29) & 3) | (((w >> 5) & 0x7FFFF) << 2)
                if imm & (1 << 20):
                    imm -= 1 << 21
                regs[rd] = ((rva & ~0xFFF) + (imm << 12), rva)
                continue
            if (w & 0xFF800000) == 0x91000000:  # ADD imm 64
                rn = (w >> 5) & 0x1F
                rd = w & 0x1F
                imm = (w >> 10) & 0xFFF
                if (w >> 22) & 1:
                    imm <<= 12
                if rn in regs and rva - regs[rn][1] < 64:
                    yield rva, regs[rn][0] + imm, 'add'
                    if rd != rn:
                        pass
                continue
            if (w & 0x3B000000) == 0x39000000:  # LDR/STR unsigned imm
                rn = (w >> 5) & 0x1F
                size = (w >> 30) & 3
                imm = ((w >> 10) & 0xFFF) << size
                if rn in regs and rva - regs[rn][1] < 64:
                    yield rva, regs[rn][0] + imm, 'ldst'
                continue
            if (w & 0xFC000000) == 0x94000000:  # BL
                imm = w & 0x3FFFFFF
                if imm & (1 << 25):
                    imm -= 1 << 26
                yield rva, rva + imm * 4, 'bl'


def xref(pe, img, target):
    imp = imports(pe)
    for rva, t, k in scan(pe, img):
        if t == target:
            print(f'{rva:08x} {k}')


def dis(pe, img, start, count=60, until_ret=False):
    m = md()
    imp = imports(pe)
    code = bytes(img[start:start + (count * 4 if not until_ret else 8000)])
    regs = {}
    n = 0
    for ins in m.disasm(code, start):
        note = ''
        w = struct.unpack_from('<I', code, ins.address - start)[0]
        if ins.mnemonic == 'adrp':
            regs[w & 0x1F] = int(ins.op_str.split('#')[-1], 16)
        elif ins.mnemonic == 'add' and '#' in ins.op_str:
            parts = [p.strip() for p in ins.op_str.split(',')]
            rn = parts[1]
            if rn.startswith('x') and rn[1:].isdigit() and int(rn[1:]) in regs and parts[2].startswith('#'):
                t = regs[int(rn[1:])] + int(parts[2].lstrip('#'), 16)
                s = cstr(img, t)
                note = f'  ; {t:#x}' + (f' "{s}"' if s else '')
        elif ins.mnemonic in ('ldr',) and '#' in ins.op_str and '[x' in ins.op_str:
            mm = re.search(r'\[x(\d+), #(0x[0-9a-f]+|\d+)\]', ins.op_str)
            if mm and int(mm.group(1)) in regs:
                t = regs[int(mm.group(1))] + int(mm.group(2), 0)
                note = f'  ; [{t:#x}]' + (f' {imp[t]}' if t in imp else '')
        elif ins.mnemonic == 'bl':
            t = int(ins.op_str.lstrip('#'), 16)
            note = f'  ; sub_{t:x}'
        print(f'{ins.address:08x}: {ins.mnemonic:8s} {ins.op_str}{note}')
        n += 1
        if until_ret and ins.mnemonic == 'ret':
            break
        if n >= (2000 if until_ret else count):
            break


def main():
    cmd, path = sys.argv[1], sys.argv[2]
    pe, img = load(path)
    if cmd == 'strings':
        strings(pe, img, sys.argv[3] if len(sys.argv) > 3 else None)
    elif cmd == 'imports':
        for k, v in sorted(imports(pe).items()):
            print(f'{k:08x} {v}')
    elif cmd == 'xref':
        xref(pe, img, int(sys.argv[3], 16))
    elif cmd == 'dis':
        dis(pe, img, int(sys.argv[3], 16), int(sys.argv[4]) if len(sys.argv) > 4 else 60)
    elif cmd == 'func':
        dis(pe, img, int(sys.argv[3], 16), until_ret=True)


if __name__ == '__main__':
    main()
