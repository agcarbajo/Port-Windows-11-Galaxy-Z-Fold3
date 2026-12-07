"""q2q_wpp_map (2026-12-07, fingerprint front): host-only map of the WPP trace calls of a driver with no TMF (QcTrEE.sys):
for every call to a WPP helper it records (trace GUID at the address passed in x2, message number w1, source file string
in x4/x5 when present, line number constant in w5/w6, function name). Used to read raw WPP events from an ETL by
(event GUID, message number). usage: q2q_wpp_map.py <driver.sys> <helper rva> [<helper rva> ...] > map.json"""
import json
import re
import struct
import sys
import uuid

import capstone
import pefile

pe = pefile.PE(sys.argv[1])
img = pe.get_memory_mapped_image()
helpers = {int(x, 16) for x in sys.argv[2:]}
md = capstone.Cs(capstone.CS_ARCH_ARM64, capstone.CS_MODE_ARM)
md.skipdata = True


def cstr(rva):
    e = img.find(b'\0', rva)
    s = img[rva:e]
    return s.decode('latin1') if 0 < len(s) < 200 and all(32 <= c < 127 for c in s) else None


out = []
for s in pe.sections:
    if not s.Characteristics & 0x20000000:
        continue
    base = s.VirtualAddress
    code = img[base:base + s.Misc_VirtualSize]
    regs, window = {}, []
    for ins in md.disasm(code, base):
        m, op = ins.mnemonic, ins.op_str
        if m == 'adrp':
            r, v = op.split(', #')
            regs[r] = int(v, 16)
        elif m == 'add' and re.match(r'x\d+, x\d+, #0x[0-9a-f]+$', op):
            d, sreg, v = re.split(r', #?', op)
            if sreg in regs:
                regs[d] = regs[sreg] + int(v, 16)
        elif m == 'mov' and re.match(r'w\d+, #(0x)?[0-9a-f]+$', op):
            d, v = op.split(', #')
            regs[d] = int(v, 0)
        elif m == 'bl':
            t = int(op.lstrip('#'), 16)
            if t in helpers:
                g = regs.get('x2')
                guid = str(uuid.UUID(bytes_le=bytes(img[g:g + 16]))) if g else None
                strs = {r: cstr(regs[r]) for r in ('x4', 'x5') if r in regs and regs[r] < len(img)}
                out.append(dict(at=hex(ins.address), helper=hex(t), guid=guid, msg=regs.get('w1'),
                                line=regs.get('w5') if isinstance(regs.get('w5'), int) and regs.get('w5') < 0x10000 else regs.get('w6'),
                                strings={k: v for k, v in strs.items() if v}))
            regs = {}
        elif m in ('b', 'ret', 'br', 'blr'):
            regs = {} if m != 'blr' else regs
json.dump(out, sys.stdout, indent=0)
