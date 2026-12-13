"""prov22 (2026-12-13, cel, step 5 after esw9): Windows' SIM 2 = the eUICC when the physical slot 2 is empty, switched the way
Android does it, inside Windows' own SET; SIM 1 always comes back. TRIAL filter; the daily stays prov13g.

Why (esw9 / simfix2): the stock SET (qbi_svc_bc_ext_dssa_slot_mapping_s_uim47_rsp_cb) first sends Windows ReadyState 0 (Off,
0x5f050) and writes 2 silently (0x5f0cc), then UIM 0x46 {logical 1, physical index+1}; Windows only comes back with the
card-status indications of a REAL switch. 0x46 {1, 3} does not move the eUICC (esw9: the modem kept pSIM 1 active on logical 1),
so Windows stayed Off. Android moves the eUICC onto line 2 with 0x30 POWER_DOWN(2) -> 0x46 {2, 3} -> 0x31 POWER_UP(2) (the
sequence prov16b runs at boot), and esw7 showed Settings' eSIM page with the eUICC on line 2 seen through prov13's sub-2 view.

prov22 = prov13 +
  G'' (site 0x5f01c `ldr w8, [x22]`, before the stock 'already in effect' test, the Off event and the cache write):
    - SET 1, physical slot 2 with a card (this callback's own UIM 0x47 response: u32 count @0xc, 0x1c-byte entries from +0x10,
      card_status @0, 2 = PRESENT): stock path (pSIM 2);
    - SET 1, slot 2 empty: prov13's sub-2 flag (.data 0x104f00) = 1 and the chain with physical 3; already in that mode: the
      stock 'already in effect' completion;
    - SET 0 while the flag is set: flag = 0 and the chain with physical 2 (pSIM-2 contact back on line 2); flag clear: stock.
    The chain never sends the Off event nor writes the cache: Windows is told only by the card-status indications that follow
    the real switch, after the SET response (safety net (a): a chain that fails or does not switch leaves Windows as it was).
  E' (the chain's QMI callback; entry = the CFG-valid start of qbi_svc_qmbe_device_log_q_req 0x35ed0, a Qualcomm vendor (QMBE)
    CID handler WwanSvc never calls, reached only through its CID entry 0xe51f0): 0x30 rsp -> 0x46 {2, target} -> 0x31 rsp ->
    the stock completion sub_5f2a8 (as the stock 0x46 callback and the 'already in effect' path do). Every step is logged
    ('q2q sim2 chain msg %x result %d error %d'); a failed allocation answers FAILURE.
  R2 (slot-mapping query): slot 1 while the flag is set. R3 (card info -> ready state): with the flag, a present card without
  applications -> 7 NoEsimProfile. N2: 7 -> MBIM status SUCCESS. SimClass 2 -> 3 (Logical | Removable).
  Space: both QMBE device_log CID entries (0xe51f0 q, 0xe5200 s) -> `mov w0, #4; ret` at 0x35f90; 0x35ed0 = `b E'`; the caves
  in the device_log_s body. The target physical slot of the chain is the byte .data 0x104f05.
"""
from datetime import datetime, timezone
import json
from pathlib import Path
import struct
import subprocess
import sys

import pefile

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'scripts'))
import build_q2qmbbfilter_prov as P  # noqa: E402
import build_q2qbatt as base  # noqa: E402

BASE = ROOT / 'build/q2q-mbbfilter-prov13-20261208T094351Z/qcmbbnetadapterfilter8350.sys'
BASE_SHA = '90aa74ff02c81340451f7154d1a529855a58e5e7c82b4242fd07509db2458ad2'
DLQ, DLQ_END, DLQ_CID = 0x35ed0, 0x35f90, 0xe51f0
DLS, DLS_END, DLS_CID = 0x35f90, 0x361f8, 0xe5200
G_SITE, G_BACK, G_ALREADY, G_OUT = 0x5f01c, 0x5f020, 0x5f028, 0x5f180
COMPLETE = 0x5f2a8
R2_SITE, R2_BACK = 0x5ede8, 0x5edec
R3_SITE, R3_BACK, R3_OUT = 0x3f828, 0x3f82c, 0x3f8b0
N2_SITE, N2_BACK = 0x3f984, 0x3f9a0
SIMCLASS = (0x154e8, 0x38964, 0x6032c)
FMT_G = b'q2q sim2: request %d -> line 2 physical %d (chain)\0'
FMT_E = b'q2q sim2 chain msg %x result %d error %d\0'
ASM_G = '''
    ldr w8, [x22]
    adrp x12, #0x104000
    strb wzr, [x12, #0xf06]
    cbnz w8, r1
    ldrb w9, [x12, #0xf00]
    cbz w9, stock
    strb wzr, [x12, #0xf00]
    mov w13, #2
    b chain
r1:
    ldr x10, [x19, #0x40]
    ldr w11, [x10, #0xc]
    mov w9, #0
    cmp w11, #2
    b.lo esim
    ldr w9, [x10, #0x2c]
    cmp w9, #2
    b.eq stock
esim:
    ldrb w11, [x12, #0xf00]
    cbnz w11, already
    mov w13, #1
    strb w13, [x12, #0xf00]
    mov w13, #3
chain:
    strb w13, [x12, #0xf05]
    mov w3, w13
    mov w2, w8
    adr x1, {fmt}
    mov w0, #0
    bl {log}
    ldr x0, [x19, #8]
    mov w1, #3
    mov w2, #0x30
    adr x3, {e}
    bl {alloc}
    cbz x0, gfail
    ldr w11, [x0, #0x28]
    cmp w11, #4
    b.lo gfail
    ldr x9, [x0, #0x30]
    cbz x9, gfail
    mov w10, #2
    str w10, [x9]
    mov w20, #1
    b {out}
gfail:
    adrp x12, #0x104000
    ldrb w13, [x12, #0xf05]
    cmp w13, #3
    cset w9, ne
    strb w9, [x12, #0xf00]
    ldr x8, [x19, #8]
    mov w9, #2
    str w9, [x8, #0x1c]
    mov w20, #4
    b {out}
already:
    b {already}
stock:
    ldr w8, [x22]
    b {back}
'''
ASM_E = '''
    hint #27
    stp x19, x20, [sp, #-0x20]!
    stp x21, x22, [sp, #0x10]
    stp x29, x30, [sp, #-0x10]!
    mov x29, sp
    mov x19, x0
    ldrh w20, [x19, #0x18]
    ldr x8, [x19, #0x40]
    ldp w21, w4, [x8]
    mov w3, w21
    mov w2, w20
    adr x1, {fmt}
    mov w0, #0
    bl {log}
    cmp w20, #0x30
    b.ne n30
    mov w22, #0x46
    b send
n30:
    cmp w20, #0x46
    b.ne done
    mov w22, #0x31
send:
    ldr x0, [x19, #8]
    mov w1, #3
    mov w2, w22
    adr x3, {entry}
    bl {alloc}
    cbz x0, fail
    ldr w11, [x0, #0x28]
    ldr x9, [x0, #0x30]
    cbz x9, fail
    cmp w11, #4
    b.lo fail
    mov w10, #2
    str w10, [x9]
    cmp w22, #0x46
    b.ne ok
    cmp w11, #8
    b.lo fail
    adrp x10, #0x104000
    ldrb w10, [x10, #0xf05]
    str w10, [x9, #4]
ok:
    mov w0, #1
    b out
done:
    ldr x0, [x19, #8]
    bl {complete}
    b out
fail:
    ldr x8, [x19, #8]
    mov w9, #2
    str w9, [x8, #0x1c]
    mov w0, #4
out:
    ldp x29, x30, [sp], #0x10
    ldp x21, x22, [sp, #0x10]
    ldp x19, x20, [sp], #0x20
    hint #31
    ret
'''
ASM_R2 = '''
    adrp x9, #0x104000
    ldrb w9, [x9, #0xf00]
    cbz w9, keep
    mov w2, #1
keep:
    str w2, [x0]
    b {back}
'''
# R3 (prov22b, 2026-12-13 after esw10): the eUICC on line 2 came up as 'Card is present, but primary app index not known yet'
# (app index >= 8, the 0x3f858 branch -> ReadyState 0 = Windows 'Off'), not as 'no applications' ([x20+0x10] == 0, prov22's test).
# With the flag: a present card whose primary app index is not valid -> 7 NoEsimProfile; otherwise unchanged (flags restored).
ASM_R3 = '''
    cmp w8, #8
    b.lo keep3
    adrp x10, #0x104000
    ldrb w9, [x10, #0xf00]
    cbz w9, keep3r
    ldrb w9, [x10, #0xf07]
    mov w19, #7
    cbnz w9, out3
    mov w19, #0
out3:
    b {out}
keep3r:
    cmp w8, #8
keep3:
    b {back}
'''
# A1/A2 (prov22d, 2026-12-13 after esw10d): Windows does not re-probe on a repeated 7; the 7 must not be declared before the
# eUICC answers its ATR. Both ATR callbacks (indication path 0x44008, query path 0x43e80) also copy their 'euicc supported'
# byte into .data 0x104f07; R3 gives 7 only when it is set, 0 (NotInitialized) otherwise: Windows then sees a real 0 -> 7 change
# once the eUICC is up.
A1_SITE, A1_BACK, A2_SITE, A2_BACK = 0x44008, 0x4400c, 0x43e80, 0x43e84
ASM_A1 = '''
    strb w8, [x22, #0x18]
    adrp x9, #0x104000
    strb w8, [x9, #0xf07]
    b {back}
'''
ASM_A2 = '''
    strb w8, [x21, #0x18]
    adrp x9, #0x104000
    strb w8, [x9, #0xf07]
    b {back}
'''
# EV (prov22c, 2026-12-13 after esw10c): during the chain an early indication already gave 7 (Windows then read the ATR while the
# eUICC was still down: QMI error 37, and gave up); when the eUICC really came up, ind_atr_rsp_cb computed 7 again ('UIM status
# changed, but ready state still 7', euicc supported = 1) and, the cache being unchanged, sent no event. EV (site 0x44090
# `cbz w8, #0x440c4`, the 'unchanged' test after update_cache): unchanged + state 7 + this ATR says eUICC ([x22+0x18]) -> send the
# SUBSCRIBER_READY_STATUS event anyway, once per SET (byte .data 0x104f06, cleared by G'').
EV_SITE, EV_SEND, EV_UNCH = 0x44090, 0x44094, 0x440c4
ASM_EV = '''
    cbnz w8, send
    cmp w20, #7
    b.ne unch
    ldrb w9, [x22, #0x18]
    cbz w9, unch
    adrp x10, #0x104000
    ldrb w9, [x10, #0xf06]
    cbnz w9, unch
    mov w9, #1
    strb w9, [x10, #0xf06]
send:
    b {send}
unch:
    b {unch}
'''
ASM_N2 = '''
    cmp w2, #7
    mov w19, #2
    csel w19, wzr, w19, eq
    b {back}
'''


def main():
    src = BASE.read_bytes()
    if P.sha(src) != BASE_SHA:
        raise SystemExit('unexpected base')
    pe = pefile.PE(data=src, fast_load=True)
    pe.parse_data_directories(directories=[pefile.DIRECTORY_ENTRY['IMAGE_DIRECTORY_ENTRY_BASERELOC']])
    relocs = {r.rva for b in pe.DIRECTORY_ENTRY_BASERELOC for r in b.entries}
    raw = bytearray(src)
    dd = pe.OPTIONAL_HEADER.get_file_offset() + 112 + 4 * 8
    so, sl = struct.unpack_from('<II', raw, dd)
    if not so or so + sl != len(raw):
        raise SystemExit('signature not at the end')
    raw = raw[:so]
    struct.pack_into('<II', raw, dd, 0, 0)
    ib = pe.OPTIONAL_HEADER.ImageBase

    def off(rva):
        return pe.get_offset_from_rva(rva)

    def dis(rva, n):
        return P.dis(raw[off(rva):off(rva) + n], rva)

    for a, cid, end in ((DLQ, DLQ_CID, DLQ_END), (DLS, DLS_CID, DLS_END)):
        if dis(a, 4) != ['%x: pacibsp ' % a] or dis(end, 4) != ['%x: pacibsp ' % end]:
            raise SystemExit('QMBE device_log bounds differ at %x' % a)
        if struct.unpack_from('<Q', raw, off(cid))[0] != ib + a or cid not in relocs:
            raise SystemExit('QMBE CID entry %x differs' % cid)
    data = [s for s in pe.sections if s.Name.startswith(b'.data')][0]
    if not data.VirtualAddress <= 0x104f07 < data.VirtualAddress + data.Misc_VirtualSize:
        raise SystemExit('flag bytes outside .data')
    want = {G_SITE: '5f01c: ldr w8, [x22]', G_BACK: '5f020: cmp w8, w20', G_ALREADY: '5f028: adrp x8, #0xd9000',
            G_OUT: '5f180: mov w0, w20', 0x5f038: '5f038: ldr x0, [x19, #8]', 0x5f03c: '5f03c: bl #0x5f2a8',
            0x5f27c: '5f27c: bl #0x5f2a8', 0x5ef7c: '5ef7c: ldr x10, [x19, #0x40]', 0x5efcc: '5efcc: ldr w11, [x10, #0xc]',
            0x5efe4: '5efe4: ldr w9, [x8, #0x14]', 0x5f134: '5f134: bl #0x29538', R2_SITE: '5ede8: str w2, [x0]',
            R3_SITE: '3f828: cmp w8, #8', R3_BACK: '3f82c: b.hs #0x3f858', R3_OUT: '3f8b0: ldr w2, [x20]',
            N2_SITE: '3f984: mov w19, #2', 0x3f988: '3f988: b #0x3f9a0', EV_SITE: '44090: cbz w8, #0x440c4',
            0x44094: '44094: ldr x8, [x19, #8]', 0x440c4: '440c4: b #0x357fc', 0x44054: '44054: ldrb w8, [x22, #0x18]',
            A1_SITE: '44008: strb w8, [x22, #0x18]', A1_BACK: '4400c: ldrb w3, [x20, #0x32]',
            A2_SITE: '43e80: strb w8, [x21, #0x18]', A2_BACK: '43e84: ldrb w3, [x19, #0x32]'}
    want.update({a: '%x: mov w9, #2' % a for a in SIMCLASS})
    for a, w in want.items():
        if dis(a, 4) != [w]:
            raise SystemExit('site differs at %x: %r (want %r)' % (a, dis(a, 4), w))
    brk = bytes.fromhex('000020d4')
    rq = bytearray(brk * ((DLQ_END - DLQ) // 4))
    rs = bytearray(brk * ((DLS_END - DLS) // 4))
    stub = P.assemble('mov w0, #4\nret', DLS)
    rs[0:len(stub)] = stub
    plist = [dict(rva=[hex(DLQ_CID), hex(DLS_CID)], why='both QMBE device_log CID entries -> mov w0, #4; ret at 0x35f90')]
    at = DLS + 8
    jumps = []

    def place(name, asm, fmt, site, why, **kw):
        """assemble at `at` (format string, if any, 8-aligned right after the code); returns the code address"""
        nonlocal at
        a = at
        tg = {k: hex(v) for k, v in kw.items()}
        if fmt:
            probe = P.assemble(asm.format(fmt=hex(a), **tg), a)
            fa = a + ((len(probe) + 7) & ~7)
            code = P.fix_adr(P.assemble(asm.format(fmt=hex(fa), **tg), a), a, [fa] + kw.pop('_adr_more', []))
            if len(code) != len(probe):
                raise SystemExit(name + ' size changed')
            rs[a - DLS:a - DLS + len(code)] = code
            rs[fa - DLS:fa - DLS + len(fmt)] = fmt
            at = (fa + len(fmt) + 3) & ~3
        else:
            code = P.assemble(asm.format(**tg), a)
            rs[a - DLS:a - DLS + len(code)] = code
            at = a + len(code)
        if site is not None:
            jumps.append((site, a))
        plist.append(dict(rva=hex(a), site=hex(site) if site is not None else None, why=name + ': ' + why, code=P.dis(code, a)))
        return a

    # E' body first (G'' needs E's entry = DLQ); keystone mis-encodes adr: the second adr (x3, the entry) is fixed too
    e_body = at
    probe = P.assemble(ASM_E.format(fmt=hex(e_body), log=hex(P.LOG), entry=hex(DLQ), alloc=hex(P.TXN_ALLOC), complete=hex(COMPLETE)), e_body)
    fa = e_body + ((len(probe) + 7) & ~7)
    code = P.fix_adr(P.assemble(ASM_E.format(fmt=hex(fa), log=hex(P.LOG), entry=hex(DLQ), alloc=hex(P.TXN_ALLOC), complete=hex(COMPLETE)), e_body),
                     e_body, [fa, DLQ])
    if len(code) != len(probe):
        raise SystemExit("E' size changed")
    rs[e_body - DLS:e_body - DLS + len(code)] = code
    rs[fa - DLS:fa - DLS + len(FMT_E)] = FMT_E
    plist.append(dict(rva=hex(e_body), why="E': chain callback 0x30 -> 0x46 {2, target} -> 0x31 -> stock completion", code=P.dis(code, e_body)))
    at = (fa + len(FMT_E) + 3) & ~3
    entry = P.assemble('b %s' % hex(e_body), DLQ)
    rq[0:len(entry)] = entry
    # G''
    g = at
    tg = dict(log=hex(P.LOG), e=hex(DLQ), alloc=hex(P.TXN_ALLOC), out=hex(G_OUT), already=hex(G_ALREADY), back=hex(G_BACK))
    probe = P.assemble(ASM_G.format(fmt=hex(g), **tg), g)
    fg = g + ((len(probe) + 7) & ~7)
    code = P.fix_adr(P.assemble(ASM_G.format(fmt=hex(fg), **tg), g), g, [fg, DLQ])
    if len(code) != len(probe):
        raise SystemExit("G'' size changed")
    rs[g - DLS:g - DLS + len(code)] = code
    rs[fg - DLS:fg - DLS + len(FMT_G)] = FMT_G
    jumps.append((G_SITE, g))
    plist.append(dict(rva=hex(g), site=hex(G_SITE), why="G'': SIM 2 empty -> flag + chain (physical 3); SIM 1 with the flag -> clear + chain "
                      '(physical 2); otherwise stock', code=P.dis(code, g)))
    if (fg + len(FMT_G) + 3) & ~3 > DLS_END:
        raise SystemExit("E' + G'' too large")
    # R2/R3/N2 go into the rest of the device_log_q body (after its `b E'`); no format strings there
    qa = DLQ + 4
    for name, asm, site, why, kw in (('R2', ASM_R2, R2_SITE, 'slot-mapping query: slot 1 while the flag is set', dict(back=R2_BACK)),
                                     ('R3', ASM_R3, R3_SITE, 'with the flag, a present card without a valid primary app index -> 7 if the ATR confirmed an eUICC, else 0',
                                      dict(back=R3_BACK, out=R3_OUT)),
                                     ('N2', ASM_N2, N2_SITE, 'ReadyState 7 -> MBIM status SUCCESS', dict(back=N2_BACK)),
                                     ('EV', ASM_EV, EV_SITE, 'unchanged ReadyState 7 with an eUICC ATR -> send the event once per SET',
                                      dict(send=EV_SEND, unch=EV_UNCH)),
                                     ('A1', ASM_A1, A1_SITE, 'indication ATR: euicc supported -> global 0x104f07', dict(back=A1_BACK)),
                                     ('A2', ASM_A2, A2_SITE, 'query ATR: euicc supported -> global 0x104f07', dict(back=A2_BACK))):
        code = P.assemble(asm.format(**{k: hex(v) for k, v in kw.items()}), qa)
        rq[qa - DLQ:qa - DLQ + len(code)] = code
        jumps.append((site, qa))
        plist.append(dict(rva=hex(qa), site=hex(site), why=name + ': ' + why, code=P.dis(code, qa)))
        qa += len(code)
    if qa > DLQ_END:
        raise SystemExit('R caves too large: %x' % qa)
    raw[off(DLQ):off(DLQ) + len(rq)] = rq
    raw[off(DLS):off(DLS) + len(rs)] = rs
    struct.pack_into('<Q', raw, off(DLQ_CID), ib + DLS)
    for site, target in jumps:
        raw[off(site):off(site) + 4] = P.assemble('b %s' % hex(target), site)
    for a in SIMCLASS:
        raw[off(a):off(a) + 4] = P.assemble('mov w9, #3', a)
    plist.append(dict(rva=[hex(a) for a in SIMCLASS], why='SimClass 2 -> 3 (Logical | Removable)'))
    target = ROOT / 'build' / ('q2q-mbbfilter-prov22d-' + datetime.now(timezone.utc).strftime('%Y%m%dT%H%M%SZ'))
    target.mkdir(exist_ok=False)
    out = target / 'qcmbbnetadapterfilter8350.sys'
    out.write_bytes(bytes(raw))
    subprocess.run([str(base.SIGNTOOL), 'sign', '/fd', 'SHA256', '/sha1', base.THUMBPRINT, str(out)], check=True, capture_output=True)
    subprocess.run([sys.executable, str(ROOT / 'scripts/pe_checksum.py'), str(out), '--fix'], check=True, capture_output=True)
    final = out.read_bytes()
    (target / 'manifest.json').write_text(json.dumps(dict(state='built-signed-not-installed', base=str(BASE.relative_to(ROOT)),
                                                          base_sha256=BASE_SHA, sys_sha256=P.sha(final), patches=plist), indent=2),
                                          encoding='utf-8')
    print(target)
    print(P.sha(final))


if __name__ == '__main__':
    main()
