#!/usr/bin/env python3
"""Patch SM8350 (qcom,lahaina-camcc-v2) camera clock/GDSC/PLL/QoS entries in qcpep8350.sys.

The reference Lahaina PEP binary ships with SC8280XP cam_cc register offsets (GDSCs,
PLL5/PLL6 bases, branch CBCR/BCRs, RCG CMD_RCGRs, and mux entries) and QoS policy
entries that target unclocked MMSS_NOC / GEM_NOC ports on SM8350. This script applies
the verified SM8350 .data table corrections, clears the Authenticode signature and PE
checksum, and writes an unsigned ARM64 driver ready to be re-signed (and PE-checksummed,
required for boot-start drivers loaded by winload).

Usage: python make_pep_camcc.py <input-qcpep8350.sys> <output.sys>
"""
import hashlib
import struct
import sys

QWORD_PATCHES = [
    # 1. GDSCs (SM8350 lahaina-camcc-v2)
    (0x1e1930, 'cam_cc_titan_top_gdsc', 0x10, 0x0ad0c1bc, 0x0ad0c120),
    (0x1e17b0, 'cam_cc_ife_2_gdsc',     0x10, 0x0ad0f004, 0x0ad0b070),

    # 2. PLL bases (cam_cc_pll5 -> 0x0ad05000; SC8280XP pll7 -> SM8350 cam_cc_pll6 0x0ad06000)
    (0x1e0ae0, 'cam_cc_pll5',           0x28, 0x0ad10000, 0x0ad05000),
    (0x1dce90, 'cam_cc_pll7',           0x28, 0x0ad12000, 0x0ad06000),

    # 3. Branch CBCR (+0x18) & BCR (+0x20) records (BCR=0 where SM8350 has no BCR)
    (0x1d5f28, 'gcc_camera_xo_clk',        0x18, 0x00126020, 0x00126018),
    (0x1c7388, 'cam_cc_camnoc_axi_clk',    0x18, 0x0ad0c18c, 0x0ad0c0f0),
    (0x1c7388, 'cam_cc_camnoc_axi_clk',    0x20, 0x0ad0c16c, 0x00000000),
    (0x1c9610, 'cam_cc_camnoc_dcd_xo_clk', 0x18, 0x0ad0c194, 0x0ad0c0f8),
    (0x1c9610, 'cam_cc_camnoc_dcd_xo_clk', 0x20, 0x0ad0c16c, 0x00000000),
    (0x1c9408, 'cam_cc_cpas_ahb_clk',      0x18, 0x0ad0c168, 0x0ad0c0d0),
    (0x1c9408, 'cam_cc_cpas_ahb_clk',      0x20, 0x0ad0c164, 0x00000000),
    (0x1c7660, 'cam_cc_cci_0_clk',         0x18, 0x0ad0c120, 0x0ad0c0b0),
    (0x1c7660, 'cam_cc_cci_0_clk',         0x20, 0x0ad0c104, 0x00000000),
    (0x1c76c8, 'cam_cc_cci_1_clk',         0x18, 0x0ad0c13c, 0x0ad0c0cc),
    (0x1c76c8, 'cam_cc_cci_1_clk',         0x20, 0x0ad0c104, 0x00000000),
    (0x1c9678, 'cam_cc_gdsc_clk',          0x18, 0x0ad0c1e4, 0x0ad0c148),
    (0x1c93a0, 'cam_cc_core_ahb_clk',      0x18, 0x0ad0c1c8, 0x0ad0c12c),
    (0x1c92d0, 'cam_cc_sleep_clk',         0x18, 0x0ad0c200, 0x0ad0c164),

    # ICP & JPEG
    (0x1c8020, 'cam_cc_icp_clk',           0x18, 0x0ad0c0d0, 0x0ad0c08c),
    (0x1c8020, 'cam_cc_icp_clk',           0x20, 0x0ad0c0b4, 0x0ad0c070),
    (0x1c9470, 'cam_cc_icp_ahb_clk',       0x18, 0x0ad0c0d8, 0x0ad0c094),
    (0x1c9470, 'cam_cc_icp_ahb_clk',       0x20, 0x0ad0c0b4, 0x0ad0c070),
    (0x1c8d88, 'cam_cc_jpeg_clk',          0x18, 0x0ad0c0a4, 0x0ad0c060),
    (0x1c8d88, 'cam_cc_jpeg_clk',          0x20, 0x0ad0c088, 0x00000000),

    # CSIPHY 0..3 & CSI0..3 phytimer
    (0x1c7800, 'cam_cc_csiphy0_clk',       0x18, 0x0ad06020, 0x0ad0e0c4),
    (0x1c7800, 'cam_cc_csiphy0_clk',       0x20, 0x0ad06000, 0x00000000),
    (0x1c7868, 'cam_cc_csiphy1_clk',       0x18, 0x0ad06044, 0x0ad0e0e4),
    (0x1c7868, 'cam_cc_csiphy1_clk',       0x20, 0x0ad06024, 0x00000000),
    (0x1c78d0, 'cam_cc_csiphy2_clk',       0x18, 0x0ad06068, 0x0ad0e104),
    (0x1c78d0, 'cam_cc_csiphy2_clk',       0x20, 0x0ad06048, 0x00000000),
    (0x1c7938, 'cam_cc_csiphy3_clk',       0x18, 0x0ad06090, 0x0ad0e128),
    (0x1c7938, 'cam_cc_csiphy3_clk',       0x20, 0x0ad06070, 0x00000000),
    (0x1c7ce0, 'cam_cc_csi0phytimer_clk',  0x18, 0x0ad0601c, 0x0ad0e0c0),
    (0x1c7ce0, 'cam_cc_csi0phytimer_clk',  0x20, 0x0ad06000, 0x00000000),
    (0x1c7d48, 'cam_cc_csi1phytimer_clk',  0x18, 0x0ad06040, 0x0ad0e0e0),
    (0x1c7d48, 'cam_cc_csi1phytimer_clk',  0x20, 0x0ad06024, 0x00000000),
    (0x1c7db0, 'cam_cc_csi2phytimer_clk',  0x18, 0x0ad06064, 0x0ad0e100),
    (0x1c7db0, 'cam_cc_csi2phytimer_clk',  0x20, 0x0ad06048, 0x00000000),
    (0x1c7e18, 'cam_cc_csi3phytimer_clk',  0x18, 0x0ad0608c, 0x0ad0e124),
    (0x1c7e18, 'cam_cc_csi3phytimer_clk',  0x20, 0x0ad06070, 0x00000000),

    # MCLK 0..5
    (0x1c8ec0, 'cam_cc_mclk0_clk',         0x18, 0x0ad0501c, 0x0ad0e018),
    (0x1c8ec0, 'cam_cc_mclk0_clk',         0x20, 0x0ad05000, 0x00000000),
    (0x1c8f28, 'cam_cc_mclk1_clk',         0x18, 0x0ad0503c, 0x0ad0e034),
    (0x1c8f28, 'cam_cc_mclk1_clk',         0x20, 0x0ad05020, 0x00000000),
    (0x1c8f90, 'cam_cc_mclk2_clk',         0x18, 0x0ad0505c, 0x0ad0e050),
    (0x1c8f90, 'cam_cc_mclk2_clk',         0x20, 0x0ad05040, 0x00000000),
    (0x1c8ff8, 'cam_cc_mclk3_clk',         0x18, 0x0ad0507c, 0x0ad0e06c),
    (0x1c8ff8, 'cam_cc_mclk3_clk',         0x20, 0x0ad05060, 0x00000000),
    (0x1c9060, 'cam_cc_mclk4_clk',         0x18, 0x0ad0509c, 0x0ad0e088),
    (0x1c9060, 'cam_cc_mclk4_clk',         0x20, 0x0ad05080, 0x00000000),
    (0x1c90c8, 'cam_cc_mclk5_clk',         0x18, 0x0ad050bc, 0x0ad0e0a4),
    (0x1c90c8, 'cam_cc_mclk5_clk',         0x20, 0x0ad050a0, 0x00000000),

    # IFE 0, 1, 2 & IFE_LITE_0
    (0x1c73f0, 'cam_cc_ife_0_axi_clk',          0x18, 0x0ad0a080, 0x0ad0a084),
    (0x1c79a0, 'cam_cc_ife_0_cphy_rx_clk',      0x18, 0x0ad0a07c, 0x0ad0a080),
    (0x1c80f0, 'cam_cc_ife_0_dsp_clk',          0x18, 0x0ad0a038, 0x0ad0a03c),
    (0x1c81c0, 'cam_cc_ife_0_csid_clk',         0x18, 0x0ad0a054, 0x0ad0a058),
    (0x1c7458, 'cam_cc_ife_1_axi_clk',          0x18, 0x0ad0b068, 0x0ad0b064),
    (0x1c7a08, 'cam_cc_ife_1_cphy_rx_clk',      0x18, 0x0ad0b064, 0x0ad0b060),
    (0x1c82f8, 'cam_cc_ife_1_dsp_clk',          0x18, 0x0ad0b038, 0x0ad0b03c),
    (0x1c83c8, 'cam_cc_ife_1_csid_clk',         0x18, 0x0ad0b054, 0x0ad0b058),
    (0x1c74c0, 'cam_cc_ife_2_axi_clk',          0x18, 0x0ad0f068, 0x0ad0b0cc),
    (0x1c74c0, 'cam_cc_ife_2_axi_clk',          0x20, 0x0ad0f000, 0x0ad0b06c),
    (0x1c7a70, 'cam_cc_ife_2_cphy_rx_clk',      0x18, 0x0ad0f064, 0x0ad0b0c8),
    (0x1c7a70, 'cam_cc_ife_2_cphy_rx_clk',      0x20, 0x0ad0f000, 0x0ad0b06c),
    (0x1c8498, 'cam_cc_ife_2_clk',              0x18, 0x0ad0f028, 0x0ad0b094),
    (0x1c8498, 'cam_cc_ife_2_clk',              0x20, 0x0ad0f000, 0x0ad0b06c),
    (0x1c85d0, 'cam_cc_ife_2_csid_clk',         0x18, 0x0ad0f054, 0x0ad0b0c0),
    (0x1c85d0, 'cam_cc_ife_2_csid_clk',         0x20, 0x0ad0f000, 0x0ad0b06c),
    (0x1c88a8, 'cam_cc_ife_lite_0_clk',         0x18, 0x0ad0c01c, 0x0ad0c018),
    (0x1c88a8, 'cam_cc_ife_lite_0_clk',         0x20, 0x0ad0c000, 0x00000000),
    (0x1c8910, 'cam_cc_ife_lite_0_csid_clk',    0x18, 0x0ad0c038, 0x0ad0c034),
    (0x1c8910, 'cam_cc_ife_lite_0_csid_clk',    0x20, 0x0ad0c000, 0x00000000),
    (0x1c7b40, 'cam_cc_ife_lite_0_cphy_rx_clk', 0x18, 0x0ad0c040, 0x0ad0c03c),
    (0x1c7b40, 'cam_cc_ife_lite_0_cphy_rx_clk', 0x20, 0x0ad0c000, 0x00000000),

    # 4. RCG Domain CMD_RCGR (+0x30) records
    (0x1dab50, 'cam_cc_camnoc_axi_clk_src',      0x30, 0x0ad0c170, 0x0ad0c0d4),
    (0x1e15f0, 'cam_cc_cci_0_clk_src',           0x30, 0x0ad0c108, 0x0ad0c098),
    (0x1c5bb0, 'cam_cc_cci_1_clk_src',           0x30, 0x0ad0c124, 0x0ad0c0b4),
    (0x1e3e20, 'cam_cc_cphy_rx_clk_src',         0x30, 0x0ad0a064, 0x0ad0a068),
    (0x1e4030, 'cam_cc_csi0phytimer_clk_src',    0x30, 0x0ad06004, 0x0ad0e0a8),
    (0x1e4130, 'cam_cc_csi1phytimer_clk_src',    0x30, 0x0ad06028, 0x0ad0e0c8),
    (0x1e3110, 'cam_cc_csi2phytimer_clk_src',    0x30, 0x0ad0604c, 0x0ad0e0e8),
    (0x1d7840, 'cam_cc_csi3phytimer_clk_src',    0x30, 0x0ad06074, 0x0ad0e10c),
    (0x1e08c0, 'cam_cc_icp_clk_src',             0x30, 0x0ad0c0b8, 0x0ad0c074),
    (0x1e3810, 'cam_cc_ife_0_csid_clk_src',      0x30, 0x0ad0a03c, 0x0ad0a040),
    (0x1c63c0, 'cam_cc_ife_1_csid_clk_src',      0x30, 0x0ad0b03c, 0x0ad0b040),
    (0x1e06c0, 'cam_cc_ife_2_clk_src',           0x30, 0x0ad0f010, 0x0ad0b07c),
    (0x1d94a0, 'cam_cc_ife_2_csid_clk_src',      0x30, 0x0ad0f03c, 0x0ad0b0a8),
    (0x1e3890, 'cam_cc_ife_lite_0_clk_src',      0x30, 0x0ad0c004, 0x0ad0c000),
    (0x1c6a10, 'cam_cc_ife_lite_0_csid_clk_src', 0x30, 0x0ad0c020, 0x0ad0c01c),
    (0x1e01e0, 'cam_cc_jpeg_clk_src',            0x30, 0x0ad0c08c, 0x0ad0c048),
    (0x1db1c0, 'cam_cc_mclk0_clk_src',           0x30, 0x0ad05004, 0x0ad0e000),
    (0x1db3e0, 'cam_cc_mclk1_clk_src',           0x30, 0x0ad05024, 0x0ad0e01c),
    (0x1e12c0, 'cam_cc_mclk2_clk_src',           0x30, 0x0ad05044, 0x0ad0e038),
    (0x1dc750, 'cam_cc_mclk3_clk_src',           0x30, 0x0ad05064, 0x0ad0e054),
    (0x1c5b10, 'cam_cc_mclk4_clk_src',           0x30, 0x0ad05084, 0x0ad0e070),
    (0x1db070, 'cam_cc_mclk5_clk_src',           0x30, 0x0ad050a4, 0x0ad0e08c),
    (0x1df950, 'cam_cc_sleep_clk_src',           0x30, 0x0ad0c1e8, 0x0ad0c14c),
    (0x1e2e10, 'cam_cc_xo_clk_src',              0x30, 0x0ad0c1cc, 0x0ad0c130),
]

RAW_PATCHES = [
    (0x1db978, '<I', 320000000, 300000000, 'camnoc_axi[3] freq 320M->300M'),
    (0x1db980, '<Q', 0x1401dce90, 0x1401da970, 'camnoc_axi[3] src pll7->pll0'),
    (0x1db988, '<I', 0x204, 0x402, 'camnoc_axi[3] mux4->mux2(pll0_even) 2div=4'),
    (0x1dd100, '<Q', 0x1401dce90, 0x1401da970, 'cam_cc_slow_ahb_clk_src[1] pll7->pll0'),
    (0x1dd108, '<I', 0x00000c05, 0x00000f02, 'cam_cc_slow_ahb_clk_src[1] mux5/div6->mux2/div7.5'),
    (0x1dd930, '<I', 320000000, 300000000, 'cam_cc_ife_lite_0_clk_src[0] freq 320M->300M'),
    (0x1dd938, '<Q', 0x1401dce90, 0x1401da970, 'cam_cc_ife_lite_0_clk_src[0] src pll7->pll0'),
    (0x1dd940, '<I', 0x00000204, 0x00000402, 'cam_cc_ife_lite_0_clk_src[0] mux4->mux2 2div=4'),
    (0x1db798, '<I', 760000000, 600000000, 'cam_cc_bps_clk_src[5] freq 760M->600M'),
    (0x1db7a0, '<Q', 0x1401d7fa0, 0x1401da970, 'cam_cc_bps_clk_src[5] src pll3->pll0'),
    (0x1db7a8, '<I', 0x00000206, 0x00000401, 'cam_cc_bps_clk_src[5] mux6->mux1(pll0_main) 2div=4'),
    (0x1c67db, '<B', 0, 1, 'qnm_camnoc_hf qos_policy.initialized=1'),
    (0x1db10b, '<B', 0, 1, 'qxm_camnoc_icp qos_policy.initialized=1'),
    (0x1dd24b, '<B', 0, 1, 'qxm_camnoc_sf qos_policy.initialized=1'),
    (0x1d76bb, '<B', 0, 1, 'qnm_mnoc_hf qos_policy.initialized=1'),
    (0x1dcc9b, '<B', 0, 1, 'qnm_mnoc_sf qos_policy.initialized=1'),
    (0x1d05d8, '<I', 0, 0x100, 'gcc_camera_ahb_clk DO_NOT_DISABLE'),
    (0x1d5f38, '<I', 0, 0x100, 'gcc_camera_xo_clk DO_NOT_DISABLE'),
    (0x1c9688, '<I', 0, 0x100, 'cam_cc_gdsc_clk DO_NOT_DISABLE'),
]


def parse_pe(raw):
    pe = struct.unpack_from('<I', raw, 0x3c)[0]
    if raw[:2] != b'MZ' or raw[pe:pe + 4] != b'PE\0\0' or struct.unpack_from('<H', raw, pe + 4)[0] != 0xaa64:
        raise ValueError('Not an ARM64 PE image')
    count = struct.unpack_from('<H', raw, pe + 6)[0]
    opt = struct.unpack_from('<H', raw, pe + 20)[0]
    base = struct.unpack_from('<Q', raw, pe + 24 + 24)[0]
    secs = []
    for i in range(count):
        off = pe + 24 + opt + i * 40
        name = raw[off:off + 8].rstrip(b'\0').decode('ascii', 'replace')
        vsize, va, rsize, roff = struct.unpack_from('<IIII', raw, off + 8)
        secs.append((name, va, rsize, roff))
    return pe, base, secs


def rva_off(secs, rva):
    for name, va, rsize, roff in secs:
        if va <= rva < va + rsize:
            return name, roff + (rva - va)
    raise ValueError(f'RVA {rva:#x} outside file-backed sections')


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    raw = open(sys.argv[1], 'rb').read()
    pe, base, secs = parse_pe(raw)
    cert_va, cert_sz = struct.unpack_from('<II', raw, pe + 24 + 144)
    out = bytearray(raw[:cert_va] if cert_sz else raw)
    out[pe + 24 + 64:pe + 24 + 68] = bytes(4)
    out[pe + 24 + 144:pe + 24 + 152] = bytes(8)

    for rec_rva, expected_name, field_off, old, new in QWORD_PATCHES:
        sec, noff = rva_off(secs, rec_rva)
        if sec != '.data':
            sys.exit(f'{expected_name} at {rec_rva:#x} not in .data')
        name_va = struct.unpack_from('<Q', raw, noff)[0]
        _, soff = rva_off(secs, name_va - base)
        if raw[soff:soff + len(expected_name) + 1] != expected_name.encode() + b'\0':
            sys.exit(f'Name mismatch at {rec_rva:#x}: expected {expected_name}')
        csec, coff = rva_off(secs, rec_rva + field_off)
        cur = struct.unpack_from('<Q', out, coff)[0]
        if csec != '.data' or cur != old:
            sys.exit(f'Mismatch at {rec_rva + field_off:#x} ({expected_name}+{field_off:#x}): got {cur:#x}, want {old:#x}')
        struct.pack_into('<Q', out, coff, new)

    for rva, fmt, old, new, desc in RAW_PATCHES:
        csec, coff = rva_off(secs, rva)
        cur = struct.unpack_from(fmt, out, coff)[0]
        if csec != '.data' or cur != old:
            sys.exit(f'Mismatch at {rva:#x} ({desc}): got {cur:#x}, want {old:#x}')
        struct.pack_into(fmt, out, coff, new)

    open(sys.argv[2], 'wb').write(out)
    print(f'Wrote {sys.argv[2]} ({len(QWORD_PATCHES) + len(RAW_PATCHES)} patches) sha256={hashlib.sha256(out).hexdigest()}')


if __name__ == '__main__':
    main()
