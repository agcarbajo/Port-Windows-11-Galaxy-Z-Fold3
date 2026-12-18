"""Convert all 7 Samsung Galaxy Z Fold3 (SM-F926B / q2q) vendor sensormodules
from Parameter Parser V2.0.0 (1910091319) to Windows QTI SM8350 (1909111339) schema.

Outputs verified binaries into build/q2q-cam-sensormodules/:
  - com.qti.sensormodule.q2q_0_sony_imx555.bin   (Rear Main,  slot 0, CSIPHY0, I2C 0)
  - com.qti.sensormodule.q2q_1_sony_imx471.bin   (Cover Front,slot 1, CSIPHY5, I2C 1)
  - com.qti.sensormodule.q2q_2_lsi_s5k2la.bin    (Rear UW A,  slot 4, CSIPHY4, I2C 2)
  - com.qti.sensormodule.q2q_2_sony_imx258.bin   (Rear UW B,  slot 4, CSIPHY4, I2C 2)
  - com.qti.sensormodule.q2q_3_lsi_s5k3m5.bin    (Rear Tele A,slot 3, CSIPHY2, I2C 4)
  - com.qti.sensormodule.q2q_3_hynix_hi1337.bin  (Rear Tele B,slot 3, CSIPHY2, I2C 4)
  - com.qti.sensormodule.q2q_11_sony_imx374.bin  (Inner UDC,  slot 2, CSIPHY3, I2C 5)
"""
from __future__ import annotations
from pathlib import Path
import hashlib
import struct

ROOT = Path(__file__).resolve().parents[1]
VENDOR_DIR = ROOT / 'build/q2q-cam-vendor'
QTI_REF_DIR = ROOT / 'src/windows_oem_samsung_q2q/Extensions/Camera'
OUT_DIR = ROOT / 'build/q2q-cam-sensormodules'

QTI_HEADER_TAG = b'QTI Chromatix Header'
QTI_PARSER_STR = b'Parameter Parser V2.0.0 (1909111339)'
TRAILER_BYTES = b'\x00' * 24 + struct.pack('<II', 0xFFFFFFFF, 0)

# Mapping: (vendor_filename, output_filename, pcfg_camera_id, csiphy_idx, module_name_str)
FOLD3_SENSORS = [
    ('com.samsung.sensormodule.0_sony_imx555.bin',    'com.qti.sensormodule.q2q_0_sony_imx555.bin',   0, 0, 'q2q_rear_imx555'),
    ('com.samsung.sensormodule.12_sony_imx471_full.bin','com.qti.sensormodule.q2q_1_sony_imx471.bin', 1, 5, 'q2q_front_imx471'),
    ('com.samsung.sensormodule.2_lsi_s5k2la.bin',     'com.qti.sensormodule.q2q_2_lsi_s5k2la.bin',    4, 4, 'q2q_uw_s5k2la'),
    ('com.samsung.sensormodule.2_sony_imx258.bin',    'com.qti.sensormodule.q2q_2_sony_imx258.bin',   4, 4, 'q2q_uw_imx258'),
    ('com.samsung.sensormodule.3_lsi_s5k3m5_DV2.bin', 'com.qti.sensormodule.q2q_3_lsi_s5k3m5.bin',    3, 2, 'q2q_tele_s5k3m5'),
    ('com.samsung.sensormodule.3_hynix_hi1337_DV2.bin','com.qti.sensormodule.q2q_3_hynix_hi1337.bin', 3, 2, 'q2q_tele_hi1337'),
    ('com.samsung.sensormodule.11_sony_imx374.bin',   'com.qti.sensormodule.q2q_11_sony_imx374.bin',  2, 3, 'q2q_udc_imx374'),
]


def parse_pp2(path: Path):
    b = path.read_bytes()
    assert b[:20] == QTI_HEADER_TAG, f'Bad magic in {path}'
    total_sz = struct.unpack_from('<I', b, 0x1C)[0]
    assert total_sz == len(b), f'Size mismatch {total_sz} != {len(b)}'
    sec_off, sec_cnt = struct.unpack_from('<II', b, 0x98)
    assert sec_off == 0xA0 and sec_cnt == 3
    secs = {}
    for i in range(sec_cnt):
        sid, off, sz = struct.unpack_from('<QQQ', b, sec_off + i * 24)
        secs[sid] = (off, sz)
    s0_off, s0_sz = secs[0]
    s1_off, s1_sz = secs[1]
    assert s0_sz % 0x48 == 0
    ents = {}
    for i in range(s0_sz // 0x48):
        eo = s0_off + i * 0x48
        eid = struct.unpack_from('<Q', b, eo)[0]
        name = b[eo + 8:eo + 40].split(b'\x00', 1)[0].decode('ascii')
        f1, f2, doff, dsz = struct.unpack_from('<QQQQ', b, eo + 40)
        payload = b[s1_off + doff:s1_off + doff + dsz]
        ents[eid] = {'eid': eid, 'name': name, 'f1': f1, 'f2': f2, 'off': doff, 'sz': dsz, 'data': payload}
    return b, secs, ents


class PP2Builder:
    def __init__(self):
        # entries list of dicts: {eid, name, f1, f2, data}
        self.entries = []

    def alloc(self, name: str, data: bytes, f1: int = 0, f2: int = 0xFFFFFFFF) -> int:
        eid = len(self.entries) + 1
        assert len(name.encode('ascii')) < 32, f'Entry name too long: {name}'
        assert len(data) % 8 == 0, f'Payload for {name} must be 8-byte aligned (got {len(data)})'
        self.entries.append({'eid': eid, 'name': name, 'f1': f1, 'f2': f2, 'data': bytearray(data)})
        return eid

    def set_data(self, eid: int, data: bytes):
        assert len(data) % 8 == 0
        self.entries[eid - 1]['data'] = bytearray(data)

    def add_empty(self, name: str) -> int:
        return self.alloc(name, b'')

    def add_raw(self, name: str, raw: bytes) -> int:
        if len(raw) % 8 != 0:
            raw = raw + b'\x00' * (8 - (len(raw) % 8))
        return self.alloc(name, raw)

    def add_cstr_entry(self, name: str, text: str) -> tuple[int, int]:
        raw = text.encode('ascii') + b'\x00'
        ln = len(raw)
        return ln, self.add_raw(name, raw)

    def add_str_wrapper(self, name: str, text: str | None) -> tuple[int, int]:
        if not text:
            return 0, self.add_empty(name)
        eid = self.alloc(name, b'\x00' * 0x10)
        ln, child = self.add_cstr_entry('[0]', text)
        self.set_data(eid, struct.pack('<QQ', ln, child))
        return 1, eid

    def serialize(self) -> bytes:
        n = len(self.entries)
        s0_off = 0xE8
        s0_sz = n * 0x48
        s1_off = s0_off + s0_sz
        # Compute data offsets
        cur = 0
        s0_buf = bytearray(s0_sz)
        s1_parts = []
        for idx, e in enumerate(self.entries):
            d = bytes(e['data'])
            dsz = len(d)
            doff = cur
            cur += dsz
            s1_parts.append(d)
            eo = idx * 0x48
            struct.pack_into('<Q', s0_buf, eo, e['eid'])
            nb = e['name'].encode('ascii')
            s0_buf[eo + 8:eo + 8 + len(nb)] = nb
            struct.pack_into('<QQQQ', s0_buf, eo + 40, e['f1'], e['f2'], doff, dsz)
        s1_buf = b''.join(s1_parts)
        s1_sz = len(s1_buf)
        s2_off = s1_off + s1_sz
        s2_sz = len(TRAILER_BYTES)
        total = s2_off + s2_sz

        hdr = bytearray(0xE8)
        hdr[0:len(QTI_HEADER_TAG)] = QTI_HEADER_TAG
        struct.pack_into('<III', hdr, 0x1C, total, 2, 0)
        hdr[0x28:0x28 + len(QTI_PARSER_STR)] = QTI_PARSER_STR
        struct.pack_into('<II', hdr, 0x98, 0xA0, 3)
        struct.pack_into('<QQQ', hdr, 0xA0, 0, s0_off, s0_sz)
        struct.pack_into('<QQQ', hdr, 0xB8, 1, s1_off, s1_sz)
        struct.pack_into('<QQQ', hdr, 0xD0, 2, s2_off, s2_sz)
        return bytes(hdr) + bytes(s0_buf) + s1_buf + TRAILER_BYTES


def u64(buf: bytes, off: int) -> int:
    return struct.unpack_from('<Q', buf, off)[0]


def copy_leaf(builder: PP2Builder, src_ents: dict, src_eid: int, expected_name: str | None = None) -> int:
    e = src_ents[src_eid]
    nm = expected_name or e['name']
    return builder.add_raw(nm, e['data'])


def convert_reg_setting_array(builder: PP2Builder, src_ents: dict, count: int, src_eid: int) -> tuple[int, int]:
    """Each regSetting element is 0x50 bytes (identical in SAM 1910091319 and QTI 1909111339):
      +0x00: slaveAddrCount, +0x08: slaveAddrEid
      +0x10: registerAddr (u64)
      +0x18: registerDataCount, +0x20: registerDataEid
      +0x28: regAddrType (u64)
      +0x30: regDataType (u64)
      +0x38: operation (u64)
      +0x40: delayUsCount, +0x48: delayUsEid
    """
    if count == 0:
        return 0, builder.add_empty('regSetting')
    src = src_ents[src_eid]['data']
    assert len(src) == count * 0x50, f'regSetting sz {len(src):#x} != {count}*0x50'
    out_eid = builder.alloc('regSetting', b'\x00' * (count * 0x50))
    out = bytearray(count * 0x50)
    for i in range(count):
        base = i * 0x50
        sa_cnt, sa_eid = u64(src, base + 0x00), u64(src, base + 0x08)
        raddr = u64(src, base + 0x10)
        rd_cnt, rd_eid = u64(src, base + 0x18), u64(src, base + 0x20)
        atype = u64(src, base + 0x28)
        dtype = u64(src, base + 0x30)
        op = u64(src, base + 0x38)
        dl_cnt, dl_eid = u64(src, base + 0x40), u64(src, base + 0x48)

        new_sa = copy_leaf(builder, src_ents, sa_eid, 'slaveAddr')
        new_rd = copy_leaf(builder, src_ents, rd_eid, 'registerData')
        new_dl = copy_leaf(builder, src_ents, dl_eid, 'delayUs')
        struct.pack_into('<10Q', out, base,
                         sa_cnt, new_sa, raddr, rd_cnt, new_rd,
                         atype, dtype, op, dl_cnt, new_dl)
    builder.set_data(out_eid, bytes(out))
    return count, out_eid


def convert_power_setting(builder: PP2Builder, src_ents: dict, count: int, src_eid: int, is_up: bool) -> tuple[int, int]:
    """Normalize Fold3 powerSetting entries to clean QTI enum values (MCLK 24MHz + RESET/VREG),
    because q2qcamflt.sys drives Fold3 s2mpb02 rails & resets directly on CAMP_I2C_INIT/DEINIT.
    """
    mclk_hz = 24000000
    if count > 0:
        src = src_ents[src_eid]['data']
        for i in range(count):
            ctype = u64(src, i * 0x18)
            cval = u64(src, i * 0x18 + 8)
            if ctype == 0 and cval >= 6000000:
                mclk_hz = cval
                break
    # QTI standard 5-step sequence matching semco_s5k3m5 (types: 1=VANA, 3=VIO, 2=VDIG, 8=RESET, 0=MCLK)
    if is_up:
        steps = [
            (1, 1, 0),
            (3, 1, 0),
            (2, 1, 2),
            (0, mclk_hz, 2),
            (8, 1, 5),
        ]
    else:
        steps = [
            (8, 0, 2),
            (0, 0, 1),
            (2, 0, 1),
            (3, 0, 0),
            (1, 0, 0),
        ]
    buf = b''.join(struct.pack('<QQQ', a, b, c) for a, b, c in steps)
    return len(steps), builder.alloc('powerSetting', buf)


def convert_zzhdr_array(builder: PP2Builder, src_ents: dict, count: int, src_eid: int) -> tuple[int, int]:
    if count == 0:
        return 0, builder.add_empty('ZZHDRInfo')
    src = src_ents[src_eid]['data']
    assert len(src) == count * 0x20
    out_eid = builder.alloc('ZZHDRInfo', b'\x00' * (count * 0x20))
    out = bytearray(count * 0x20)
    for i in range(count):
        base = i * 0x20
        c1, e1 = u64(src, base + 0x00), u64(src, base + 0x08)
        c2, e2 = u64(src, base + 0x10), u64(src, base + 0x18)
        ne1 = copy_leaf(builder, src_ents, e1, 'ZZHDRPattern')
        ne2 = copy_leaf(builder, src_ents, e2, 'ZZHDRFirstExposure')
        struct.pack_into('<4Q', out, base, c1, ne1, c2, ne2)
    builder.set_data(out_eid, bytes(out))
    return count, out_eid


def convert_resolution_data(builder: PP2Builder, src_ents: dict, count: int, src_eid: int) -> tuple[int, int]:
    """SAM resolutionData elem = 0x178 B -> QTI resolutionData elem = 0x130 B."""
    if count == 0:
        return 0, builder.add_empty('resolutionData')
    src = src_ents[src_eid]['data']
    assert len(src) == count * 0x178, f'SAM resolutionData sz {len(src):#x} != {count}*0x178'
    out_eid = builder.alloc('resolutionData', b'\x00' * (count * 0x130))
    out = bytearray(count * 0x130)
    for i in range(count):
        sb = i * 0x178
        db = i * 0x130
        # +0x000: scalar (streamMode)
        struct.pack_into('<Q', out, db + 0x000, u64(src, sb + 0x000))
        # +0x008, +0x010: streamConfiguration (0x40 B per elem, pure scalars!)
        sc_cnt, sc_eid = u64(src, sb + 0x008), u64(src, sb + 0x010)
        new_sc = copy_leaf(builder, src_ents, sc_eid, 'streamConfiguration')
        struct.pack_into('<QQ', out, db + 0x008, sc_cnt, new_sc)
        # +0x018..+0x058 (9 scalars = 0x48 bytes, identical)
        out[db + 0x018:db + 0x060] = src[sb + 0x018:sb + 0x060]
        # +0x060, +0x068: downScaleFactor
        ds_cnt, ds_eid = u64(src, sb + 0x060), u64(src, sb + 0x068)
        struct.pack_into('<QQ', out, db + 0x060, ds_cnt, copy_leaf(builder, src_ents, ds_eid, 'downScaleFactor'))
        # +0x070, +0x078: 2 scalars
        out[db + 0x070:db + 0x080] = src[sb + 0x070:sb + 0x080]
        # +0x080, +0x088: integrationInfo (0x18 B scalars if present)
        ii_cnt, ii_eid = u64(src, sb + 0x080), u64(src, sb + 0x088)
        struct.pack_into('<QQ', out, db + 0x080, ii_cnt, copy_leaf(builder, src_ents, ii_eid, 'integrationInfo'))
        # +0x090, +0x098: regSetting array
        rs_cnt, rs_eid = u64(src, sb + 0x090), u64(src, sb + 0x098)
        nrc, nre = convert_reg_setting_array(builder, src_ents, rs_cnt, rs_eid)
        struct.pack_into('<QQ', out, db + 0x090, nrc, nre)
        # +0x0a0..+0x0b8: 4 scalars (identical)
        out[db + 0x0a0:db + 0x0c0] = src[sb + 0x0a0:sb + 0x0c0]
        # Drop SAM +0x0c0..+0x0e8 (exposureInfo, frameOffsetInfo, HDRExposureType)
        # +0x0c0, +0x0c8 <- SAM +0x0f0, +0x0f8: ZZHDRInfo
        zz_cnt, zz_eid = u64(src, sb + 0x0f0), u64(src, sb + 0x0f8)
        nzc, nze = convert_zzhdr_array(builder, src_ents, zz_cnt, zz_eid)
        struct.pack_into('<QQ', out, db + 0x0c0, nzc, nze)
        # +0x0d0, +0x0d8 <- SAM +0x100, +0x108: HDR3ExposureInfo (always 0 in Fold3; empty leaf)
        h3_cnt, h3_eid = u64(src, sb + 0x100), u64(src, sb + 0x108)
        assert h3_cnt == 0, f'Unexpected HDR3ExposureInfo count={h3_cnt}'
        struct.pack_into('<QQ', out, db + 0x0d0, 0, builder.add_empty('HDR3ExposureInfo'))
        # +0x0e0, +0x0e8 <- SAM +0x110, +0x118: RemosaicTypeInfo
        rm_cnt, rm_eid = u64(src, sb + 0x110), u64(src, sb + 0x118)
        struct.pack_into('<QQ', out, db + 0x0e0, rm_cnt, copy_leaf(builder, src_ents, rm_eid, 'RemosaicTypeInfo'))
        # +0x0f0, +0x0f8 <- SAM +0x120, +0x128: capability
        cp_cnt, cp_eid = u64(src, sb + 0x120), u64(src, sb + 0x128)
        struct.pack_into('<QQ', out, db + 0x0f0, cp_cnt, copy_leaf(builder, src_ents, cp_eid, 'capability'))
        # +0x100, +0x108 <- SAM +0x130, +0x138: ADCReadoutTime
        ad_cnt, ad_eid = u64(src, sb + 0x130), u64(src, sb + 0x138)
        struct.pack_into('<QQ', out, db + 0x100, ad_cnt, copy_leaf(builder, src_ents, ad_eid, 'ADCReadoutTime'))
        # Drop SAM +0x140 (extra scalar pad)
        # +0x110, +0x118 <- SAM +0x148, +0x150: mipiFlags
        mf_cnt, mf_eid = u64(src, sb + 0x148), u64(src, sb + 0x150)
        struct.pack_into('<QQ', out, db + 0x110, mf_cnt, copy_leaf(builder, src_ents, mf_eid, 'mipiFlags'))
        # +0x120, +0x128 <- SAM +0x158, +0x160: maxAnalogGain
        mg_cnt, mg_eid = u64(src, sb + 0x158), u64(src, sb + 0x160)
        struct.pack_into('<QQ', out, db + 0x120, mg_cnt, copy_leaf(builder, src_ents, mg_eid, 'maxAnalogGain'))
        # Drop SAM +0x168, +0x170 (modeName)
    builder.set_data(out_eid, bytes(out))
    return count, out_eid


def convert_resolution_info(builder: PP2Builder, src_ents: dict, count: int, src_eid: int) -> tuple[int, int]:
    """resolutionInfo elem = 0x20 B: (verCnt, verEid, resCnt, resEid)."""
    if count == 0:
        return 0, builder.add_empty('resolutionInfo')
    src = src_ents[src_eid]['data']
    assert len(src) == count * 0x20
    out_eid = builder.alloc('resolutionInfo', b'\x00' * (count * 0x20))
    out = bytearray(count * 0x20)
    for i in range(count):
        b = i * 0x20
        vc, ve = u64(src, b + 0x00), u64(src, b + 0x08)
        rc, re = u64(src, b + 0x10), u64(src, b + 0x18)
        nve = copy_leaf(builder, src_ents, ve, 'sensorVersion')
        nrc, nre = convert_resolution_data(builder, src_ents, rc, re)
        struct.pack_into('<4Q', out, b, vc, nve, nrc, nre)
    builder.set_data(out_eid, bytes(out))
    return count, out_eid


def convert_master_or_slave_settings(builder: PP2Builder, src_ents: dict, count: int, src_eid: int, name: str) -> tuple[int, int]:
    if count == 0:
        return 0, builder.add_empty(name)
    src = src_ents[src_eid]['data']
    assert len(src) == count * 0x10
    out_eid = builder.alloc(name, b'\x00' * (count * 0x10))
    out = bytearray(count * 0x10)
    for i in range(count):
        b = i * 0x10
        rc, re = u64(src, b + 0x00), u64(src, b + 0x08)
        nrc, nre = convert_reg_setting_array(builder, src_ents, rc, re)
        struct.pack_into('<QQ', out, b, nrc, nre)
    builder.set_data(out_eid, bytes(out))
    return count, out_eid


def convert_init_settings(builder: PP2Builder, src_ents: dict, count: int, src_eid: int) -> tuple[int, int]:
    if count == 0:
        return 0, builder.add_empty('initSettings')
    src = src_ents[src_eid]['data']
    assert len(src) == count * 0x18
    out_eid = builder.alloc('initSettings', b'\x00' * (count * 0x18))
    out = bytearray(count * 0x18)
    for i in range(count):
        b = i * 0x18
        ver = u64(src, b + 0x00)
        rc, re = u64(src, b + 0x08), u64(src, b + 0x10)
        nrc, nre = convert_reg_setting_array(builder, src_ents, rc, re)
        struct.pack_into('<3Q', out, b, ver, nrc, nre)
    builder.set_data(out_eid, bytes(out))
    return count, out_eid


def convert_test_pattern_data(builder: PP2Builder, src_ents: dict, count: int, src_eid: int) -> tuple[int, int]:
    if count == 0:
        return 0, builder.add_empty('testPatternData')
    src = src_ents[src_eid]['data']
    assert len(src) == count * 0x18
    out_eid = builder.alloc('testPatternData', b'\x00' * (count * 0x18))
    out = bytearray(count * 0x18)
    for i in range(count):
        b = i * 0x18
        mode = u64(src, b + 0x00)
        rc, re = u64(src, b + 0x08), u64(src, b + 0x10)
        nrc, nre = convert_reg_setting_array(builder, src_ents, rc, re)
        struct.pack_into('<3Q', out, b, mode, nrc, nre)
    builder.set_data(out_eid, bytes(out))
    return count, out_eid


def convert_delay_info(builder: PP2Builder, src_ents: dict, count: int, src_eid: int) -> tuple[int, int]:
    """delayInfo elem = 0x58 B:
      +0x00/+0x08 delayType, +0x10/+0x18 linecount, +0x20/+0x28 gain, +0x30/+0x38 frameLengthLines,
      +0x40/+0x48/+0x50 3 scalar u64s.
    """
    if count == 0:
        return 0, builder.add_empty('delayInfo')
    src = src_ents[src_eid]['data']
    assert len(src) == count * 0x58
    out_eid = builder.alloc('delayInfo', b'\x00' * (count * 0x58))
    out = bytearray(count * 0x58)
    for i in range(count):
        b = i * 0x58
        for foff, fnm in ((0x00, 'delayType'), (0x10, 'linecount'), (0x20, 'gain'), (0x30, 'frameLengthLines')):
            fc, fe = u64(src, b + foff), u64(src, b + foff + 8)
            struct.pack_into('<QQ', out, b + foff, fc, copy_leaf(builder, src_ents, fe, fnm))
        out[b + 0x40:b + 0x58] = src[b + 0x40:b + 0x58]
    builder.set_data(out_eid, bytes(out))
    return count, out_eid


def convert_one(src_path: Path, dst_path: Path, pcfg_cam_id: int, csiphy_idx: int, mod_name: str):
    _, _, src_ents = parse_pp2(src_path)
    sd_src = [e for e in src_ents.values() if e['name'] == 'sensorDriverData'][0]['data']
    cm_src = [e for e in src_ents.values() if e['name'] == 'cameraModuleData'][0]['data']
    assert len(sd_src) == 0x428 and len(cm_src) == 0x28

    b = PP2Builder()
    # Reserve top-level roots eid=1 (sensorDriverData, 0x358) & eid=2 (cameraModuleData, 0x28)
    sd_eid = b.alloc('sensorDriverData', b'\x00' * 0x358, f1=1, f2=0)
    cm_eid = b.alloc('cameraModuleData', b'\x00' * 0x28, f1=1, f2=0)

    # -------- 1. Build QTI sensorDriverData (0x358 bytes) --------
    sd = bytearray(0x358)
    # +0x000..+0x010: version (1, 0, 0)
    sd[0x000:0x018] = sd_src[0x000:0x018]
    # +0x018, +0x020: sensorName (strlen+1, eid)
    sn_cnt, sn_eid = u64(sd_src, 0x018), u64(sd_src, 0x020)
    sensor_name_str = src_ents[sn_eid]['data'].split(b'\x00', 1)[0].decode('ascii')
    struct.pack_into('<QQ', sd, 0x018, sn_cnt, copy_leaf(b, src_ents, sn_eid, 'sensorName'))
    # Drop SAM +0x028, +0x030 (moduleType)
    # +0x028..+0x050 <- SAM +0x038..+0x060 (slaveAddr, regAddrType, regDataType, sensorIdRegAddr, sensorId, sensorIdMask)
    sd[0x028:0x058] = sd_src[0x038:0x068]
    # +0x058 <- SAM +0x068 (i2cFrequencyMode: clamp >=3 to 1 = 400kHz for Windows QTI enum)
    i2c_freq = u64(sd_src, 0x068)
    struct.pack_into('<Q', sd, 0x058, 1 if i2c_freq >= 3 else i2c_freq)
    # +0x060, +0x068: powerUpSequence (normalized QTI 5-step powerSetting)
    pu_cnt, pu_eid = convert_power_setting(b, src_ents, u64(sd_src, 0x070), u64(sd_src, 0x078), True)
    struct.pack_into('<QQ', sd, 0x060, pu_cnt, pu_eid)
    # +0x070, +0x078: powerDownSequence
    pd_cnt, pd_eid = convert_power_setting(b, src_ents, u64(sd_src, 0x080), u64(sd_src, 0x088), False)
    struct.pack_into('<QQ', sd, 0x070, pd_cnt, pd_eid)
    # +0x080..+0x0a0 <- SAM +0x090..+0x0b0 (5 register addr scalars: xOut, yOut, FLL, LLPC, coarseIntgTime)
    sd[0x080:0x0a8] = sd_src[0x090:0x0b8]
    # Drop SAM +0x0b8, +0x0c0 (middleCoarseIntgTimeAddr)
    # +0x0a8, +0x0b0 <- SAM +0x0c8, +0x0d0 (shortCoarseIntgTimeAddr)
    struct.pack_into('<QQ', sd, 0x0a8, u64(sd_src, 0x0c8), copy_leaf(b, src_ents, u64(sd_src, 0x0d0), 'shortCoarseIntgTimeAddr'))
    # +0x0b8 <- SAM +0x0d8 (globalGainAddr scalar)
    struct.pack_into('<Q', sd, 0x0b8, u64(sd_src, 0x0d8))
    # Drop SAM +0x0e0, +0x0e8 (middleGlobalGainAddr)
    # +0x0c0, +0x0c8 <- SAM +0x0f0, +0x0f8 (shortGlobalGainAddr)
    struct.pack_into('<QQ', sd, 0x0c0, u64(sd_src, 0x0f0), copy_leaf(b, src_ents, u64(sd_src, 0x0f8), 'shortGlobalGainAddr'))
    # +0x0d0, +0x0d8 <- SAM +0x100, +0x108 (digitalGlobalGainAddr)
    struct.pack_into('<QQ', sd, 0x0d0, u64(sd_src, 0x100), copy_leaf(b, src_ents, u64(sd_src, 0x108), 'digitalGlobalGainAddr'))
    # Drop SAM +0x110..+0x128 (middleDigitalGlobalGainAddr, shortDigitalGlobalGainAddr)
    # +0x0e0..+0x118 <- SAM +0x130..+0x168 (digitalGainRed/GR/Blue/GB Addr)
    for dst_o, src_o, fnm in (
        (0x0e0, 0x130, 'digitalGainRedAddr'),
        (0x0f0, 0x140, 'digitalGainGreenRedAddr'),
        (0x100, 0x150, 'digitalGainBlueAddr'),
        (0x110, 0x160, 'digitalGainGreenBlueAddr'),
    ):
        struct.pack_into('<QQ', sd, dst_o, u64(sd_src, src_o), copy_leaf(b, src_ents, u64(sd_src, src_o + 8), fnm))
    # +0x120..+0x138 <- SAM +0x170..+0x188 (4 test pattern register addr scalars)
    sd[0x120:0x140] = sd_src[0x170:0x190]
    # +0x140, +0x148 <- SAM +0x190, +0x198 (resolutionInfo)
    ri_cnt, ri_eid = convert_resolution_info(b, src_ents, u64(sd_src, 0x190), u64(sd_src, 0x198))
    struct.pack_into('<QQ', sd, 0x140, ri_cnt, ri_eid)
    # +0x150, +0x158 <- SAM +0x1a0, +0x1a8 (2 double scalars: maxAnalogGain, maxDigitalGain)
    sd[0x150:0x160] = sd_src[0x1a0:0x1b0]
    # +0x160, +0x168 <- SAM +0x1b0, +0x1b8 (minAnalogGain)
    struct.pack_into('<QQ', sd, 0x160, u64(sd_src, 0x1b0), copy_leaf(b, src_ents, u64(sd_src, 0x1b8), 'minAnalogGain'))
    # +0x170 <- SAM +0x1c0 (vertOffset scalar)
    struct.pack_into('<Q', sd, 0x170, u64(sd_src, 0x1c0))
    # +0x178, +0x180 <- SAM +0x1c8, +0x1d0 (multiCamLineDelta)
    struct.pack_into('<QQ', sd, 0x178, u64(sd_src, 0x1c8), copy_leaf(b, src_ents, u64(sd_src, 0x1d0), 'multiCamLineDelta'))
    # +0x188 <- SAM +0x1d8 (maxLineCount scalar)
    struct.pack_into('<Q', sd, 0x188, u64(sd_src, 0x1d8))
    # +0x190..+0x1e8 <- SAM +0x1e0..+0x238 (minLineCount, middleMax/Min, shortMax/Min, isFastStandbyEnabled)
    for dst_o, src_o, fnm in (
        (0x190, 0x1e0, 'minLineCount'),
        (0x1a0, 0x1f0, 'middleMaxLineCount'),
        (0x1b0, 0x200, 'middleMinLineCount'),
        (0x1c0, 0x210, 'shortMaxLineCount'),
        (0x1d0, 0x220, 'shortMinLineCount'),
        (0x1e0, 0x230, 'isFastStandbyEnabled'),
    ):
        struct.pack_into('<QQ', sd, dst_o, u64(sd_src, src_o), copy_leaf(b, src_ents, u64(sd_src, src_o + 8), fnm))
    # Drop SAM +0x240, +0x248 (isFLLAutomaticTrackingEnabled)
    # +0x1f0 <- SAM +0x250 (double scalar: maxGain/iso base)
    struct.pack_into('<Q', sd, 0x1f0, u64(sd_src, 0x250))
    # +0x1f8..+0x210 <- SAM +0x258..+0x270 (realToRegGain, regToRealGain)
    struct.pack_into('<QQ', sd, 0x1f8, u64(sd_src, 0x258), copy_leaf(b, src_ents, u64(sd_src, 0x260), 'realToRegGain'))
    struct.pack_into('<QQ', sd, 0x208, u64(sd_src, 0x268), copy_leaf(b, src_ents, u64(sd_src, 0x270), 'regToRealGain'))
    # +0x218..+0x250 <- SAM +0x278..+0x2b0 (streamOn, streamOff, groupHoldOn, groupHoldOff regSetting arrays)
    for dst_o, src_o in ((0x218, 0x278), (0x228, 0x288), (0x238, 0x298), (0x248, 0x2a8)):
        rc, re = convert_reg_setting_array(b, src_ents, u64(sd_src, src_o), u64(sd_src, src_o + 8))
        struct.pack_into('<QQ', sd, dst_o, rc, re)
    # +0x258, +0x260 <- SAM +0x2b8, +0x2c0 (masterSettings)
    mc, me = convert_master_or_slave_settings(b, src_ents, u64(sd_src, 0x2b8), u64(sd_src, 0x2c0), 'masterSettings')
    struct.pack_into('<QQ', sd, 0x258, mc, me)
    # +0x268, +0x270 <- SAM +0x2c8, +0x2d0 (slaveSettings)
    sc, se = convert_master_or_slave_settings(b, src_ents, u64(sd_src, 0x2c8), u64(sd_src, 0x2d0), 'slaveSettings')
    struct.pack_into('<QQ', sd, 0x268, sc, se)
    # Drop SAM +0x2d8, +0x2e0 (softwareSyncConfiguration)
    # +0x278, +0x280 <- SAM +0x2e8, +0x2f0 (temperatureReadInfo)
    struct.pack_into('<QQ', sd, 0x278, u64(sd_src, 0x2e8), copy_leaf(b, src_ents, u64(sd_src, 0x2f0), 'temperatureReadInfo'))
    # +0x288, +0x290 <- SAM +0x2f8, +0x300 (initSettings)
    ic, ie = convert_init_settings(b, src_ents, u64(sd_src, 0x2f8), u64(sd_src, 0x300))
    struct.pack_into('<QQ', sd, 0x288, ic, ie)
    # Drop SAM +0x308..+0x320 (calSettings, extraSettings)
    # +0x298, +0x2a0 <- SAM +0x328, +0x330 (testPatternData)
    tc, te = convert_test_pattern_data(b, src_ents, u64(sd_src, 0x328), u64(sd_src, 0x330))
    struct.pack_into('<QQ', sd, 0x298, tc, te)
    # +0x2a8..+0x2c8 <- SAM +0x338..+0x358 (whiteLevel + 4 blackLevels)
    sd[0x2a8:0x2d0] = sd_src[0x338:0x360]
    # +0x2d0, +0x2d8 <- SAM +0x360, +0x368 (dimension)
    struct.pack_into('<QQ', sd, 0x2d0, u64(sd_src, 0x360), copy_leaf(b, src_ents, u64(sd_src, 0x368), 'dimension'))
    # +0x2e0..+0x308 <- SAM +0x370..+0x398 (pixelArrayWidth/Height + 4 opticalBlack scalars)
    sd[0x2e0:0x310] = sd_src[0x370:0x3a0]
    # +0x310, +0x318 <- SAM +0x3a0, +0x3a8 (delayInfo)
    dc, de = convert_delay_info(b, src_ents, u64(sd_src, 0x3a0), u64(sd_src, 0x3a8))
    struct.pack_into('<QQ', sd, 0x310, dc, de)
    # +0x320..+0x330 <- SAM +0x3b0..+0x3c0 (3 scalars: double, double, u64)
    sd[0x320:0x338] = sd_src[0x3b0:0x3c8]
    # +0x338, +0x340 <- SAM +0x3c8, +0x3d0 (noiseCoefficent)
    struct.pack_into('<QQ', sd, 0x338, u64(sd_src, 0x3c8), copy_leaf(b, src_ents, u64(sd_src, 0x3d0), 'noiseCoefficent'))
    # +0x348, +0x350 <- SAM +0x3d8, +0x3e0 (noiseCoefficientBayer)
    struct.pack_into('<QQ', sd, 0x348, u64(sd_src, 0x3d8), copy_leaf(b, src_ents, u64(sd_src, 0x3e0), 'noiseCoefficientBayer'))
    # Drop SAM +0x3e8..+0x420 (optimalSizeInfo, supportRetention, remosaicOn/OffSettings)
    b.set_data(sd_eid, bytes(sd))

    # -------- 2. Build QTI cameraModuleData (0x28 B) & moduleConfiguration (0x160 B) --------
    mc_src_eid = u64(cm_src, 0x20)
    mc_src = src_ents[mc_src_eid]['data']
    assert len(mc_src) == 0x178

    mc_eid = b.alloc('moduleConfiguration', b'\x00' * 0x160)
    mc = bytearray(0x160)
    # +0x000: cameraId (matching CAMP_PCFG slot)
    struct.pack_into('<Q', mc, 0x000, pcfg_cam_id)
    # +0x008, +0x010: moduleName (string wrapper)
    c, e = b.add_str_wrapper('moduleName', mod_name)
    struct.pack_into('<QQ', mc, 0x008, c, e)
    # +0x018, +0x020: sensorName (direct cstr)
    c, e = b.add_cstr_entry('sensorName', sensor_name_str)
    struct.pack_into('<QQ', mc, 0x018, c, e)
    # +0x028, +0x030: sensorSlaveAddress
    struct.pack_into('<QQ', mc, 0x028, u64(mc_src, 0x028), copy_leaf(b, src_ents, u64(mc_src, 0x030), 'sensorSlaveAddress'))
    # +0x038, +0x040: sensorI2CFrequencyMode
    struct.pack_into('<QQ', mc, 0x038, u64(mc_src, 0x038), copy_leaf(b, src_ents, u64(mc_src, 0x040), 'sensorI2CFrequencyMode'))
    # +0x048..+0x090: actuatorName, oisName, eepromName, eepromSlaveAddress, flashName -> empty (no unported sub-drivers!)
    for off, fnm in (
        (0x048, 'actuatorName'),
        (0x058, 'oisName'),
        (0x068, 'eepromName'),
        (0x078, 'eepromSlaveAddress'),
        (0x088, 'flashName'),
    ):
        struct.pack_into('<QQ', mc, off, 0, b.add_empty(fnm))
    # +0x098, +0x0a0: Name (chromatixName -> 'default' matching com.qti.tuned.default.bin!)
    c, e = b.add_str_wrapper('Name', 'default')
    struct.pack_into('<QQ', mc, 0x098, c, e)
    # +0x0a8, +0x0b0: i2cFrequencyMode
    struct.pack_into('<QQ', mc, 0x0a8, u64(mc_src, 0x0a8), copy_leaf(b, src_ents, u64(mc_src, 0x0b0), 'i2cFrequencyMode'))
    # +0x0b8: CSIPhy / CSIDCore index for Fold3
    struct.pack_into('<Q', mc, 0x0b8, csiphy_idx)
    # Drop SAM +0x0c0 (extra scalar)
    # +0x0c0, +0x0c8 <- SAM +0x0c8, +0x0d0: laneAssign
    struct.pack_into('<QQ', mc, 0x0c0, u64(mc_src, 0x0c8), copy_leaf(b, src_ents, u64(mc_src, 0x0d0), 'laneAssign'))
    # +0x0d0, +0x0d8 <- SAM +0x0d8, +0x0e0: isComboMode
    struct.pack_into('<QQ', mc, 0x0d0, u64(mc_src, 0x0d8), copy_leaf(b, src_ents, u64(mc_src, 0x0e0), 'isComboMode'))
    # Drop SAM +0x0e8, +0x0f0 (cphyDphyComboMode)
    # +0x0e0..+0x108 <- SAM +0x0f8..+0x120 (6 lens double scalars)
    mc[0x0e0:0x110] = mc_src[0x0f8:0x128]
    # +0x110..+0x138 <- SAM +0x128..+0x150 (maxRoll/Pitch/YawDegree)
    for dst_o, src_o, fnm in (
        (0x110, 0x128, 'maxRollDegree'),
        (0x120, 0x138, 'maxPitchDegree'),
        (0x130, 0x148, 'maxYawDegree'),
    ):
        struct.pack_into('<QQ', mc, dst_o, u64(mc_src, src_o), copy_leaf(b, src_ents, u64(mc_src, src_o + 8), fnm))
    # +0x140..+0x158: pdafName, depthConversionLibInfo -> empty
    struct.pack_into('<QQ', mc, 0x140, 0, b.add_empty('pdafName'))
    struct.pack_into('<QQ', mc, 0x150, 0, b.add_empty('depthConversionLibInfo'))
    b.set_data(mc_eid, bytes(mc))

    cm = struct.pack('<5Q', 1, 0, 0, 1, mc_eid)
    b.set_data(cm_eid, cm)

    raw = b.serialize()
    dst_path.write_bytes(raw)
    return raw


def verify_qti_sensormodule(path: Path, expected_cam_id: int, expected_csiphy: int):
    raw, secs, ents = parse_pp2(path)
    assert raw[0x28:0x28 + len(QTI_PARSER_STR)] == QTI_PARSER_STR, 'Wrong parser version string'
    assert raw[-32:] == TRAILER_BYTES, 'Wrong trailer'
    # Verify dense 1..N eids and bounds
    n = len(ents)
    assert set(ents.keys()) == set(range(1, n + 1)), 'Non-dense eids'
    roots = [e for e in ents.values() if e['f1'] != 0]
    assert [e['name'] for e in roots] == ['sensorDriverData', 'cameraModuleData'], f'Bad roots: {[e["name"] for e in roots]}'
    sd = ents[1]['data']
    cm = ents[2]['data']
    assert len(sd) == 0x358 and len(cm) == 0x28

    # Verify all pointer fields inside sensorDriverData point to exact expected entry names!
    sd_ptr_checks = [
        (0x020, 'sensorName'), (0x068, 'powerSetting'), (0x078, 'powerSetting'),
        (0x0b0, 'shortCoarseIntgTimeAddr'), (0x0c8, 'shortGlobalGainAddr'),
        (0x0d8, 'digitalGlobalGainAddr'), (0x0e8, 'digitalGainRedAddr'),
        (0x0f8, 'digitalGainGreenRedAddr'), (0x108, 'digitalGainBlueAddr'),
        (0x118, 'digitalGainGreenBlueAddr'), (0x148, 'resolutionInfo'),
        (0x168, 'minAnalogGain'), (0x180, 'multiCamLineDelta'),
        (0x198, 'minLineCount'), (0x1a8, 'middleMaxLineCount'),
        (0x1b8, 'middleMinLineCount'), (0x1c8, 'shortMaxLineCount'),
        (0x1d8, 'shortMinLineCount'), (0x1e8, 'isFastStandbyEnabled'),
        (0x200, 'realToRegGain'), (0x210, 'regToRealGain'),
        (0x220, 'regSetting'), (0x230, 'regSetting'),
        (0x240, 'regSetting'), (0x250, 'regSetting'),
        (0x260, 'masterSettings'), (0x270, 'slaveSettings'),
        (0x280, 'temperatureReadInfo'), (0x290, 'initSettings'),
        (0x2a0, 'testPatternData'), (0x2d8, 'dimension'),
        (0x318, 'delayInfo'), (0x340, 'noiseCoefficent'),
        (0x350, 'noiseCoefficientBayer'),
    ]
    for off, nm in sd_ptr_checks:
        eid = u64(sd, off)
        assert eid in ents and ents[eid]['name'] == nm, f'{path.name} sd+0x{off:x}: eid={eid} name={ents.get(eid,{}).get("name")} != {nm}'

    # Verify resolutionInfo -> resolutionData (0x130 B/elem) -> streamConfiguration & regSetting
    ri_cnt, ri_eid = u64(sd, 0x140), u64(sd, 0x148)
    assert ri_cnt >= 1 and len(ents[ri_eid]['data']) == ri_cnt * 0x20
    rd_cnt, rd_eid = u64(ents[ri_eid]['data'], 0x10), u64(ents[ri_eid]['data'], 0x18)
    rd_buf = ents[rd_eid]['data']
    assert rd_cnt >= 1 and len(rd_buf) == rd_cnt * 0x130
    for i in range(rd_cnt):
        b = i * 0x130
        for roff, rnm in (
            (0x010, 'streamConfiguration'), (0x068, 'downScaleFactor'),
            (0x088, 'integrationInfo'), (0x098, 'regSetting'),
            (0x0c8, 'ZZHDRInfo'), (0x0d8, 'HDR3ExposureInfo'),
            (0x0e8, 'RemosaicTypeInfo'), (0x0f8, 'capability'),
            (0x108, 'ADCReadoutTime'), (0x118, 'mipiFlags'), (0x128, 'maxAnalogGain'),
        ):
            reid = u64(rd_buf, b + roff)
            assert reid in ents and ents[reid]['name'] == rnm, f'{path.name} res[{i}]+0x{roff:x} mismatch'

    # Verify moduleConfiguration (0x160 B)
    mc_eid = u64(cm, 0x20)
    mc = ents[mc_eid]['data']
    assert ents[mc_eid]['name'] == 'moduleConfiguration' and len(mc) == 0x160
    assert u64(mc, 0x000) == expected_cam_id
    assert u64(mc, 0x0b8) == expected_csiphy
    for moff, mnm in (
        (0x010, 'moduleName'), (0x020, 'sensorName'), (0x030, 'sensorSlaveAddress'),
        (0x040, 'sensorI2CFrequencyMode'), (0x050, 'actuatorName'), (0x060, 'oisName'),
        (0x070, 'eepromName'), (0x080, 'eepromSlaveAddress'), (0x090, 'flashName'),
        (0x0a0, 'Name'), (0x0b0, 'i2cFrequencyMode'), (0x0c8, 'laneAssign'),
        (0x0d8, 'isComboMode'), (0x118, 'maxRollDegree'), (0x128, 'maxPitchDegree'),
        (0x138, 'maxYawDegree'), (0x148, 'pdafName'), (0x158, 'depthConversionLibInfo'),
    ):
        meid = u64(mc, moff)
        assert meid in ents and ents[meid]['name'] == mnm, f'{path.name} mc+0x{moff:x} mismatch'

    sname = ents[u64(sd, 0x020)]['data'].split(b'\x00', 1)[0].decode('ascii')
    slave8 = u64(sd, 0x028)
    idreg = u64(sd, 0x040)
    cid = u64(sd, 0x048)
    init_cnt = u64(ents[u64(sd, 0x290)]['data'], 0x08) if u64(sd, 0x288) else 0
    h = hashlib.sha256(raw).hexdigest()[:12]
    print(f'VERIFIED {path.name:<46s} {len(raw):7d} B  ents={n:5d}  sensor={sname:<8s} slave8=0x{slave8:02x} id=0x{idreg:04x}->0x{cid:04x} modes={rd_cnt:2d} initRegs={init_cnt:4d} camId={expected_cam_id} csi={expected_csiphy} sha={h}')


def main():
    OUT_DIR.mkdir(parents=True, exist_ok=True)
    # Sanity-check our verifier rules against official QTI reference first!
    for ref_rel in ('AuxilarySensor/com.qti.sensormodule.azurewave_ov9234.bin', 'TelePhotoSensor/com.qti.sensormodule.semco_s5k3m5.bin'):
        _, _, ref_ents = parse_pp2(QTI_REF_DIR / ref_rel)
        assert [e['sz'] for e in ref_ents.values() if e['name'] == 'sensorDriverData'][0] == 0x358
        assert [e['sz'] for e in ref_ents.values() if e['name'] == 'moduleConfiguration'][0] == 0x160
    print('QTI 1909111339 reference schema invariants OK')

    for src_name, dst_name, cam_id, csi, mod_name in FOLD3_SENSORS:
        src = VENDOR_DIR / src_name
        dst = OUT_DIR / dst_name
        convert_one(src, dst, cam_id, csi, mod_name)
        verify_qti_sensormodule(dst, cam_id, csi)
    print('ALL 7 FOLD3 SENSORMODULES CONVERTED AND STRUCTURALLY VERIFIED!')


if __name__ == '__main__':
    main()
