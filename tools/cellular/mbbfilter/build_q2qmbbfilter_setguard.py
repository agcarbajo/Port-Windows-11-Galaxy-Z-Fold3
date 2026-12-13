"""prov13g (2026-12-13, cel): the DAILY filter prov13 + a guard for Windows' slot-mapping SET to an EMPTY slot.

User report (daily dsp1 + prov13): choosing "SIM 2" in Settings (slot 2 empty) and then "SIM 1" again leaves the cellular stack
"Off" (no data) until a reboot. Reproduced in simfix2 (backups/trial-hook-dataup-observe-simfix2-20261213T014040Z):
  SET 1: qbi_svc_bc_ext_dssa_slot_mapping_s_uim47_rsp_cb sends Windows a SUBSCRIBER_READY_STATUS event with ReadyState 0
         (update_cache_and_ready_status_evt_from_different_svc, 0x5f050: Windows shows 'Pila desactivada'), writes 2 silently
         into the cache and sends UIM 0x46 {logical 1, physical 2}: the modem maps logical 1 to the empty contact.
  SET 0: the same callback reads 'current physical_slot value = 0' (the empty slot is not counted) -> 'Mapping is already in
         effect' -> nothing is switched back and no event follows: Windows stays Off, SIM 1 unusable until reboot.
The modem does not keep that mapping across reboots (simfix1: logical 1 -> physical 0 at boot, HTTP 200).

Guard G (site 0x5f01c `ldr w8, [x22]`, before the 'already in effect' test and before the ReadyState-0 event at 0x5f050):
a SET to slot index 1 whose physical slot 2 has no card is refused. The card state is read from this callback's own UIM 0x47
GET_SLOT_STATUS response ([x19+0x40]: u32 count @0xc, then 0x1c-byte physical slot entries from +0x10 = {card_status u32 @0,
slot_state u32 @4 (the stock loop at 0x5efe4 reads it), logical_slot u8 @8 (logged at 0x5f014), iccid...}; card_status 2 =
PRESENT): count < 2 or entry 1 card_status != 2 -> MBIM status FAILURE in the transaction (+0x1c = 2, as the
stock error path at 0x5efbc does) and return 4, without the event, without the cache write and without UIM 0x46. Windows keeps
SIM 1. With a card in slot 2, or for slot 0, the stock path runs unchanged. The refusal is logged ('q2q setguard ...').
Space: qbi_svc_qmbe_device_log_s_req (0x35f90, 0x268 bytes, a Qualcomm vendor (QMBE) CID handler reached only through the CID
table entry 0xe5200, no direct branch into it; WwanSvc does not use QMBE): its first instructions become `mov w0, #4; ret`
(the set fails cleanly at the same CFG-valid address) and the rest of its body holds G and its format string.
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
QMBE_DLS, QMBE_DLS_END, QMBE_DLS_CID = 0x35f90, 0x361f8, 0xe5200
G_SITE, G_BACK, G_OUT = 0x5f01c, 0x5f020, 0x5f180
FMT_G = b'q2q setguard: SET slot %d refused, slot card status %d\0'
ASM_G = '''
    ldr w8, [x22]
    cmp w8, #1
    b.ne ok
    ldr x10, [x19, #0x40]
    mov w9, #0
    ldr w11, [x10, #0xc]
    cmp w11, #2
    b.lo refuse
    ldr w9, [x10, #0x2c]
    cmp w9, #2
    b.eq ok
refuse:
    mov w3, w9
    mov w2, w8
    adr x1, {fmt}
    mov w0, #0
    bl {log}
    ldr x8, [x19, #8]
    mov w9, #2
    str w9, [x8, #0x1c]
    mov w20, #4
    b {out}
ok:
    ldr w8, [x22]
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

    # preconditions
    if dis(QMBE_DLS, 4) != ['35f90: pacibsp '] or dis(QMBE_DLS_END, 4) != ['361f8: pacibsp ']:
        raise SystemExit('QMBE device_log_s bounds differ')
    if struct.unpack_from('<Q', raw, off(QMBE_DLS_CID))[0] != ib + QMBE_DLS or QMBE_DLS_CID not in relocs:
        raise SystemExit('QMBE device_log_s CID entry differs')
    want = {G_SITE: '5f01c: ldr w8, [x22]', G_BACK: '5f020: cmp w8, w20', 0x5ef7c: '5ef7c: ldr x10, [x19, #0x40]', 0x5efcc: '5efcc: ldr w11, [x10, #0xc]', 0x5efe4: '5efe4: ldr w9, [x8, #0x14]',
            0x5efbc: '5efbc: ldr x8, [x19, #8]', 0x5efc4: '5efc4: str w9, [x8, #0x1c]', G_OUT: '5f180: mov w0, w20',
            0x5ef48: '5ef48: mov w20, #4'}
    # simfix3 (2026-12-13): the first guard read the DSSA cache (x21 +8), which held 2 for 'slot 1' with slot 2 empty: not the
    # card status of slot index 1 (x21+0 is apparently slot index 0). The guard now reads the 0x47 response itself.
    for a, w in want.items():
        if dis(a, 4) != [w]:
            raise SystemExit('site differs at %x: %r' % (a, dis(a, 4)))
    stub = P.assemble('mov w0, #4\nret', QMBE_DLS)
    g = QMBE_DLS + 8
    probe = P.assemble(ASM_G.format(fmt=hex(g), log=hex(P.LOG), out=hex(G_OUT), back=hex(G_BACK)), g)
    fmt_at = g + ((len(probe) + 7) & ~7)
    code = P.fix_adr(P.assemble(ASM_G.format(fmt=hex(fmt_at), log=hex(P.LOG), out=hex(G_OUT), back=hex(G_BACK)), g), g, [fmt_at])
    if len(code) != len(probe) or fmt_at + len(FMT_G) > QMBE_DLS_END:
        raise SystemExit('cave G size')
    region = bytearray(bytes.fromhex('000020d4') * ((QMBE_DLS_END - QMBE_DLS) // 4))   # brk #0
    region[0:len(stub)] = stub
    region[g - QMBE_DLS:g - QMBE_DLS + len(code)] = code
    region[fmt_at - QMBE_DLS:fmt_at - QMBE_DLS + len(FMT_G)] = FMT_G
    raw[off(QMBE_DLS):off(QMBE_DLS) + len(region)] = region
    raw[off(G_SITE):off(G_SITE) + 4] = P.assemble('b %s' % hex(g), G_SITE)
    plist = [dict(rva=hex(QMBE_DLS), why='QMBE device_log_s -> mov w0, #4; ret (the vendor set fails cleanly); its body = cave G'),
             dict(rva=hex(g), why='G: SET to slot 1 with no card present -> FAILURE, no event, no cache write, no UIM 0x46',
                  code=P.dis(code, g)),
             dict(rva=hex(G_SITE), why='ldr w8, [x22] -> b G')]
    target = ROOT / 'build' / ('q2q-mbbfilter-prov13g-' + datetime.now(timezone.utc).strftime('%Y%m%dT%H%M%SZ'))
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
