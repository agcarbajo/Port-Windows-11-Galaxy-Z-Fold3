"""Build freestanding ARM64 SM8350 vfe580 / BUS_VER3 / CSID580 shim (q2qisp580.bin)
for injection as the non-paged RX `.q2q` section (RVA 0x71000) of qccamisp8350.sys:
  - Page 0 (0x71000..0x71FFF): 13 hand-assembled & Capstone-verified ARM64 veneers.
  - Page 1+ (0x72000..): 4 KiB-aligned compiled `.text` (with `/MERGE:.rdata=.text`)
    from src/q2qisp580/q2qisp580.c, strictly asserted to have 0 base relocations,
    0 external imports, and 0 mutable static globals.
Outputs:
  - build/q2q-isp580/q2qisp580.bin
  - build/q2q-isp580/trampolines.json
"""
import hashlib
import json
import os
from pathlib import Path
import struct
import subprocess
import sys
import pefile
from capstone import Cs, CS_ARCH_ARM64, CS_MODE_ARM

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'scripts'))
import build_q2qfp as base  # noqa: E402

SEC_VA = 0x71000
CLEAN_DCACHE_VA = 0x71F00  # Fixed RVA in Page 0 for ARM64 PoC D-cache clean helper
CODE_VA = 0x72000  # 4 KiB-aligned start of compiled C .text so ADRP offsets stay exact!


# ---- Minimal exact ARM64 encoders (every emitted instruction is Capstone-verified below) ----
def enc_b(pc: int, target: int) -> int:
    delta = target - pc
    assert (delta & 3) == 0 and -(1 << 27) <= delta < (1 << 27), f'b out of range: {pc:#x}->{target:#x}'
    return 0x14000000 | ((delta >> 2) & 0x03FFFFFF)


def enc_bl(pc: int, target: int) -> int:
    delta = target - pc
    assert (delta & 3) == 0 and -(1 << 27) <= delta < (1 << 27), f'bl out of range: {pc:#x}->{target:#x}'
    return 0x94000000 | ((delta >> 2) & 0x03FFFFFF)


def enc_bcond(pc: int, target: int, cond: int) -> int:
    delta = target - pc
    assert (delta & 3) == 0 and -(1 << 20) <= delta < (1 << 20), f'b.cond out of range: {pc:#x}->{target:#x}'
    return 0x54000000 | (((delta >> 2) & 0x7FFFF) << 5) | (cond & 0xF)


def enc_adrp(pc: int, target_page: int, rd: int) -> int:
    assert (target_page & 0xFFF) == 0
    delta_pages = (target_page - (pc & ~0xFFF)) >> 12
    assert -(1 << 20) <= delta_pages < (1 << 20)
    imm = delta_pages & 0x1FFFFF
    immlo = imm & 0x3
    immhi = (imm >> 2) & 0x7FFFF
    return 0x90000000 | (immlo << 29) | (immhi << 5) | (rd & 0x1F)


def enc_mov_x(rd: int, rm: int) -> int:
    return 0xAA0003E0 | ((rm & 0x1F) << 16) | (rd & 0x1F)


def enc_movz_w(rd: int, imm16: int, shift: int = 0) -> int:
    hw = shift // 16
    assert hw in (0, 1) and 0 <= imm16 <= 0xFFFF
    return 0x52800000 | (hw << 21) | (imm16 << 5) | (rd & 0x1F)


def enc_movk_w(rd: int, imm16: int, shift: int = 0) -> int:
    hw = shift // 16
    assert hw in (0, 1) and 0 <= imm16 <= 0xFFFF
    return 0x72800000 | (hw << 21) | (imm16 << 5) | (rd & 0x1F)


def enc_add_x_imm(rd: int, rn: int, imm12: int, shift12: int = 0) -> int:
    assert 0 <= imm12 <= 0xFFF and shift12 in (0, 1)
    return 0x91000000 | (shift12 << 22) | (imm12 << 10) | ((rn & 0x1F) << 5) | (rd & 0x1F)


def enc_cmp_w_imm(rn: int, imm12: int) -> int:
    assert 0 <= imm12 <= 0xFFF
    return 0x7100001F | (imm12 << 10) | ((rn & 0x1F) << 5)


def enc_cmp_w_reg(rn: int, rm: int) -> int:
    return 0x6B00001F | ((rm & 0x1F) << 16) | ((rn & 0x1F) << 5)


def enc_ldr_w_uoff(rt: int, rn: int, off: int) -> int:
    assert (off & 3) == 0 and 0 <= off <= 0x3FFC
    return 0xB9400000 | ((off >> 2) << 10) | ((rn & 0x1F) << 5) | (rt & 0x1F)


def enc_str_w_uoff(rt: int, rn: int, off: int) -> int:
    assert (off & 3) == 0 and 0 <= off <= 0x3FFC
    return 0xB9000000 | ((off >> 2) << 10) | ((rn & 0x1F) << 5) | (rt & 0x1F)


def enc_ldr_x_uoff(rt: int, rn: int, off: int) -> int:
    assert (off & 7) == 0 and 0 <= off <= 0x7FF8
    return 0xF9400000 | ((off >> 3) << 10) | ((rn & 0x1F) << 5) | (rt & 0x1F)


def enc_str_x_uoff(rt: int, rn: int, off: int) -> int:
    assert (off & 7) == 0 and 0 <= off <= 0x7FF8
    return 0xF9000000 | ((off >> 3) << 10) | ((rn & 0x1F) << 5) | (rt & 0x1F)


def enc_cbz_x(rt: int, pc: int, target: int) -> int:
    delta = target - pc
    assert (delta & 3) == 0 and -(1 << 20) <= delta < (1 << 20), f'cbz out of range: {pc:#x}->{target:#x}'
    return 0xB4000000 | (((delta >> 2) & 0x7FFFF) << 5) | (rt & 0x1F)


def enc_cbnz_w(rt: int, pc: int, target: int) -> int:
    delta = target - pc
    assert (delta & 3) == 0 and -(1 << 20) <= delta < (1 << 20), f'cbnz out of range: {pc:#x}->{target:#x}'
    return 0x35000000 | (((delta >> 2) & 0x7FFFF) << 5) | (rt & 0x1F)


def enc_stp_x_uoff(rt: int, rt2: int, rn: int, off: int) -> int:
    assert (off & 7) == 0 and -512 <= off <= 504
    imm7 = (off >> 3) & 0x7F
    return 0xA9000000 | (imm7 << 15) | ((rt2 & 0x1F) << 10) | ((rn & 0x1F) << 5) | (rt & 0x1F)


def enc_ldp_x_uoff(rt: int, rt2: int, rn: int, off: int) -> int:
    assert (off & 7) == 0 and -512 <= off <= 504
    imm7 = (off >> 3) & 0x7F
    return 0xA9400000 | (imm7 << 15) | ((rt2 & 0x1F) << 10) | ((rn & 0x1F) << 5) | (rt & 0x1F)


def enc_stp_x_pre(rt: int, rt2: int, rn: int, off: int) -> int:
    assert (off & 7) == 0 and -512 <= off <= 504
    imm7 = (off >> 3) & 0x7F
    return 0xA9800000 | (imm7 << 15) | ((rt2 & 0x1F) << 10) | ((rn & 0x1F) << 5) | (rt & 0x1F)


def enc_ldp_x_post(rt: int, rt2: int, rn: int, off: int) -> int:
    assert (off & 7) == 0 and -512 <= off <= 504
    imm7 = (off >> 3) & 0x7F
    return 0xA8C00000 | (imm7 << 15) | ((rt2 & 0x1F) << 10) | ((rn & 0x1F) << 5) | (rt & 0x1F)


def enc_stur_x(rt: int, rn: int, simm9: int) -> int:
    assert -256 <= simm9 <= 255
    return 0xF8000000 | ((simm9 & 0x1FF) << 12) | ((rn & 0x1F) << 5) | (rt & 0x1F)


class AsmBuf:
    def __init__(self, base_va: int):
        self.base_va = base_va
        self.words: list[int] = []
        self.labels: dict[str, int] = {}

    @property
    def pc(self) -> int:
        return self.base_va + len(self.words) * 4

    def label(self, name: str) -> int:
        self.labels[name] = self.pc
        return self.pc

    def emit(self, word: int):
        self.words.append(word & 0xFFFFFFFF)

    def to_bytes(self) -> bytes:
        return struct.pack(f'<{len(self.words)}I', *self.words)


def build_c_payload(out_dir: Path) -> tuple[bytes, dict[str, int]]:
    tools = base.VC / 'bin/Hostx64/arm64'
    env = dict(os.environ, PATH=str(tools) + os.pathsep + os.environ.get('PATH', ''))
    src = ROOT / 'src/q2qisp580/q2qisp580.c'
    obj = out_dir / 'q2qisp580.obj'
    dll = out_dir / 'q2qisp580.dll'
    log = out_dir / 'build.log'
    log.write_text('', encoding='utf-8')

    def run(cmd):
        res = subprocess.run([str(c) for c in cmd], cwd=ROOT, env=env, capture_output=True)
        with log.open('ab') as f:
            f.write(res.stdout + res.stderr)
        if res.returncode:
            print(log.read_text(errors='replace')[-3000:])
            raise SystemExit('failed: ' + str(cmd[0]))

    run([
        tools / 'cl.exe', '/nologo', '/c', '/TC', '/O2', '/W4', '/WX',
        '/GS-', '/Zl', '/kernel', '/D_ARM64_',
        '/Fo' + str(obj), src,
    ])
    run([
        tools / 'link.exe', '/NOLOGO', '/DLL', '/NOENTRY', '/NODEFAULTLIB',
        '/MACHINE:ARM64', '/OPT:REF', '/OPT:ICF', '/MERGE:.rdata=.text',
        '/FIXED:NO', '/DYNAMICBASE', '/WX', '/OUT:' + str(dll), obj,
    ])

    pe = pefile.PE(str(dll), fast_load=False)
    assert pe.FILE_HEADER.Machine == 0xAA64, f'Expected ARM64 DLL, got {pe.FILE_HEADER.Machine:#x}'
    assert not hasattr(pe, 'DIRECTORY_ENTRY_IMPORT'), 'q2qisp580.dll must have 0 external imports!'

    # Assert 0 base relocations!
    reloc_count = 0
    if hasattr(pe, 'DIRECTORY_ENTRY_BASERELOC'):
        for blk in pe.DIRECTORY_ENTRY_BASERELOC:
            for e in blk.entries:
                if e.type != 0:
                    reloc_count += 1
    assert reloc_count == 0, f'q2qisp580.dll has {reloc_count} base relocations (must be 0)!'

    sec_names = [s.Name.rstrip(b'\x00').decode('ascii', errors='replace') for s in pe.sections]
    for s in pe.sections:
        nm = s.Name.rstrip(b'\x00')
        assert nm not in (b'.data', b'.bss'), f'Unexpected mutable data section {nm!r} in q2qisp580.dll!'
    text_sec = [s for s in pe.sections if s.Name.rstrip(b'\x00') == b'.text'][0]
    assert text_sec.VirtualAddress == 0x1000, f'Unexpected .text VA {text_sec.VirtualAddress:#x}'

    text_raw = pe.get_data(text_sec.VirtualAddress, text_sec.Misc_VirtualSize)
    exports: dict[str, int] = {}
    assert hasattr(pe, 'DIRECTORY_ENTRY_EXPORT'), 'Missing exports in q2qisp580.dll!'
    for exp in pe.DIRECTORY_ENTRY_EXPORT.symbols:
        name = exp.name.decode('ascii')
        assert text_sec.VirtualAddress <= exp.address < text_sec.VirtualAddress + text_sec.Misc_VirtualSize, \
            f'Export {name} outside .text: {exp.address:#x}'
        exports[name] = CODE_VA + (exp.address - text_sec.VirtualAddress)
    pe.close()

    print(f'[OK] Compiled q2qisp580.dll: sections={sec_names}, .text={len(text_raw)} B, 0 relocs, 0 imports, {len(exports)} exports')
    return bytes(text_raw), exports


def assemble_veneers(exports: dict[str, int]) -> tuple[bytes, bytes, list[dict]]:
    a = AsmBuf(SEC_VA)
    trampolines: list[dict] = []

    def add_tramp(name: str, hook_rva: int, orig_u32: int, veneer_rva: int):
        trampolines.append({
            'name': name,
            'hook_rva': hook_rva,
            'orig_u32': orig_u32,
            'veneer_rva': veneer_rva,
            'branch_u32': enc_b(hook_rva, veneer_rva),
        })

    # 0. Veneer_OpenBases (hook 0x15008: replaces `stp x8, x9, [x22, #0x188]`, returns 0x1500c)
    #    Preserves x0, w2, x3, x20..22, lr; clobbers only x8, x9, x10.
    v0 = a.label('Veneer_OpenBases')
    a.emit(enc_ldr_w_uoff(10, 22, 0x160))      # ldr w10, [x22, #0x160] (ifeId)
    a.emit(enc_cmp_w_imm(10, 4))               # cmp w10, #4
    a.emit(enc_bcond(a.pc, a.pc + 7 * 4, 2))   # b.hs .lite (+7 insns)
    a.emit(enc_add_x_imm(8, 3, 1, 1))          # add x8, x3, #0x1000
    a.emit(enc_add_x_imm(8, 8, 0x200, 0))      # add x8, x8, #0x200  (CSID580 = +0x1200)
    a.emit(enc_add_x_imm(9, 3, 0xA, 1))        # add x9, x3, #0xA000
    a.emit(enc_add_x_imm(9, 9, 0xA00, 0))      # add x9, x9, #0xA00  (BUS_VER3 = +0xAA00)
    a.emit(enc_stp_x_uoff(8, 9, 22, 0x188))    # stp x8, x9, [x22, #0x188]
    a.emit(enc_b(a.pc, 0x1500C))               # b 0x1500c
    # .lite:
    a.emit(enc_add_x_imm(8, 3, 0x200, 0))      # add x8, x3, #0x200  (CSID_LITE = +0x0200)
    a.emit(enc_add_x_imm(9, 3, 1, 1))          # add x9, x3, #0x1000
    a.emit(enc_add_x_imm(9, 9, 0x200, 0))      # add x9, x9, #0x200  (BUS_LITE = +0x1200)
    a.emit(enc_stp_x_uoff(8, 9, 22, 0x188))    # stp x8, x9, [x22, #0x188]
    a.emit(enc_b(a.pc, 0x1500C))               # b 0x1500c
    add_tramp('OpenBases', 0x15008, 0xA918A6C8, v0)

    # 1. Veneer_PowerOn (hook 0x157dc: replaces `ldr x8, [x20, #0x180]`, returns 0x157e0)
    v1 = a.label('Veneer_PowerOn')
    a.emit(enc_stp_x_pre(29, 30, 31, -0x10))   # stp x29, x30, [sp, #-0x10]!
    a.emit(enc_mov_x(0, 20))                   # mov x0, x20 (ctx)
    a.emit(enc_adrp(a.pc, 0, 1))               # adrp x1, #0 (imgBase)
    a.emit(enc_bl(a.pc, exports['Q2qIspOnPowerOn']))
    a.emit(enc_ldp_x_post(29, 30, 31, 0x10))   # ldp x29, x30, [sp], #0x10
    a.emit(enc_ldr_x_uoff(8, 20, 0x180))       # ldr x8, [x20, #0x180]
    a.emit(enc_b(a.pc, 0x157E0))               # b 0x157e0
    add_tramp('PowerOn', 0x157DC, 0xF940C288, v1)

    # 2. Veneer_CdmBase (hook 0x20e58: maps SC8280XP AVS BL[0] + SM8350 UMD CDM bases -> GetHwBase)
    v2 = a.label('Veneer_CdmBase')
    a.emit(0x12004F08)                         # and w8, w24, #0xfffff
    cdm_cases = [
        # SC8280XP AVS 0x09848 BL[0] physical offsets:
        (0xAF000, 0),  # IFE0
        (0xB6000, 1),  # IFE1
        (0xBD000, 2),  # IFE2
        (0xE0000, 3),  # IFE3 (GetHwBase(3)==NULL -> cbz -> 0x2117C)
        (0xC4000, 4),  # IFE_LITE0
        (0xCB000, 5),  # IFE_LITE1
        # SM8350 native UMD physical offsets:
        (0xB4000, 0),  # IFE0
        (0xC3000, 1),  # IFE1
        (0xEF000, 2),  # IFE2
        (0xD9000, 4),  # IFE_LITE0
        (0xDB200, 5),  # IFE_LITE1
    ]
    resolve_branches: list[int] = []
    for base_off, idx in cdm_cases:
        hi = (base_off >> 16) & 0xFFFF
        lo = base_off & 0xFFFF
        a.emit(enc_movz_w(9, hi, 16))
        if lo:
            a.emit(enc_movk_w(9, lo, 0))
        a.emit(enc_cmp_w_reg(8, 9))
        a.emit(enc_bcond(a.pc, a.pc + 3 * 4, 1))  # b.ne next (+3 insns)
        a.emit(enc_movz_w(0, idx, 0))             # mov w0, #idx
        resolve_branches.append(len(a.words))
        a.emit(0)                                 # placeholder: b .cdm_resolve
    a.emit(enc_b(a.pc, 0x2117C))                  # b 0x2117c (unknown base error)
    cdm_resolve_pc = a.label('Veneer_CdmBase_Resolve')
    for wi in resolve_branches:
        a.words[wi] = enc_b(a.base_va + wi * 4, cdm_resolve_pc)
    a.emit(enc_bl(a.pc, 0x277A0))                 # bl #0x277a0 (GetHwBase)
    a.emit(enc_cbz_x(0, a.pc, 0x2117C))           # cbz x0, #0x2117c
    a.emit(enc_mov_x(24, 0))                      # mov x24, x0 (critical for in-buffer subsequent writes!)
    a.emit(enc_movz_w(20, 0, 0))                  # mov w20, #0
    a.emit(enc_str_x_uoff(0, 25, 0xF8))           # str x0, [x25, #0xf8]
    a.emit(enc_b(a.pc, 0x20EA0))                  # b #0x20ea0
    add_tramp('CdmBase', 0x20E58, 0xF142BF1F, v2)

    # 3. Veneer_HalIfeReset (replaces HAL_ife_reset at 0x17530)
    v3 = a.label('Veneer_HalIfeReset')
    a.emit(enc_adrp(a.pc, 0, 1))               # adrp x1, #0 (imgBase)
    a.emit(enc_b(a.pc, exports['Q2qHalIfeReset']))
    add_tramp('HalIfeReset', 0x17530, 0xD503237F, v3)

    # 4. Veneer_HalIfeSetIrqMask (replaces HAL_ife_set_irq_mask at 0x1c1b0)
    v4 = a.label('Veneer_HalIfeSetIrqMask')
    a.emit(enc_b(a.pc, exports['Q2qHalIfeSetIrqMask']))
    add_tramp('HalIfeSetIrqMask', 0x1C1B0, 0xD503237F, v4)

    # 5. Veneer_IfeIst (hook 0x19d64..0x19e1f -> returns 0x19e20 with w23, w21, w20=1, [sp+8..1c])
    v5 = a.label('Veneer_IfeIst')
    a.emit(enc_stp_x_pre(29, 30, 31, -0x30))   # stp x29, x30, [sp, #-0x30]! ([sp+0x10..0x24] = out[5])
    a.emit(enc_mov_x(0, 19))                   # mov x0, x19 (ctx)
    a.emit(enc_add_x_imm(1, 31, 0x10, 0))      # add x1, sp, #0x10 (out)
    a.emit(enc_adrp(a.pc, 0, 2))               # adrp x2, #0 (imgBase)
    a.emit(enc_bl(a.pc, exports['Q2qHalIfeReadAndClearIrq']))
    a.emit(enc_ldr_w_uoff(23, 31, 0x10))       # ldr w23, [sp, #0x10] (v175_top0)
    a.emit(enc_ldr_w_uoff(21, 31, 0x14))       # ldr w21, [sp, #0x14] (v175_top1)
    a.emit(enc_ldr_w_uoff(8,  31, 0x18))       # ldr w8,  [sp, #0x18] (v175_bus0)
    a.emit(enc_ldr_w_uoff(9,  31, 0x1C))       # ldr w9,  [sp, #0x1c] (v175_bus1)
    a.emit(enc_ldr_w_uoff(10, 31, 0x20))       # ldr w10, [sp, #0x20] (v175_bus2)
    a.emit(enc_ldp_x_post(29, 30, 31, 0x30))   # ldp x29, x30, [sp], #0x30 (restore original sp!)
    a.emit(enc_str_w_uoff(8,  31, 0x08))       # str w8,  [sp, #0x08]
    a.emit(enc_str_w_uoff(9,  31, 0x0C))       # str w9,  [sp, #0x0c]
    a.emit(enc_str_w_uoff(10, 31, 0x10))       # str w10, [sp, #0x10]
    a.emit(enc_stur_x(31, 31, 0x14))           # stur xzr, [sp, #0x14]
    a.emit(enc_str_w_uoff(31, 31, 0x1C))       # str wzr, [sp, #0x1c]
    a.emit(enc_movz_w(20, 1, 0))               # mov w20, #1 (required at 0x19f14!)
    a.emit(enc_b(a.pc, 0x19E20))               # b 0x19e20
    add_tramp('IfeIst', 0x19D64, 0xF940C268, v5)

    # 6. Veneer_PostReset (hook 0x1ab90..0x1adcb -> restores x0 = x19, returns 0x1adcc)
    v6 = a.label('Veneer_PostReset')
    a.emit(enc_stp_x_pre(29, 30, 31, -0x10))   # stp x29, x30, [sp, #-0x10]!
    a.emit(enc_mov_x(0, 19))                   # mov x0, x19 (ctx)
    a.emit(enc_adrp(a.pc, 0, 1))               # adrp x1, #0 (imgBase)
    a.emit(enc_bl(a.pc, exports['Q2qHalIfePostResetInit']))
    a.emit(enc_ldp_x_post(29, 30, 31, 0x10))   # ldp x29, x30, [sp], #0x10
    a.emit(enc_mov_x(0, 19))                   # mov x0, x19 (expected by 0x1add8 bl #0x164c0!)
    a.emit(enc_b(a.pc, 0x1ADCC))               # b 0x1adcc
    add_tramp('PostReset', 0x1AB90, 0xF940C268, v6)

    # 7. Veneer_GetBusAddrStatus (replaces HAL_ife_get_bus_addr_status at 0x1c1f8)
    v7 = a.label('Veneer_GetBusAddrStatus')
    a.emit(enc_b(a.pc, exports['Q2qHalIfeGetBusAddrStatus']))
    add_tramp('GetBusAddrStatus', 0x1C1F8, 0x71005C5F, v7)

    # 8. Veneer_SetBusCompMask (replaces HAL_ife_set_bus_comp_mask at 0x1c488)
    v8 = a.label('Veneer_SetBusCompMask')
    a.emit(enc_adrp(a.pc, 0, 1))               # adrp x1, #0 (imgBase)
    a.emit(enc_b(a.pc, exports['Q2qHalIfeSetBusCompMask']))
    add_tramp('SetBusCompMask', 0x1C488, 0xD503237F, v8)

    # 9. Veneer_EnableBusClient (replaces HAL_ife_enable_bus_client at 0x1c9b8)
    v9 = a.label('Veneer_EnableBusClient')
    a.emit(enc_b(a.pc, exports['Q2qHalIfeEnableBusClient']))
    add_tramp('EnableBusClient', 0x1C9B8, 0xD503237F, v9)

    # 10. Veneer_ConfigBusClient (replaces HAL_ife_config_bus_client at 0x1d038)
    v10 = a.label('Veneer_ConfigBusClient')
    a.emit(enc_adrp(a.pc, 0, 3))               # adrp x3, #0 (imgBase)
    a.emit(enc_b(a.pc, exports['Q2qHalIfeConfigBusClient']))
    add_tramp('ConfigBusClient', 0x1D038, 0xD503237F, v10)

    # 11. Veneer_StreamOn (hook 0x16d14..0x16e23 -> returns 0x16e24)
    v11 = a.label('Veneer_StreamOn')
    a.emit(enc_stp_x_pre(29, 30, 31, -0x10))   # stp x29, x30, [sp, #-0x10]!
    a.emit(enc_mov_x(0, 20))                   # mov x0, x20 (ctx)
    a.emit(enc_adrp(a.pc, 0, 1))               # adrp x1, #0 (imgBase)
    a.emit(enc_bl(a.pc, exports['Q2qHalIfeStreamOnTrigger']))
    a.emit(enc_ldp_x_post(29, 30, 31, 0x10))   # ldp x29, x30, [sp], #0x10
    a.emit(enc_b(a.pc, 0x16E24))               # b 0x16e24
    add_tramp('StreamOn', 0x16D14, 0xB941A68E, v11)

    # 12. Veneer_StreamOff (hook 0x17908..0x1793b -> returns 0x1793c)
    v12 = a.label('Veneer_StreamOff')
    a.emit(enc_stp_x_pre(29, 30, 31, -0x10))   # stp x29, x30, [sp, #-0x10]!
    a.emit(enc_mov_x(0, 19))                   # mov x0, x19 (ctx)
    a.emit(enc_adrp(a.pc, 0, 1))               # adrp x1, #0 (imgBase)
    a.emit(enc_bl(a.pc, exports['Q2qHalIfeStreamOffBus']))
    a.emit(enc_ldp_x_post(29, 30, 31, 0x10))   # ldp x29, x30, [sp], #0x10
    a.emit(enc_b(a.pc, 0x1793C))               # b 0x1793c
    add_tramp('StreamOff', 0x17908, 0xF940CA6D, v12)

    # 13. Veneer_CsidConfigFmt (hook 0x189cc: replaces `ldrb w8, [x19]`, returns 0x189d0)
    v13 = a.label('Veneer_CsidConfigFmt')
    a.emit(enc_stp_x_pre(29, 30, 31, -0x10))   # stp x29, x30, [sp, #-0x10]!
    a.emit(enc_mov_x(0, 20))                   # mov x0, x20 (hwCtx)
    a.emit(enc_mov_x(1, 19))                   # mov x1, x19 (csidCfg)
    a.emit(enc_adrp(a.pc, 0, 2))               # adrp x2, #0 (imgBase)
    a.emit(enc_bl(a.pc, exports['Q2qCsidFixFormat']))
    a.emit(enc_ldp_x_post(29, 30, 31, 0x10))   # ldp x29, x30, [sp], #0x10
    a.emit(0x39400268)                         # ldrb w8, [x19]
    a.emit(enc_b(a.pc, 0x189D0))               # b 0x189d0
    add_tramp('CsidConfigFmt', 0x189CC, 0x39400268, v13)

    # 14. Veneer_HfiIpeConfigIo (hook 0x6a6d0: replaces `bl #0x23000`, returns 0x6a6d4)
    v14 = a.label('Veneer_HfiIpeConfigIo')
    a.emit(enc_stp_x_pre(29, 30, 31, -0x10))   # stp x29, x30, [sp, #-0x10]!
    a.emit(enc_mov_x(1, 2))                    # mov x1, x2 (src; x0 already dst = pkt + 0x24)
    a.emit(enc_adrp(a.pc, 0, 2))               # adrp x2, #0 (imgBase)
    a.emit(enc_bl(a.pc, exports['Q2qHfiTranslateIpeConfigIo']))
    a.emit(enc_ldp_x_post(29, 30, 31, 0x10))   # ldp x29, x30, [sp], #0x10
    a.emit(enc_b(a.pc, 0x6A6D4))               # b 0x6a6d4
    add_tramp('HfiIpeConfigIo', 0x6A6D0, 0x97FEE24C, v14)

    # 15. Veneer_HfiProcessFrame (hook 0x68610 BEFORE the w8==0 deferred-fence vs w8!=0 immediate branch:
    #     replaces `ldrb w8, [sp, #0x18]`, returns 0x68614 so BOTH paths get [wrapper + 0x224C] translated)
    v15 = a.label('Veneer_HfiProcessFrame')
    a.emit(enc_add_x_imm(0, 31, 0, 0))         # mov x0, sp (spCaller!)
    a.emit(enc_stp_x_pre(29, 30, 31, -0x10))   # stp x29, x30, [sp, #-0x10]!
    a.emit(enc_adrp(a.pc, 0, 1))               # adrp x1, #0 (imgBase)
    a.emit(enc_bl(a.pc, exports['Q2qHfiTranslateProcessFrame']))
    a.emit(enc_ldp_x_post(29, 30, 31, 0x10))   # ldp x29, x30, [sp], #0x10
    a.emit(0x394063E8)                         # ldrb w8, [sp, #0x18] (original instruction)
    a.emit(enc_b(a.pc, 0x68614))               # b #0x68614
    add_tramp('HfiProcessFrame', 0x68610, 0x394063E8, v15)

    # 17. Veneer_AcquireIfe (hook 0x13e20: translates Ver2->Ver1 CSLIFEDevAcquireInfo, executes `ldrb w8, [x22, #0x58]`, returns 0x13e24)
    v17 = a.label('Veneer_AcquireIfe')
    a.emit(enc_ldr_w_uoff(1, 31, 0x0C))        # ldr w1, [sp, #0x0c] (inSize before adjusting sp!)
    a.emit(enc_stp_x_pre(29, 30, 31, -0x10))   # stp x29, x30, [sp, #-0x10]!
    a.emit(enc_mov_x(0, 22))                   # mov x0, x22 (inBuf)
    a.emit(enc_adrp(a.pc, 0, 2))               # adrp x2, #0 (imgBase)
    a.emit(enc_bl(a.pc, exports['Q2qIfeTranslateAcquireVer2']))
    a.emit(enc_ldp_x_post(29, 30, 31, 0x10))   # ldp x29, x30, [sp], #0x10
    a.emit(enc_str_w_uoff(0, 31, 0x0C))        # str w0, [sp, #0x0c] (update logged paramSize to Ver1 size)
    a.emit(0x394162C8)                         # ldrb w8, [x22, #0x58] (original instruction on translated Ver1 buffer)
    a.emit(enc_b(a.pc, 0x13E24))               # b 0x13e24
    add_tramp('AcquireIfe', 0x13E20, 0x394162C8, v17)

    # 18. Veneer_PostWmStreamOn (hook 0x16e2c: wraps `bl #0x17c80` to refresh comp masks, program
    #     vfe580 core_cfg_0 (+0x002C) & epoch_irq_cfg (+0x2680), and strobe reg_update_cmd (+0x0034)
    #     AFTER all BUS_VER3 WMs are enabled and BEFORE 0x16e60 arms CSID; returns 0x16e30)
    v18 = a.label('Veneer_PostWmStreamOn')
    a.emit(enc_stp_x_pre(29, 30, 31, -0x10))   # stp x29, x30, [sp, #-0x10]!
    a.emit(enc_bl(a.pc, 0x17C80))              # bl #0x17c80 (enable all BUS_VER3 WMs)
    a.emit(enc_cbnz_w(0, a.pc, a.pc + 4 * 4))  # cbnz w0, .postwm_done (+4 insns)
    a.emit(enc_mov_x(0, 20))                   # mov x0, x20 (ctx)
    a.emit(enc_adrp(a.pc, 0, 1))               # adrp x1, #0 (imgBase)
    a.emit(enc_bl(a.pc, exports['Q2qHalIfePostWmStreamOn']))
    a.emit(enc_ldp_x_post(29, 30, 31, 0x10))   # ldp x29, x30, [sp], #0x10
    a.emit(enc_b(a.pc, 0x16E30))               # b #0x16e30
    add_tramp('PostWmStreamOn', 0x16E2C, 0x94000395, v18)

    # 19. Veneer_UpdateBusAddr (replaces HAL_ife_update_bus_addr at 0x1CE18)
    v19 = a.label('Veneer_UpdateBusAddr')
    a.emit(enc_adrp(a.pc, 0, 3))               # adrp x3, #0 (imgBase)
    a.emit(enc_b(a.pc, exports['Q2qHalIfeUpdateBusAddr']))
    add_tramp('UpdateBusAddr', 0x1CE18, 0xD503237F, v19)

    # 20. Veneer_UpdateUbwcV1 (replaces HAL_ife_update_ubwc_v1 at 0x1DBA8)
    v20 = a.label('Veneer_UpdateUbwcV1')
    a.emit(enc_b(a.pc, exports['Q2qHalIfeUpdateUbwcV1']))
    add_tramp('UpdateUbwcV1', 0x1DBA8, 0xD503237F, v20)

    # 21. Veneer_UpdateUbwcV2 (replaces HAL_ife_update_ubwc_v2 at 0x1DE20)
    v21 = a.label('Veneer_UpdateUbwcV2')
    a.emit(enc_b(a.pc, exports['Q2qHalIfeUpdateUbwcV2']))
    add_tramp('UpdateUbwcV2', 0x1DE20, 0xD503237F, v21)

    # 22. Veneer_UpdateStripeCfg (replaces HAL_ife_update_stripe_cfg at 0x1D870)
    v22 = a.label('Veneer_UpdateStripeCfg')
    a.emit(enc_adrp(a.pc, 0, 2))               # adrp x2, #0 (imgBase)
    a.emit(enc_b(a.pc, exports['Q2qHalIfeUpdateStripeCfg']))
    add_tramp('UpdateStripeCfg', 0x1D870, 0xD503237F, v22)

    # 23. Veneer_CsidDualStart (hook 0x1f918 in csid_hal_enable_ipp Dual-IFE enable==1 path):
    #     Write 0x01 (INTERNAL | RESUME_AT_FRAME_BOUNDARY) to csid_pxl_ctrl (+0x208) on BOTH
    #     CSID0 and CSID1 (clearing bits[5:2] so neither CSID stalls in external-halt-slave mode);
    #     preserves w13=0x7004 and returns to 0x1f984.
    v23 = a.label('Veneer_CsidDualStart')
    a.emit(enc_movz_w(9, 1, 0))                # mov w9,  #1             (INTERNAL | RESUME_AT_FRAME_BOUNDARY)
    a.emit(enc_ldr_x_uoff(8, 19, 0x188))       # ldr x8,  [x19, #0x188]  (csidBase)
    a.emit(enc_str_w_uoff(9, 8, 0x208))        # str w9,  [x8, #0x208]   (csid_pxl_ctrl)
    a.emit(enc_b(a.pc, 0x1F984))               # b #0x1f984
    add_tramp('CsidDualStart', 0x1F918, 0xB977DE68, v23)

    # 24. Veneer_HfiMemMap (hook 0x21f00: replaces `bl #0x69f78` for HFI MEM_MAP opcode 0x0E, returns 0x21f04)
    v24 = a.label('Veneer_HfiMemMap')
    a.emit(enc_add_x_imm(5, 31, 0, 0))         # mov x5, sp (spCaller before frame push!)
    a.emit(enc_stp_x_pre(29, 30, 31, -0x40))   # stp x29, x30, [sp, #-0x40]!
    a.emit(enc_stp_x_uoff(0, 1, 31, 0x10))     # stp x0, x1, [sp, #0x10]
    a.emit(enc_stp_x_uoff(2, 3, 31, 0x20))     # stp x2, x3, [sp, #0x20]
    a.emit(enc_str_x_uoff(4, 31, 0x30))        # str x4, [sp, #0x30]
    a.emit(enc_mov_x(0, 5))                    # mov x0, x5 (spCaller)
    a.emit(enc_adrp(a.pc, 0, 1))               # adrp x1, #0 (imgBase)
    a.emit(enc_bl(a.pc, exports['Q2qHfiRecordMemMap']))
    a.emit(enc_ldp_x_uoff(0, 1, 31, 0x10))     # ldp x0, x1, [sp, #0x10]
    a.emit(enc_ldp_x_uoff(2, 3, 31, 0x20))     # ldp x2, x3, [sp, #0x20]
    a.emit(enc_ldr_x_uoff(4, 31, 0x30))        # ldr x4, [sp, #0x30]
    a.emit(enc_bl(a.pc, 0x69F78))              # bl 0x69f78 (HfiSendCmd)
    a.emit(enc_ldp_x_post(29, 30, 31, 0x40))   # ldp x29, x30, [sp], #0x40
    a.emit(enc_b(a.pc, 0x21F04))               # b #0x21f04
    add_tramp('HfiMemMap', 0x21F00, 0x9401201E, v24)

    # 25. Veneer_HfiMemUnmap1 (hook 0x223d8: replaces `bl #0x69f78` for HFI MEM_UNMAP opcode 0x0F, returns 0x223dc)
    v25 = a.label('Veneer_HfiMemUnmap1')
    a.emit(enc_stp_x_pre(29, 30, 31, -0x40))   # stp x29, x30, [sp, #-0x40]!
    a.emit(enc_stp_x_uoff(0, 1, 31, 0x10))     # stp x0, x1, [sp, #0x10]
    a.emit(enc_stp_x_uoff(2, 3, 31, 0x20))     # stp x2, x3, [sp, #0x20]
    a.emit(enc_str_x_uoff(4, 31, 0x30))        # str x4, [sp, #0x30]
    a.emit(enc_mov_x(0, 3))                    # mov x0, x3 (HFI_MEM_MAP_PAYLOAD)
    a.emit(enc_adrp(a.pc, 0, 1))               # adrp x1, #0 (imgBase)
    a.emit(enc_bl(a.pc, exports['Q2qHfiRecordMemUnmap']))
    a.emit(enc_ldp_x_uoff(0, 1, 31, 0x10))     # ldp x0, x1, [sp, #0x10]
    a.emit(enc_ldp_x_uoff(2, 3, 31, 0x20))     # ldp x2, x3, [sp, #0x20]
    a.emit(enc_ldr_x_uoff(4, 31, 0x30))        # ldr x4, [sp, #0x30]
    a.emit(enc_bl(a.pc, 0x69F78))              # bl 0x69f78 (HfiSendCmd)
    a.emit(enc_ldp_x_post(29, 30, 31, 0x40))   # ldp x29, x30, [sp], #0x40
    a.emit(enc_b(a.pc, 0x223DC))               # b #0x223dc
    add_tramp('HfiMemUnmap1', 0x223D8, 0x94011EE8, v25)

    # 26. Veneer_HfiMemUnmap2 (hook 0x66a94: replaces `bl #0x69f78` for HFI MEM_UNMAP cleanup path, returns 0x66a98)
    v26 = a.label('Veneer_HfiMemUnmap2')
    a.emit(enc_stp_x_pre(29, 30, 31, -0x40))   # stp x29, x30, [sp, #-0x40]!
    a.emit(enc_stp_x_uoff(0, 1, 31, 0x10))     # stp x0, x1, [sp, #0x10]
    a.emit(enc_stp_x_uoff(2, 3, 31, 0x20))     # stp x2, x3, [sp, #0x20]
    a.emit(enc_str_x_uoff(4, 31, 0x30))        # str x4, [sp, #0x30]
    a.emit(enc_mov_x(0, 3))                    # mov x0, x3 (HFI_MEM_MAP_PAYLOAD)
    a.emit(enc_adrp(a.pc, 0, 1))               # adrp x1, #0 (imgBase)
    a.emit(enc_bl(a.pc, exports['Q2qHfiRecordMemUnmap']))
    a.emit(enc_ldp_x_uoff(0, 1, 31, 0x10))     # ldp x0, x1, [sp, #0x10]
    a.emit(enc_ldp_x_uoff(2, 3, 31, 0x20))     # ldp x2, x3, [sp, #0x20]
    a.emit(enc_ldr_x_uoff(4, 31, 0x30))        # ldr x4, [sp, #0x30]
    a.emit(enc_bl(a.pc, 0x69F78))              # bl 0x69f78 (HfiSendCmd)
    a.emit(enc_ldp_x_post(29, 30, 31, 0x40))   # ldp x29, x30, [sp], #0x40
    a.emit(enc_b(a.pc, 0x66A98))               # b #0x66a98
    add_tramp('HfiMemUnmap2', 0x66A94, 0x94000D39, v26)

    raw = a.to_bytes()
    assert len(raw) <= (CLEAN_DCACHE_VA - SEC_VA), f'Veneers overflow helper region: {len(raw)} B > {CLEAN_DCACHE_VA - SEC_VA}'

    # Fixed-RVA Page-0 helper: Helper_CleanDcache(const void *va /*x0*/, ULONG len /*w1*/) at 0x71F00
    h_asm = AsmBuf(CLEAN_DCACHE_VA)
    h_asm.label('Helper_CleanDcache')
    h_asm.emit(enc_cbz_x(0, h_asm.pc, CLEAN_DCACHE_VA + 0x24))  # cbz x0, .done
    h_asm.emit(0x34000101)                                      # cbz w1, .done (+0x20)
    h_asm.emit(0x8B214009)                                      # add x9, x0, w1, uxtw
    h_asm.emit(0x927AE408)                                      # and x8, x0, #0xffffffffffffffc0
    loop_pc = h_asm.label('Helper_CleanDcache_Loop')
    h_asm.emit(0xD50B7A28)                                      # dc cvac, x8
    h_asm.emit(enc_add_x_imm(8, 8, 0x40, 0))                    # add x8, x8, #0x40
    h_asm.emit(0xEB09011F)                                      # cmp x8, x9
    h_asm.emit(enc_bcond(h_asm.pc, loop_pc, 3))                 # b.lo .loop
    h_asm.emit(0xD5033F9F)                                      # dsb sy
    assert h_asm.pc == CLEAN_DCACHE_VA + 0x24
    h_asm.emit(0xD65F03C0)                                      # ret
    helper_raw = h_asm.to_bytes()
    assert len(helper_raw) <= (CODE_VA - CLEAN_DCACHE_VA), f'Helper overflows page 0: {len(helper_raw)} B'

    # Capstone verification of every single veneer & helper instruction + trampoline branch!
    md = Cs(CS_ARCH_ARM64, CS_MODE_ARM)
    decoded = list(md.disasm(raw, SEC_VA))
    assert len(decoded) == len(a.words), f'Capstone failed to decode all veneer insns: {len(decoded)}/{len(a.words)}'
    by_addr = {v: k for k, v in a.labels.items()}
    print('=== Disassembled & Verified .q2q Veneers (RVA 0x71000) ===')
    for ins in decoded:
        if ins.address in by_addr:
            print(f'  <{by_addr[ins.address]}>:')
        print(f'    0x{ins.address:05x}: {ins.bytes.hex()}  {ins.mnemonic} {ins.op_str}')
        assert ins.mnemonic != 'udf', f'Invalid UDF at {ins.address:#x}'
        if ins.mnemonic == 'adrp':
            assert ins.op_str.endswith('#0'), f'ADRP did not resolve to imgBase #0: {ins.op_str}'

    h_decoded = list(md.disasm(helper_raw, CLEAN_DCACHE_VA))
    assert len(h_decoded) == len(h_asm.words), f'Capstone failed to decode Helper_CleanDcache: {len(h_decoded)}/{len(h_asm.words)}'
    print(f'=== Disassembled & Verified Helper_CleanDcache (RVA 0x{CLEAN_DCACHE_VA:05x}) ===')
    for ins in h_decoded:
        print(f'    0x{ins.address:05x}: {ins.bytes.hex()}  {ins.mnemonic} {ins.op_str}')
        assert ins.mnemonic != 'udf', f'Invalid UDF at {ins.address:#x}'

    for t in trampolines:
        b_ins = list(md.disasm(struct.pack('<I', t['branch_u32']), t['hook_rva']))
        assert len(b_ins) == 1 and b_ins[0].mnemonic == 'b' and b_ins[0].op_str == f'#{t["veneer_rva"]:#x}', \
            f'Bad trampoline {t}: {b_ins}'

    return raw, helper_raw, trampolines


def main():
    out_dir = ROOT / 'build/q2q-isp580'
    out_dir.mkdir(parents=True, exist_ok=True)

    text_raw, exports = build_c_payload(out_dir)
    veneer_raw, helper_raw, trampolines = assemble_veneers(exports)

    # Assemble full `.q2q` section: Page 0 = veneers (0x71000) + Helper_CleanDcache (0x71F00), Page 1+ = C .text (0x72000)
    blob = bytearray(CODE_VA - SEC_VA)
    blob[:len(veneer_raw)] = veneer_raw
    h_off = CLEAN_DCACHE_VA - SEC_VA
    blob[h_off:h_off + len(helper_raw)] = helper_raw
    blob.extend(text_raw)
    # Pad to 0x200 FileAlign
    pad = (-len(blob)) & 0x1FF
    blob.extend(b'\x00' * pad)

    bin_path = out_dir / 'q2qisp580.bin'
    bin_path.write_bytes(bytes(blob))
    h = hashlib.sha256(bytes(blob)).hexdigest()

    meta = {
        'section_name': '.q2q',
        'section_va': SEC_VA,
        'code_va': CODE_VA,
        'virtual_size': (CODE_VA - SEC_VA) + len(text_raw),
        'raw_size': len(blob),
        'bin_sha256': h,
        'c_exports': exports,
        'trampolines': trampolines,
    }
    (out_dir / 'trampolines.json').write_text(json.dumps(meta, indent=2), encoding='utf-8')
    print(f'ISP580_BUILT {bin_path} ({len(blob)} B raw, vsize=0x{meta["virtual_size"]:x}, sha={h[:16]}, {len(trampolines)} trampolines)')


if __name__ == '__main__':
    main()
