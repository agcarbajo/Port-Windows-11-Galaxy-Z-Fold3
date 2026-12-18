"""Build & test-sign all Stage 3b/4 Samsung Galaxy Z Fold3 (q2q) Camera Driver & Extension packages (host-only):
  build/q2q-cam-stage3-pkgs/:
    - camp_drv  : qccamplatform8350.inf + q2qcamflt.sys (UpperFilters = q2qcamflt on ACPI\\QCOM1A32)
    - camp_ext  : CAMP_RES_Q2Q, CAMP_PERF_Q2Q, CAMP_PCFG_Q2Q (5-camera slot table)
    - mpcs_drv  : qccammipicsi8350.sys patched mov w8, #6 at RVA 0x6dd0 (CSIPHY0..5), signed + PE checksum
    - mpcs_ext  : 6-component C1MD_Q2Q & C1PF_Q2Q
    - jpge_drv, jpge_ext
    - isp_drv   : Fold3 CAMERA_ICP.elf
    - isp_ext   : IRS1/2_Q2Q (IRS[14]=0x9B800000/5MiB) + 13-comp C2MD/CIPF_Q2Q
    - rear_drv, rear_ext   : IMX555 (slot 0, CSIPHY0, I2C 0, MCLK0)
    - front_drv, front_ext : IMX471 (slot 1, CSIPHY5, I2C 1, MCLK2)
    - uw_drv, uw_ext       : S5K2LA (+ IMX258 alt) (slot 4, CSIPHY4, I2C 2, MCLK1)
    - tele_drv, tele_ext   : S5K3M5 (+ HI1337 alt) (slot 3, CSIPHY2, I2C 4, MCLK0)
    - aux_drv, aux_ext     : IMX374 Inner Screen UDC (slot 2, CSIPHY3, I2C 5, MCLK3)
    - avs_drv, avs_ext     : all 5 cameras (incl. Inner UDC AuxSensor + Tele + UW) under KSCATEGORY_VIDEO_CAMERA/CAPTURE/VIDEO
    - avs_ext_nodmft       : fallback AVStream extension without CameraDeviceMftClsid (in case CDSP/NSP0 is absent)
  Packs active install set into build/q2q-cam-stage3-pkgs/pkgs-stage3.zip.
"""
from pathlib import Path
import hashlib
import json
import re
import shutil
import struct
import subprocess
import sys
import zipfile
import pefile

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'scripts'))
import build_q2q_driverpack as dp  # noqa: E402

OUT = ROOT / 'build/q2q-cam-stage3-pkgs'
AEOB = ROOT / 'build/q2q-cam-aeob'
SM_DIR = ROOT / 'build/q2q-cam-sensormodules'
VENDOR = ROOT / 'build/q2q-cam-vendor'
CAMFLT_SYS = ROOT / 'build/q2q-camflt/q2qcamflt.sys'
ISP580_DIR = ROOT / 'build/q2q-isp580'
LOG = OUT / 'build.log'
NEW_DATE = '12/17/2026'


def bump_date(text: str) -> str:
    def _repl(m):
        parts = m.group(3).split('.')
        parts[-1] = str(int(parts[-1]) + 23)
        return f'{m.group(1)}{NEW_DATE}{m.group(2)}{".".join(parts)}'
    new, n = re.subn(
        r'^(\s*DriverVer\s*=\s*)\d\d/\d\d/\d{4}(\s*,\s*)(\d+\.\d+\.\d+\.\d+)',
        _repl,
        text,
        flags=re.M | re.I,
    )
    assert n == 1, f'DriverVer match count {n}'
    return new


def sign_sys_and_fix_checksum(sys_path: Path):
    pe0 = pefile.PE(str(sys_path), fast_load=True)
    has_sig = pe0.OPTIONAL_HEADER.DATA_DIRECTORY[4].Size > 0
    pe0.close()
    steps = []
    if has_sig:
        steps.append(['remove', '/s', str(sys_path)])
    steps.append(['sign', '/fd', 'SHA256', '/s', 'My', '/sha1', dp.base.THUMBPRINT, str(sys_path)])
    for args in steps:
        r = subprocess.run([str(dp.base.SIGNTOOL)] + args, capture_output=True, text=True)
        if r.returncode:
            raise SystemExit(f'signtool {args[0]} failed for {sys_path}:\n' + r.stdout + r.stderr)
    pe = pefile.PE(str(sys_path))
    pe.OPTIONAL_HEADER.CheckSum = pe.generate_checksum()
    data = pe.write()
    pe.close()
    sys_path.write_bytes(bytes(data))


def sign_pkg(pkg: Path):
    for old in pkg.glob('*.cat'):
        old.unlink()
    r1 = subprocess.run([str(dp.base.INF2CAT), '/driver:' + str(pkg), '/os:10_GE_ARM64', '/verbose'], capture_output=True, text=True)
    with open(LOG, 'a', encoding='utf-8') as f:
        f.write(f'=== {pkg.name} ===\n' + r1.stdout + r1.stderr + '\n')
    if r1.returncode:
        raise SystemExit(f'inf2cat failed for {pkg.name}:\n' + (r1.stdout + r1.stderr)[-1500:])
    cats = list(pkg.glob('*.cat'))
    assert len(cats) == 1, f'Expected 1 cat in {pkg.name}, got {cats}'
    r2 = subprocess.run([str(dp.base.SIGNTOOL), 'sign', '/fd', 'SHA256', '/sha1', dp.base.THUMBPRINT, str(cats[0])], capture_output=True, text=True)
    if r2.returncode:
        raise SystemExit(f'signtool failed for {cats[0]}:\n' + r2.stdout + r2.stderr)
    print(f'SIGNED {pkg.name:<16s} -> {cats[0].name}')


def add_inf_lines(txt: str, section_header: str, extra_lines: list[str]) -> str:
    pat = re.compile(r'(^' + re.escape(section_header) + r'\s*\r?\n)', re.M | re.I)
    ins = ''.join(l + '\n' for l in extra_lines)
    new, n = pat.subn(lambda m: m.group(1) + ins, txt, count=1)
    assert n == 1, f'Section {section_header} not found'
    return new


CAMP_SINGLE_PATCHES = (
    (0x1165C, 0x52800413, 0x52803D13, 'mov w19, #0x1e8 (2-CCI 5-PSTATE_SET layout)'),
    (0x116AC, 0x2A1303E0, 0x52803D00, 'mov w0, #0x1e8 (SM8350 2-CCI 5-PSTATE_SET GetCameraChipId return)'),
    (0x11C80, 0x528027E8, 0x528203C8, 'mov w8, #0x101e (SM8350 SBM_FAULTINEN0_LOW mask)'),
    (0x11C88, 0xB92042C8, 0xB93842C8, 'str w8, [x22, #0x3840]'),
    (0x11C94, 0xB9208909, 0xB9388109, 'str w9, [x8, #0x3880]'),
    (0x11FA4, 0xB9271909, 0xD503201F, 'nop (skip SC8280XP +0x2718)'),
    (0x11FC4, 0xB9459102, 0xB95B9102, 'ldr w2, [x8, #0x1b90]'),
    (0x11FDC, 0xB9059915, 0xB91B9915, 'str w21, [x8, #0x1b98]'),
    (0x11FF0, 0xB9499102, 0xB9651102, 'ldr w2, [x8, #0x2510]'),
    (0x12008, 0xB9099915, 0xB9251915, 'str w21, [x8, #0x2518]'),
    (0x1201C, 0xB94D1102, 0xB95F1102, 'ldr w2, [x8, #0x1f10]'),
    (0x12038, 0xB90D1909, 0xB91F1909, 'str w9, [x8, #0x1f18]'),
    (0x1204C, 0xB9519102, 0xB9699102, 'ldr w2, [x8, #0x2990]'),
    (0x12064, 0xB9119915, 0xB9299915, 'str w21, [x8, #0x2998]'),
    (0x12078, 0xB9209109, 0xD503201F, 'nop (SM8350 +0x3890 has no clear)'),
    (0x12088, 0x52800089, 0x52800029, 'mov w9, #1'),
    (0x1208C, 0xB9208109, 0xB9388109, 'str w9, [x8, #0x3880]'),
    (0x120F8, 0xB9604902, 0xB9784902, 'ldr w2, [x8, #0x3848]'),
    (0x388B0, 0xB40008A8, 0x52A20008, 'mov w8, #0x10000000 (SM8350 CPAS_TOP_0 v1)'),
    (0x388B4, 0xB9400508, 0xB901BAA8, 'str w8, [x21, #0x1b8] (CPAS_TOP_0)'),
    (0x388B8, 0x528000C2, 0x52A000A8, 'mov w8, #0x50000 (TITAN_VERSION MajorV=5)'),
    (0x388BC, 0xF9400AC9, 0x72810008, 'movk w8, #0x800 (TITAN_VERSION MinorV=8 -> 0x00050800)'),
    (0x388C0, 0x9132E361, 0xB901BEA8, 'str w8, [x21, #0x1bc]'),
    (0x388C4, 0x52800060, 0xB901C2A8, 'str w8, [x21, #0x1c0] (TITAN_VERSION = 0x00050800)'),
    (0x388C8, 0xB901BAA8, 0x1400003F, 'b #0x389c4 (skip unpowered CPAS_TOP MMIO reads in PrepareHardware)'),
)

CAMP_CAMNOC_BLOB = bytes.fromhex(
    '6c070018ede70332ee1f8012ef018052100682526b008052510080524b3900b9'
    '4b3910b909468152270000940986825225000094094683522300009409868e52'
    '2100009409c68e521f0000944b391eb9510922b9686282526862a272482122b9'
    '482522b94b3924b9510923b9888484528884a472482123b9482523b9e8e70032'
    '483128b9483528b908068052483928b9e8e3033248312eb948352eb948048052'
    '48392eb951092db9e8c3043248212db948252db90802a052488938b900008052'
    '080000144941298b2c0100b92d0500b9300900b92e1100b92f1900b9c0035fd6'
)


def apply_u32_patches(sys_path: Path, patches):
    pe = pefile.PE(str(sys_path))
    offs = [(rva, pe.get_offset_from_rva(rva), exp, new, desc) for rva, exp, new, desc in patches]
    pe.close()
    cb = bytearray(sys_path.read_bytes())
    for rva, foff, exp, new, desc in offs:
        cur = struct.unpack_from('<I', cb, foff)[0]
        assert cur == exp, f'{sys_path.name} @ {rva:#x} ({desc}): got 0x{cur:08x}, expected 0x{exp:08x}'
        struct.pack_into('<I', cb, foff, new)
    sys_path.write_bytes(bytes(cb))


def inject_q2q_section_isp(sys_path: Path, bin_path: Path, meta_path: Path):
    """Strip Authenticode signature, bump .data Misc_VirtualSize (0x1d1f4 -> 0x1d400 for 512B
    non-paged RW DIRQL-safe state at +0x62200), append non-paged RX `.q2q` section at RVA 0x71000,
    and apply all trampoline `b` branches from trampolines.json."""
    meta = json.loads(meta_path.read_text(encoding='utf-8'))
    sec_blob = bin_path.read_bytes()
    assert hashlib.sha256(sec_blob).hexdigest() == meta['bin_sha256'], 'q2qisp580.bin SHA mismatch'
    assert len(sec_blob) == meta['raw_size'] and (len(sec_blob) & 0x1FF) == 0

    r = subprocess.run([str(dp.base.SIGNTOOL), 'remove', '/s', str(sys_path)], capture_output=True, text=True)
    if r.returncode:
        raise SystemExit(f'signtool remove failed for {sys_path}:\n' + r.stdout + r.stderr)

    raw = bytearray(sys_path.read_bytes())
    pe = pefile.PE(data=bytes(raw), fast_load=False)
    assert pe.FILE_HEADER.Machine == 0xAA64
    assert pe.FILE_HEADER.NumberOfSections == 8, f'Expected 8 sections, got {pe.FILE_HEADER.NumberOfSections}'
    assert pe.OPTIONAL_HEADER.SizeOfImage == meta['section_va'], \
        f'Expected SizeOfImage={meta["section_va"]:#x}, got {pe.OPTIONAL_HEADER.SizeOfImage:#x}'
    assert pe.OPTIONAL_HEADER.DATA_DIRECTORY[4].VirtualAddress == 0 and pe.OPTIONAL_HEADER.DATA_DIRECTORY[4].Size == 0

    # Verify slack for 9th section header (40 bytes) before first section raw data
    first_raw = min(s.PointerToRawData for s in pe.sections if s.PointerToRawData > 0)
    last_sh = pe.sections[-1]
    new_sh_off = last_sh.get_file_offset() + 40
    assert new_sh_off + 40 <= first_raw, f'No section header slack: {new_sh_off:#x}+40 > {first_raw:#x}'
    assert all(b == 0 for b in raw[new_sh_off:new_sh_off + 40]), 'Section header slack is not zero!'

    # Bump .data Misc_VirtualSize from 0x1d1f4 -> 0x1dff0 (+0x62200..0x62FEF non-paged RW slack, below .pdata at 0x63000)
    data_sec = [s for s in pe.sections if s.Name.rstrip(b'\x00') == b'.data'][0]
    assert data_sec.VirtualAddress == 0x45000 and data_sec.Misc_VirtualSize == 0x1D1F4, \
        f'Unexpected ISP .data: VA={data_sec.VirtualAddress:#x} VSz={data_sec.Misc_VirtualSize:#x}'
    data_vsz_off = data_sec.get_file_offset() + 8

    # Resolve hook file offsets before mutating
    tramp_offs = []
    for t in meta['trampolines']:
        tramp_offs.append((t['name'], t['hook_rva'], pe.get_offset_from_rva(t['hook_rva']), t['orig_u32'], t['branch_u32']))

    e_lfanew = pe.DOS_HEADER.e_lfanew
    num_sec_off = e_lfanew + 6
    size_of_code_off = e_lfanew + 24 + 4
    size_of_image_off = e_lfanew + 24 + 56
    old_size_of_code = pe.OPTIONAL_HEADER.SizeOfCode
    max_raw_end = max(s.PointerToRawData + s.SizeOfRawData for s in pe.sections)
    pe.close()

    # Pad file to 0x200 boundary >= max_raw_end before appending .q2q
    if len(raw) < max_raw_end:
        raw.extend(b'\x00' * (max_raw_end - len(raw)))
    pad = (-len(raw)) & 0x1FF
    if pad:
        raw.extend(b'\x00' * pad)
    ptr_raw = len(raw)
    raw.extend(sec_blob)

    new_size_of_image = (meta['section_va'] + meta['virtual_size'] + 0xFFF) & ~0xFFF
    struct.pack_into('<H', raw, num_sec_off, 9)
    struct.pack_into('<I', raw, size_of_code_off, old_size_of_code + meta['raw_size'])
    struct.pack_into('<I', raw, size_of_image_off, new_size_of_image)
    struct.pack_into('<I', raw, data_vsz_off, 0x1DFF0)

    # Write 40-byte `.q2q` section header (Characteristics = 0x68000020: CODE | EXEC | READ | NOT_PAGED)
    sh = struct.pack(
        '<8sIIIIIIHHI',
        b'.q2q\x00\x00\x00\x00',
        meta['virtual_size'],
        meta['section_va'],
        meta['raw_size'],
        ptr_raw,
        0, 0, 0, 0,
        0x68000020,
    )
    raw[new_sh_off:new_sh_off + 40] = sh

    # Patch all 13 trampoline `b` instructions into `.text`
    for name, rva, foff, orig_u32, branch_u32 in tramp_offs:
        cur = struct.unpack_from('<I', raw, foff)[0]
        assert cur == orig_u32, f'ISP trampoline {name} @ {rva:#x}: got 0x{cur:08x}, expected 0x{orig_u32:08x}'
        struct.pack_into('<I', raw, foff, branch_u32)

    sys_path.write_bytes(bytes(raw))


def patch_camp_drv(d: Path):
    txt, enc, inf = dp.copy_bsp_package('Drivers/Camera/Platform/qccamplatform8350.inf', d)
    # Patch qccamplatform8350.sys: 2-CCI 5-PSTATE_SET selector, SM8350 cpastop_v580_100.h CAMNOC QoS/IRQ,
    # and skip unpowered WPP-only CPAS_TOP read in PrepareHardware (RVA 0x388B0).
    csys = d / 'qccamplatform8350.sys'
    apply_u32_patches(csys, CAMP_SINGLE_PATCHES)
    pe = pefile.PE(str(csys))
    foff_noc = pe.get_offset_from_rva(0x11E6C)
    pe.close()
    cb = bytearray(csys.read_bytes())
    assert len(CAMP_CAMNOC_BLOB) == 224
    first_w = struct.unpack_from('<I', cb, foff_noc)[0]
    last_w = struct.unpack_from('<I', cb, foff_noc + 220)[0]
    assert first_w == 0x52800028 and last_w == 0xB828694F, f'unexpected DAL_camnoc_config bounds: {first_w:#x}..{last_w:#x}'
    cb[foff_noc:foff_noc + 224] = CAMP_CAMNOC_BLOB
    csys.write_bytes(bytes(cb))
    sign_sys_and_fix_checksum(csys)
    assert CAMFLT_SYS.exists(), f'Missing {CAMFLT_SYS}'
    shutil.copyfile(CAMFLT_SYS, d / 'q2qcamflt.sys')
    txt = bump_date(txt)
    txt = add_inf_lines(txt, '[SourceDisksFiles]', ['q2qcamflt.sys             = 0'])
    txt = add_inf_lines(txt, '[Drivers_Dir]', ['q2qcamflt.sys'])
    txt = add_inf_lines(txt, '[CameraPlatform_Device_Security_Reg]', ['HKR,, UpperFilters,            0x00010000, "q2qcamflt"'])
    txt = add_inf_lines(txt, '[CameraPlatform_Device.NT.Services]', ['AddService = q2qcamflt, , Q2qCamFlt_Service_Inst'])
    txt += (
        '\n[Q2qCamFlt_Service_Inst]\n'
        'DisplayName   = "Samsung Fold3 Camera Platform Filter"\n'
        'ServiceType   = 1\n'
        'StartType     = 3\n'
        'ErrorControl  = 1\n'
        'ServiceBinary = %13%\\q2qcamflt.sys\n'
    )
    dp.write_inf(inf, txt, enc)
    sign_pkg(d)


def patch_sensor_ext(rel_inf: str, out_dir: Path, res_map: dict[str, str], scfg_map: dict[str, str], sm_files: list[str]):
    txt, enc, inf = dp.copy_bsp_package(rel_inf, out_dir)
    for dst_name, src_name in res_map.items():
        if (out_dir / dst_name).exists():
            shutil.copyfile(AEOB / src_name, out_dir / dst_name)
    for dst_name, src_name in scfg_map.items():
        if (out_dir / dst_name).exists():
            shutil.copyfile(AEOB / src_name, out_dir / dst_name)
    for sm in sm_files:
        shutil.copyfile(SM_DIR / sm, out_dir / sm)
    txt = bump_date(txt)
    txt = add_inf_lines(txt, '[SourceDisksFiles]', [f'{sm} = 0' for sm in sm_files])
    txt = add_inf_lines(txt, '[Binary_CopyFiles]', sm_files)
    dp.write_inf(inf, txt, enc)
    sign_pkg(out_dir)


AVS_U32_PATCHES = (
    # SM8350 vfe580 / vfe_lite580 per-packet BL[3] reg_update_cmd (+0x34 = 0x6f instead of vfe175 +0x4ac = 0x3f)
    (0x09894, 0x5280959B, 0x5280069B, 'mov w27, #0x34 (SM8350 vfe580 reg_update_cmd offset in BL[3])'),
    (0x098B4, 0x528007EB, 0x52800DEB, 'mov w11, #0x6f (SM8350 vfe580 CAMIF|RDI0..2|PDLIB|LCR reg_update mask)'),
    (0x09950, 0x528007EB, 0x52800DEB, 'mov w11, #0x6f (SM8350 vfe580 Dual-IFE 2nd core reg_update mask)'),
    # Enable AVS TraceLogging ETW provider {e0141511-4523-463e-9709-b1a6fadbcbfb} at all levels without reg keys
    (0x1EF8C, 0x54001120, 0xD503201F, 'nop (allow all AVS TraceLogging levels without IHVSTREAMING reg key)'),
    # Map Tele (0x91761a61 -> slot 3 sp+0x144) & UltraWide (0x23a032e0 -> slot 4 sp+0x1a4) in 0x1f438
    (0x1F480, 0xD0000048, 0x53187C08, 'lsr w8, w0, #24 (sensor id top byte)'),
    (0x1F484, 0x911DE101, 0x910513F3, 'add x19, sp, #0x144 (slot 3 Tele)'),
    (0x1F488, 0x90000089, 0x7102451F, 'cmp w8, #0x91 (Tele 0x91761a61)'),
    (0x1F48C, 0x910B8120, 0x54000100, 'b.eq #0x1f4ac'),
    (0x1F490, 0x9400024A, 0x910693F3, 'add x19, sp, #0x1a4 (slot 4 UltraWide)'),
    (0x1F494, 0x14000017, 0x14000006, 'b #0x1f4ac'),
    # SM8350 (DALCHIPINFO_FAMILY_LAHAINA = 0x62): Spectra 580 chip ID + VcmCreate ChipInfoFamily bitmask (bit 19)
    (0x20AFC, 0x2A1303E0, 0x52800420, 'mov w0, #0x21 (SM8350 Spectra 580 GetCameraChipId return)'),
    (0x20D24, 0x396CB100, 0x52800020, 'mov w0, #1 (enable AVS TraceLogging ETW provider {e0141511-4523-463e-9709-b1a6fadbcbfb})'),
    (0x75414, 0x54000BA8, 0xD503201F, 'nop (bypass GetChipInfoFamily range check in VcmManager::Initialize)'),
    (0x75420, 0x36000B48, 0xD503201F, 'nop (bypass GetChipInfoFamily bitmask check in VcmManager::Initialize)'),
    (0x755E0, 0x00000101, 0x00080101, 'allow 0x62 DALCHIPINFO_FAMILY_LAHAINA (bit 19) in VcmCreate ChipInfoFamily mask'),
    # BackCreate (0x76e20): route by Filter->Descriptor->ReferenceGuid->Data1 >> 24 (0x36 Tele, 0xb7 UW, else Rear Main)
    (0x76E54, 0xF00000C8, 0xF9401268, 'ldr x8, [x19, #0x20] (Filter)'),
    (0x76E58, 0x9111C101, 0xB40003A8, 'cbz x8, #0x76ecc'),
    (0x76E5C, 0x29027FFF, 0xF9400108, 'ldr x8, [x8] (Descriptor)'),
    (0x76E60, 0xF00000C9, 0xB4000368, 'cbz x8, #0x76ecc'),
    (0x76E64, 0x9104E120, 0xF9400D08, 'ldr x8, [x8, #0x18] (ReferenceGuid)'),
    (0x76E68, 0x910053E4, 0xB4000328, 'cbz x8, #0x76ecc'),
    (0x76E6C, 0x52800083, 0xB9400109, 'ldr w9, [x8] (ReferenceGuid->Data1)'),
    (0x76E70, 0x910043E2, 0x53187D29, 'lsr w9, w9, #24'),
    (0x76E74, 0x94005A69, 0x7100D93F, 'cmp w9, #0x36 (Tele RefGuid)'),
    (0x76E78, 0x9101A26A, 0x54000081, 'b.ne #0x76e88'),
    (0x76E7C, 0x37F80260, 0x52B22EC8, 'mov w8, #0x91760000'),
    (0x76E80, 0xB94013E8, 0x72834C28, 'movk w8, #0x1a61 (Tele sensor id)'),
    (0x76E84, 0xB906CE68, 0x14000017, 'b #0x76ee0'),
    (0x76E88, 0x34000228, 0x7102DD3F, 'cmp w9, #0xb7 (UltraWide RefGuid)'),
    (0x76E8C, 0x7100051F, 0x54000201, 'b.ne #0x76ecc'),
    (0x76E90, 0x540000E0, 0x52A47408, 'mov w8, #0x23a00000'),
    (0x76E94, 0x7100091F, 0x72865C08, 'movk w8, #0x32e0 (UltraWide sensor id)'),
    (0x76E98, 0x540001A1, 0x14000012, 'b #0x76ee0'),
    (0x76ED0, 0x14000005, 0x14000004, 'b #0x76ee0 (init x10 = x19 + 0x68 before str w8, [x10])'),
    # Forward both PnP arrival (w20==0) and removal (w20==1) for Tele (w2=0) and UltraWide (w2=1) to PAGE helper at 0x99E60
    (0x853E0, 0x350000D4, 0x52800002, 'mov w2, #0 (Tele)'),
    (0x853E4, 0x52800028, 0x9400529F, 'bl #0x99e60 (Tele arrival/removal)'),
    (0x853E8, 0xB90486A8, 0xD503201F, 'nop'),
    (0x85428, 0x35000094, 0x52800022, 'mov w2, #1 (UltraWide)'),
    (0x8542C, 0x52800028, 0x9400528D, 'bl #0x99e60 (UltraWide arrival/removal)'),
    (0x85430, 0xB9048AA8, 0xD503201F, 'nop'),
)

AVS_HELPER_BLOB = bytes.fromhex(
    'fd7bbba9f35301a9f76302a9fd030091b8feffb00201003518433e91aa121291'
    'd32eb252334c8372b4fcffb0940232910700001418633e91aa2212911374a452'
    '135c8672b4fcffb094423291e81b40b92807003528008052480100b9170340f9'
    '970300b5000880d2011080d24226aa5242268e7288fcffd0083541f900013fd6'
    '600700b4f70300aa88fcfff008012791092940a9e92a00a9092941a9e92a01a9'
    '092942a9e92a02a9092943a9e92a03a9092944a9e92a04a9092945a9e92a05a9'
    '093140f9e93200f9f40e00f9170300f9e83640f9c80400b5c1c20091e003132a'
    '7815fe9740040035e8008052c9008052e8270729ff2300f9e3f30091e2e30091'
    'c1c20091e00315aa640afe97e30b4729a00240f9e10317aae4030191ef08fe97'
    '6002f837e82340f9e83600f9b509fe970f0000141f050071a10100545f0100b9'
    '170340f9570100b4e83640f9080100b4e00315aad90cfe97e003132ac315fe97'
    'e03640f9bb08fe97ff3600f9f76342a9f35341a9fd7bc5a8c0035fd6'
)


def patch_avs_drv(d: Path):
    txt, enc, inf = dp.copy_bsp_package('Drivers/Camera/AVStream/qccamavs8350.inf', d)
    # Patch qccamavs8350.sys:
    # 1) Aux KSFILTER_DESCRIPTOR (0x2C1D0/0x2C1D8): CategoriesCount 1->3, Categories -> 0x14002C940 (VIDEO_CAMERA/VIDEO/CAPTURE)
    # 2) Map Tele & UltraWide slots in 0x1F438, route Tele/UW/Rear by ReferenceGuid in BackCreate (0x76E20)
    # 3) Create independent KsFilterFactories for Tele & UltraWide via PAGE helper at 0x99E60
    asys = d / 'qccamavs8350.sys'
    apply_u32_patches(asys, AVS_U32_PATCHES)
    pe = pefile.PE(str(asys))
    foff_aux = pe.get_offset_from_rva(0x2C1D0)
    foff_hlp = pe.get_offset_from_rva(0x99E60)
    pe.close()
    cb = bytearray(asys.read_bytes())
    aux_cnt, aux_ptr = struct.unpack_from('<QQ', cb, foff_aux)
    assert aux_cnt == 1 and aux_ptr == 0x000000014002CD18, f'unexpected Aux categories: cnt={aux_cnt} ptr={aux_ptr:#x}'
    struct.pack_into('<QQ', cb, foff_aux, 3, 0x000000014002C940)
    assert len(AVS_HELPER_BLOB) == 380
    assert all(b == 0 for b in cb[foff_hlp:foff_hlp + 380]), 'PAGE tail at 0x99E60 is not zero!'
    cb[foff_hlp:foff_hlp + 380] = AVS_HELPER_BLOB
    asys.write_bytes(bytes(cb))
    pe = pefile.PE(str(asys))
    data_sec = [s for s in pe.sections if s.Name.rstrip(b'\x00') == b'.data']
    assert len(data_sec) == 1 and data_sec[0].Misc_VirtualSize == 0x3DF88, f'unexpected .data section: {data_sec}'
    data_sec[0].Misc_VirtualSize = 0x3DFA8
    page_sec = [s for s in pe.sections if s.Name.rstrip(b'\x00') == b'PAGE']
    assert len(page_sec) == 1 and page_sec[0].Misc_VirtualSize == 0x27E54, f'unexpected PAGE section: {page_sec}'
    page_sec[0].Misc_VirtualSize = 0x27FE0
    data = pe.write()
    pe.close()
    asys.write_bytes(bytes(data))
    sign_sys_and_fix_checksum(asys)

    dmft = d / 'QcDeviceMFT8350.dll'
    apply_u32_patches(dmft, (
        (0x23C6FC, 0x53061900, 0x52800020, 'mov w0, #1 (CapturePipe::IsLRMEDisabled -> true, SM8350 has no standalone LRME HW)'),
        (0x635444, 0x528000B4, 0xD503201F, 'nop (BPSLSC40::Create keep w20=0 when libcamxtintlessalgo.dll is absent, matching IFELSC40::Create)'),
        (0x6354EC, 0xB40005F5, 0xB4000335, 'cbz x21, #0x635550 (proceed to BPSLSC40::Initialize with null-checked ALSC handles)'),
    ))
    sign_sys_and_fix_checksum(dmft)

    txt = bump_date(txt)
    # Remove IR-only KSCATEGORY_SENSOR_CAMERA and FSSensorGroupId/FSSensorGroupName so all 5 cameras expose independently
    txt = re.sub(r'^(\s*AddInterface\s*=\s*%KSCATEGORY_SENSOR_CAMERA%.*)$', r'; \1', txt, flags=re.M | re.I)
    txt = re.sub(r'^(\s*HKR,,\s*"?FSSensorGroup(?:Id|Name)"?.*)$', r'; \1', txt, flags=re.M | re.I)
    # Expose AuxSensor (Inner UDC) + TeleSensor + UltraWideSensor under VIDEO_CAMERA, CAPTURE, VIDEO!
    txt = add_inf_lines(txt, '[QCCamAvs.NT.Interfaces]', [
        'AddInterface = %KSCATEGORY_VIDEO_CAMERA%,  "%AuxSensor.RefGuid%",       AuxSensor.CaptureInterface.NT,',
        'AddInterface = %KSCATEGORY_CAPTURE%,       "%AuxSensor.RefGuid%",       AuxSensor.CaptureInterface.NT,',
        'AddInterface = %KSCATEGORY_VIDEO%,         "%AuxSensor.RefGuid%",       AuxSensor.CaptureInterface.NT,',
        'AddInterface = %KSCATEGORY_VIDEO_CAMERA%,  "%TeleSensor.RefGuid%",      TeleSensor.CaptureInterface.NT,',
        'AddInterface = %KSCATEGORY_CAPTURE%,       "%TeleSensor.RefGuid%",      TeleSensor.CaptureInterface.NT,',
        'AddInterface = %KSCATEGORY_VIDEO%,         "%TeleSensor.RefGuid%",      TeleSensor.CaptureInterface.NT,',
        'AddInterface = %KSCATEGORY_VIDEO_CAMERA%,  "%UltraWideSensor.RefGuid%", UltraWideSensor.CaptureInterface.NT,',
        'AddInterface = %KSCATEGORY_CAPTURE%,       "%UltraWideSensor.RefGuid%", UltraWideSensor.CaptureInterface.NT,',
        'AddInterface = %KSCATEGORY_VIDEO%,         "%UltraWideSensor.RefGuid%", UltraWideSensor.CaptureInterface.NT,',
    ])
    # Update friendly names for clarity
    txt = txt.replace('BackSensor.FriendlyName  = "QC Back Camera"', 'BackSensor.FriendlyName  = "Samsung Rear Main Camera"')
    txt = txt.replace('FrontSensor.FriendlyName = "QC Front Camera"', 'FrontSensor.FriendlyName = "Samsung Cover Front Camera"')
    txt = txt.replace('AuxSensor.FriendlyName   = "QC Auxiliary Camera"', 'AuxSensor.FriendlyName   = "Samsung Inner Under-Display Camera"')
    txt = add_inf_lines(txt, '[Strings]', [
        'TeleSensor.FriendlyName      = "Samsung Rear Telephoto Camera"',
        'UltraWideSensor.FriendlyName = "Samsung Rear Ultrawide Camera"',
        'TeleSensor.RefGuid           = "{36079AE4-78E8-452D-AF50-0CFF78B2F1CA}"',
        'UltraWideSensor.RefGuid      = "{B7DDB2A6-7C10-4129-81CC-4BC52B48ED95}"',
    ])
    txt += (
        '\n[TeleSensor.CaptureInterface.NT]\n'
        'AddReg = QCCamAvs.Reg.TeleSensor\n'
        '\n[UltraWideSensor.CaptureInterface.NT]\n'
        'AddReg = QCCamAvs.Reg.UltraWideSensor\n'
        '\n[QCCamAvs.Reg.TeleSensor]\n'
        'HKR,, CLSID,,                                %Proxy.CLSID%\n'
        'HKR,, FriendlyName,,                         %TeleSensor.FriendlyName%\n'
        'HKR,, CameraDeviceMftClsid,,                 %DMFT.CLSID%\n'
        'HKR,, "ReferenceGUID",           0,          "%TeleSensor.RefGuid%"\n'
        'HKR,, "OEMCameraProfileVersion", 0x00010001, 2\n'
        '\n[QCCamAvs.Reg.UltraWideSensor]\n'
        'HKR,, CLSID,,                                %Proxy.CLSID%\n'
        'HKR,, FriendlyName,,                         %UltraWideSensor.FriendlyName%\n'
        'HKR,, CameraDeviceMftClsid,,                 %DMFT.CLSID%\n'
        'HKR,, "ReferenceGUID",           0,          "%UltraWideSensor.RefGuid%"\n'
        'HKR,, "OEMCameraProfileVersion", 0x00010001, 2\n'
    )
    dp.write_inf(inf, txt, enc)
    sign_pkg(d)


def patch_avs_ext(d: Path, strip_dmft: bool = False):
    txt, enc, inf = dp.copy_bsp_package('Extensions/Camera/AVStream/qccamavs_ext8350.inf', d)
    txt = bump_date(txt)
    txt = re.sub(r'^(\s*AddInterface\s*=\s*%KSCATEGORY_SENSOR_CAMERA%.*)$', r'; \1', txt, flags=re.M | re.I)
    txt = re.sub(r'^(\s*HKR,,\s*"?FSSensorGroup(?:Id|Name)"?.*)$', r'; \1', txt, flags=re.M | re.I)
    txt = re.sub(r'^(\s*HKR,\s*"Profiles\\KSCAMERAPROFILE_FaceAuth_Mode.*)$', r'; \1', txt, flags=re.M | re.I)
    txt = add_inf_lines(txt, '[QCCamAvs.NT.Interfaces]', [
        'AddInterface = %KSCATEGORY_VIDEO_CAMERA%,  "%AuxSensor.RefGuid%",       AuxSensor.CaptureInterface.NT,',
        'AddInterface = %KSCATEGORY_CAPTURE%,       "%AuxSensor.RefGuid%",       AuxSensor.CaptureInterface.NT,',
        'AddInterface = %KSCATEGORY_VIDEO%,         "%AuxSensor.RefGuid%",       AuxSensor.CaptureInterface.NT,',
        'AddInterface = %KSCATEGORY_VIDEO_CAMERA%,  "%TeleSensor.RefGuid%",      TeleSensor.CaptureInterface.NT,',
        'AddInterface = %KSCATEGORY_CAPTURE%,       "%TeleSensor.RefGuid%",      TeleSensor.CaptureInterface.NT,',
        'AddInterface = %KSCATEGORY_VIDEO%,         "%TeleSensor.RefGuid%",      TeleSensor.CaptureInterface.NT,',
        'AddInterface = %KSCATEGORY_VIDEO_CAMERA%,  "%UltraWideSensor.RefGuid%", UltraWideSensor.CaptureInterface.NT,',
        'AddInterface = %KSCATEGORY_CAPTURE%,       "%UltraWideSensor.RefGuid%", UltraWideSensor.CaptureInterface.NT,',
        'AddInterface = %KSCATEGORY_VIDEO%,         "%UltraWideSensor.RefGuid%", UltraWideSensor.CaptureInterface.NT,',
    ])
    # Add full NV12 Legacy profile for AuxSensor (Inner UDC is RGB NV12 up to 1600x1100 / FHD, not just VGA L8 IR!)
    txt = add_inf_lines(txt, '[QCCamAvs.Reg.AuxSensor]', [
        'HKR, "Profiles\\KSCAMERAPROFILE_Legacy,0", "MTF4", 0, "%PINNAME_VIDEO_PREVIEW%:((RES==;FRT==30,1;SUT==NV12))"',
        'HKR, "Profiles\\KSCAMERAPROFILE_Legacy,0", "MTF5", 0, "%PINNAME_IMAGE%:((RES==;FRT<=30,1;SUT==NV12))"',
        'HKR, "Profiles\\KSCAMERAPROFILE_Legacy,0", "MTF6", 0, "%PINNAME_VIDEO_CAPTURE%:((RES==;FRT<=30,1;SUT==NV12))"',
    ])
    txt = add_inf_lines(txt, '[Strings]', [
        'TeleSensor.RefGuid      = "{36079AE4-78E8-452D-AF50-0CFF78B2F1CA}"',
        'UltraWideSensor.RefGuid = "{B7DDB2A6-7C10-4129-81CC-4BC52B48ED95}"',
    ])
    dmft_line = '' if strip_dmft else 'HKR,, CameraDeviceMftClsid,, %DMFT.CLSID%\n'
    if strip_dmft:
        txt = re.sub(r'^\s*HKR,,\s*CameraDeviceMftClsid.*$', '; stripped DMFT for no-CDSP fallback', txt, flags=re.M | re.I)
    txt += (
        '\n[TeleSensor.CaptureInterface.NT]\n'
        'AddReg = QCCamAvs.Reg.TeleSensor\n'
        '\n[UltraWideSensor.CaptureInterface.NT]\n'
        'AddReg = QCCamAvs.Reg.UltraWideSensor\n'
        '\n[QCCamAvs.Reg.TeleSensor]\n'
        'HKR, "Profiles\\KSCAMERAPROFILE_Legacy,0", "MTF0", 0, "%PINNAME_VIDEO_PREVIEW%:((RES==;FRT==30,1;SUT==NV12))"\n'
        'HKR, "Profiles\\KSCAMERAPROFILE_Legacy,0", "MTF1", 0, "%PINNAME_IMAGE%:((RES==;FRT<=30,1;SUT==NV12))"\n'
        'HKR, "Profiles\\KSCAMERAPROFILE_Legacy,0", "MTF2", 0, "%PINNAME_VIDEO_CAPTURE%:((RES==;FRT<=30,1;SUT==NV12))"\n'
        + dmft_line +
        '\n[QCCamAvs.Reg.UltraWideSensor]\n'
        'HKR, "Profiles\\KSCAMERAPROFILE_Legacy,0", "MTF0", 0, "%PINNAME_VIDEO_PREVIEW%:((RES==;FRT==30,1;SUT==NV12))"\n'
        'HKR, "Profiles\\KSCAMERAPROFILE_Legacy,0", "MTF1", 0, "%PINNAME_IMAGE%:((RES==;FRT<=30,1;SUT==NV12))"\n'
        'HKR, "Profiles\\KSCAMERAPROFILE_Legacy,0", "MTF2", 0, "%PINNAME_VIDEO_CAPTURE%:((RES==;FRT<=30,1;SUT==NV12))"\n'
        + dmft_line
    )
    dp.write_inf(inf, txt, enc)
    sign_pkg(d)


def main():
    if OUT.exists():
        shutil.rmtree(OUT)
    OUT.mkdir(parents=True)

    # 1. CAMP driver (with q2qcamflt UpperFilters) & extension (RES + PERF + PCFG)
    patch_camp_drv(OUT / 'camp_drv')
    d = OUT / 'camp_ext'
    txt, enc, inf = dp.copy_bsp_package('Extensions/Camera/Platform/qccamplatform_ext8350.inf', d)
    shutil.copyfile(AEOB / 'CAMP_RES_Q2Q.bin', d / 'CAMP_RES_MTP.bin')
    shutil.copyfile(AEOB / 'CAMP_PERF_Q2Q.bin', d / 'CAMP_PERF_MTP.bin')
    shutil.copyfile(AEOB / 'CAMP_PCFG_Q2Q.bin', d / 'CAMP_PCFG_MTP.bin')
    shutil.copyfile(AEOB / 'CAMP_PCFG_Q2Q.bin', d / 'CAMP_PCF1_MTP.bin')
    dp.write_inf(inf, bump_date(txt), enc)
    sign_pkg(d)

    # 2. MPCS driver (mov w8, #6 at RVA 0x6dd0 for CSIPHY0..5 + nop unpowered CameraMIPIPHY_HardwareDetect at 0x2C6BC
    #    + ProcessPackage empty-COMPONENT fix for C1PF_Q2Q components 4..5 with 0 PSTATE_SETs)
    d = OUT / 'mpcs_drv'
    txt, enc, inf = dp.copy_bsp_package('Drivers/Camera/MIPICSI/qccammipicsi8350.inf', d)
    msys = d / 'qccammipicsi8350.sys'
    apply_u32_patches(msys, (
        (0x002054, 0x7100127F, 0x71001A7F, 'cmp w19, #6 (allow CSIPHY0..5 in MipiCsi::Open)'),
        (0x002098, 0x71000E7F, 0x7100167F, 'cmp w19, #5 (allow CSIPHY0..5 handle init in MipiCsi::Open)'),
        (0x0021A4, 0x7100111F, 0x7100191F, 'cmp w8, #6 (allow CSIPHY0..5 in MipiCsi::Start)'),
        (0x049E4, 0xF100211F, 0xF100311F, 'cmp x8, #0xc (12-byte ULONGLONG int arg guard before sub-pkg peek)'),
        (0x04B14, 0xB0000029, 0xF9400328, 'ldr x8, [x25] (Root)'),
        (0x04B18, 0x91092123, 0xB9400509, 'ldr w9, [x8, #4] (Root->ChildCount)'),
        (0x04B1C, 0xD2800000, 0xF94002EA, 'ldr x10, [x23] (CompNode->end = next COMPONENT)'),
        (0x04B20, 0x97FFFA20, 0x6B1B013F, 'cmp w9, w27 (ChildCount vs totalComponents)'),
        (0x04B24, 0xD43E0000, 0x9A9F314A, 'csel x10, x10, xzr, lo'),
        (0x04B28, 0xB0000028, 0xF900034A, 'str x10, [x26] (*ppCurrentArg = next or NULL)'),
        (0x04B2C, 0x91202103, 0x17FFFEF6, 'b #0x4704 (return STATUS_SUCCESS)'),
        (0x04B30, 0xAA1603E1, 0xD43E0000, 'brk #0xf000 (relocated NULL-pop trap)'),
        (0x04B6C, 0xB4FFFDD3, 0xB4FFFE33, 'cbz x19, #0x4b30'),
        (0x05EC4, 0x91016295, 0xD503201F, 'nop (use 0x11 SOT without initial deskew deadlock for >1.5Gbps D-PHY IMX374)'),
        (0x06CE4, 0x2A1303E0, 0x52803D00, 'mov w0, #0x1e8 (SM8350 CSIPHY v1.2 Combo+NonCombo GetCameraChipId return)'),
        (0x06D9C, 0x528000A8, 0x528000C8, 'mov w8, #6 (CSIPHY0..5 for 0x1e8 branch in GetPhyCount)'),
        (0x06DD0, 0x52800068, 0x528000C8, 'mov w8, #6 (CSIPHY0..5)'),
        (0x2C6BC, 0x97FF6367, 0xD503201F, 'nop (skip unpowered CameraMIPIPHY_HardwareDetect before PoFxRegisterDevice)'),
    ))
    sign_sys_and_fix_checksum(msys)
    dp.write_inf(inf, bump_date(txt), enc)
    sign_pkg(d)

    d = OUT / 'mpcs_ext'
    txt, enc, inf = dp.copy_bsp_package('Extensions/Camera/MIPICSI/qccammipicsi_ext8350.inf', d)
    shutil.copyfile(AEOB / 'C1MD_Q2Q.bin', d / 'C1MD.bin')
    shutil.copyfile(AEOB / 'C1PF_Q2Q.bin', d / 'C1PF.bin')
    dp.write_inf(inf, bump_date(txt), enc)
    sign_pkg(d)

    # 3. JPGE (patch unpowered HW_VERSION reads in PrepareHardware -> Titan 580 v4.2.0) & ISP (nop unpowered WPP HW_VERSION dump)
    d = OUT / 'jpge_drv'
    txt, enc, inf = dp.copy_bsp_package('Drivers/Camera/JPEGEncoder/qccamjpege8350.inf', d)
    jsys = d / 'qccamjpege8350.sys'
    apply_u32_patches(jsys, (
        (0x0BCD4, 0xB940010A, 0x52A8040A, 'mov w10, #0x40200000 (JPEGHW_Hal_enc_get_hw_version v4.2.0)'),
        (0x1474C, 0xB940010A, 0x52A8040A, 'mov w10, #0x40200000 (JPEGHW_Hal_dma_get_hw_version v4.2.0)'),
    ))
    sign_sys_and_fix_checksum(jsys)
    dp.write_inf(inf, bump_date(txt), enc)
    sign_pkg(d)

    d = OUT / 'jpge_ext'
    txt, enc, inf = dp.copy_bsp_package('Extensions/Camera/JPEGEncoder/qccamjpege_ext8350.inf', d)
    dp.write_inf(inf, bump_date(txt), enc)
    sign_pkg(d)

    d = OUT / 'isp_drv'
    txt, enc, inf = dp.copy_bsp_package('Drivers/Camera/ISP/qccamisp8350.inf', d)
    isys = d / 'qccamisp8350.sys'
    assert (ISP580_DIR / 'q2qisp580.bin').is_file() and (ISP580_DIR / 'trampolines.json').is_file(), \
        'Missing build/q2q-isp580 artifacts; run scripts/build_q2qisp580.py first'
    apply_u32_patches(isys, (
        # SM8350 0x114B CSLBufferIOConfig stride (SC8280XP ISP uses 0x12C while SM8350 AVS/DMFT pack 0x114)
        (0x07E0C, 0x9104B273, 0x91045273, 'add x19, x19, #0x114 (SM8350 0x114B CSLBufferIOConfig stride)'),
        (0x09784, 0x9104B129, 0x91045129, 'add x9, x9, #0x114 (SM8350 0x114B CSLBufferIOConfig stride)'),
        (0x098B0, 0x9104B273, 0x91045273, 'add x19, x19, #0x114 (SM8350 0x114B CSLBufferIOConfig stride)'),
        (0x098B4, 0x9104B294, 0x91045294, 'add x20, x20, #0x114 (SM8350 0x114B CSLBufferIOConfig stride)'),
        (0x0C960, 0xD2802588, 0xD2802288, 'mov x8, #0x114 (SM8350 0x114B CSLBufferIOConfig stride)'),
        (0x0F638, 0x9104B108, 0x91045108, 'add x8, x8, #0x114 (SM8350 0x114B CSLBufferIOConfig stride)'),
        (0x0F88C, 0x9104B108, 0x91045108, 'add x8, x8, #0x114 (SM8350 0x114B CSLBufferIOConfig stride)'),
        (0x10284, 0x54001220, 0xD503201F, 'nop (allow all ISP TraceLogging levels without IHVSTREAMING reg key)'),
        (0x11CB4, 0xF100211F, 0xF100311F, 'cmp x8, #0xc (12-byte ULONGLONG int arg guard before sub-pkg peek)'),
        (0x11DE4, 0xF00000E9, 0xF9400328, 'ldr x8, [x25] (Root)'),
        (0x11DE8, 0x9117A123, 0xB9400509, 'ldr w9, [x8, #4] (Root->ChildCount)'),
        (0x11DEC, 0xD2800000, 0xF94002EA, 'ldr x10, [x23] (CompNode->end = next COMPONENT)'),
        (0x11DF0, 0x97FFF910, 0x6B1B013F, 'cmp w9, w27 (ChildCount vs totalComponents)'),
        (0x11DF4, 0xD43E0000, 0x9A9F314A, 'csel x10, x10, xzr, lo'),
        (0x11DF8, 0xF00000E8, 0xF900034A, 'str x10, [x26] (*ppCurrentArg = next or NULL)'),
        (0x11DFC, 0x912EA103, 0x17FFFEF6, 'b #0x119d4 (return STATUS_SUCCESS)'),
        (0x11E00, 0xAA1603E1, 0xD43E0000, 'brk #0xf000 (relocated NULL-pop trap)'),
        (0x11E3C, 0xB4FFFDD3, 0xB4FFFE33, 'cbz x19, #0x11e00'),
        # SM8350 vfe580 / BUS_VER3 / CSID580 / swCdm u32 patches
        (0x13288, 0x395166A2, 0x52800022, 'mov w2, #1 (force swCdm=1 in cdm_device_open)'),
        (0x15AF4, 0xB90C5909, 0xD503201F, 'nop (skip vfe175 +0xc58 store that clobbers vfe580 WM0+0x58 FULL_OUT)'),
        (0x15B24, 0xB904A12A, 0xD503201F, 'nop (skip vfe175 +0x4a0 CGC_OVERRIDE write in Dual-IFE sync config)'),
        (0x1671C, 0x9104B14A, 0x9104514A, 'add x10, x10, #0x114 (SM8350 0x114B CSLBufferIOConfig stride)'),
        (0x167F8, 0x9104B2D6, 0x910452D6, 'add x22, x22, #0x114 (SM8350 0x114B CSLBufferIOConfig stride)'),
        (0x167FC, 0x9104B273, 0x91045273, 'add x19, x19, #0x114 (SM8350 0x114B CSLBufferIOConfig stride)'),
        (0x169A8, 0x7A430900, 0xD503201F, 'nop (run HAL_ife_update_stripe_cfg for metaData==9 on InitialConfig opcode==1 as well as opcode==3)'),
        (0x169BC, 0x54FFFDE0, 0xD503201F, 'nop (do not skip HAL_ife_update_stripe_cfg when numIoConfigs == ctx->numAcquiredPorts)'),
        (0x17570, 0xB9001909, 0xD503201F, 'nop (skip vfe175 +0x18 store that clobbers vfe580 CORE_CGC_OVRD_0)'),
        (0x177E0, 0xB90C5918, 0xD503201F, 'nop (skip vfe175 +0xc58 store in StreamOff that clobbers vfe580 WM0+0x58)'),
        (0x17D8C, 0x9104B2B5, 0x910452B5, 'add x21, x21, #0x114 (SM8350 0x114B CSLBufferIOConfig stride)'),
        (0x184CC, 0x9104B1CE, 0x910451CE, 'add x14, x14, #0x114 (SM8350 0x114B CSLBufferIOConfig stride)'),
        (0x1868C, 0x9104B273, 0x91045273, 'add x19, x19, #0x114 (SM8350 0x114B CSLBufferIOConfig stride)'),
        (0x18690, 0x9104B294, 0x91045294, 'add x20, x20, #0x114 (SM8350 0x114B CSLBufferIOConfig stride)'),
        (0x189D8, 0x12000528, 0x12000928, 'and w8, w9, #7 (CSID580 6-PHY phy_sel mask for CSIPHY4/5)'),
        (0x1B920, 0x9104B2B5, 0x910452B5, 'add x21, x21, #0x114 (SM8350 0x114B CSLBufferIOConfig stride)'),
        (0x1B924, 0x9104B2D6, 0x910452D6, 'add x22, x22, #0x114 (SM8350 0x114B CSLBufferIOConfig stride)'),
        (0x1BC40, 0xB940012A, 0xB946692A, 'ldr w10, [x9, #0x668] (STATS_BF WM 20 addr_status_0 at busWr+0x1668)'),
        (0x1BC4C, 0xB9500909, 0xB9560109, 'ldr w9, [x8, #0x1600] (STATS_BF WM 20 cfg at busWr+0x1600)'),
        (0x1BD80, 0x9104B1AD, 0x910451AD, 'add x13, x13, #0x114 (SM8350 0x114B CSLBufferIOConfig stride)'),
        (0x1BD84, 0x9104B18C, 0x9104518C, 'add x12, x12, #0x114 (SM8350 0x114B CSLBufferIOConfig stride)'),
        (0x1D970, 0xB9774668, 0xB9400F68, 'ldr w8, [x27, #0xc] (dual-IFE crop RMW image_cfg_0 low 16b width)'),
        (0x1D974, 0xB8284B69, 0x33003D28, 'bfxil w8, w9, #0, #16'),
        (0x1D978, 0xB977466A, 0xB9000F68, 'str w8, [x27, #0xc]'),
        (0x1D97C, 0xB85F8282, 0xD503201F, 'nop'),
        (0x1D980, 0x8B2A4321, 0xD503201F, 'nop'),
        (0x1D984, 0x94000251, 0xD503201F, 'nop'),
        (0x1D9DC, 0x540009E1, 0xD503201F, 'nop (allow Dual-IFE slave FD 0x3004 right-stripe h_init in BUS_VER3)'),
        (0x1DA7C, 0xB8284B69, 0xD503201F, 'nop (skip non-existent tileConfig write in dual-IFE crop)'),
        (0x1DC50, 0xB82849A9, 0xD503201F, 'nop (skip non-existent tileConfig write in ubwc_v1)'),
        (0x1DC6C, 0xB82B49AC, 0xD503201F, 'nop (skip non-existent hInit write in ubwc_v1)'),
        (0x1DC88, 0xB82B49AC, 0xD503201F, 'nop (skip non-existent vInit write in ubwc_v1)'),
        (0x1DCA4, 0xB82B49AC, 0xD503201F, 'nop (skip non-existent meta_offset write in ubwc_v1)'),
        (0x1DCB4, 0x94000185, 0xB9401EAC, 'ldr w12, [x21, #0x1c] (ubwc_v1 mode_cfg)'),
        (0x1DCB8, 0xB9401EAC, 0x3200018C, 'orr w12, w12, #1 (BUS_VER3 UBWC enable bit 0 in ubwc_v1)'),
        (0x1DCF8, 0xB82B49AC, 0xD503201F, 'nop (do not clobber ubwc.ctrl_2 with mode_cfg in ubwc_v1)'),
        (0x1DEC8, 0xB82849A9, 0xD503201F, 'nop (skip non-existent tileConfig write in ubwc_v2)'),
        (0x1DEE4, 0xB82B49AC, 0xD503201F, 'nop (skip non-existent hInit write in ubwc_v2)'),
        (0x1DF00, 0xB82B49AC, 0xD503201F, 'nop (skip non-existent vInit write in ubwc_v2)'),
        (0x1DF1C, 0xB82B49AC, 0xD503201F, 'nop (skip non-existent meta_offset write in ubwc_v2)'),
        (0x1DF2C, 0x940000E7, 0xB9401EAC, 'ldr w12, [x21, #0x1c] (ubwc_v2 mode_cfg)'),
        (0x1DF30, 0xB9401EAC, 0x3200018C, 'orr w12, w12, #1 (BUS_VER3 UBWC enable bit 0 in ubwc_v2)'),
        (0x1DF70, 0xB82B49AC, 0xD503201F, 'nop (do not clobber ubwc.ctrl_2 with mode_cfg in ubwc_v2)'),
        (0x1F950, 0x5280000A, 0x5280004A, 'mov w10, #2 (HALT_AT_FRAME_BOUNDARY on Dual-IFE CSID0 StreamOff)'),
        (0x27784, 0x2A1303E0, 0x52803D00, 'mov w0, #0x1e8 (SM8350 5-IFE RtBwRequest->CAMP GetCameraChipId return)'),
        (0x27CAC, 0x39422100, 0x52800020, 'mov w0, #1 (enable ISP TraceLogging ETW provider {62774a98-5c63-43e1-8b13-3c5e8958e414})'),
        (0x64C84, 0x97FE766B, 0xD503201F, 'nop (skip unpowered WPP-only HW_VERSION dump across 10 ISP blocks in PrepareHardware)'),
        (0x68690, 0xD281C708, 0xD281CE08, 'mov x8, #0x0e70 (SM8350 BPS ProcessFrame HFI size immediate path)'),
        (0x6869C, 0xD28AFA08, 0xD290BC08, 'mov x8, #0x85e0 (SM8350 IPE ProcessFrame HFI size immediate path)'),
        (0x688F0, 0xD281C708, 0xD281CE08, 'mov x8, #0x0e70 (SM8350 BPS ProcessFrame HFI size deferred fence path)'),
        (0x688FC, 0xD28AFA08, 0xD290BC08, 'mov x8, #0x85e0 (SM8350 IPE ProcessFrame HFI size deferred fence path)'),
        (0x69568, 0x91006108, 0xF9400D00, 'ldr x0, [x8, #0x18] (load ICP DriverObject safely)'),
        (0x6956C, 0x910103E1, 0xB4000140, 'cbz x0, #0x69594 (null-guard IoQueryFullDriverPath to prevent BugCheck 0x1)'),
        (0x69570, 0xF9400100, 0x910103E1, 'add x1, sp, #0x40'),
        (0x6B36C, 0xD2A00608, 0xD2A00208, 'mov x8, #0x100000 (shrink ICP core dump 3MiB->1MiB to free 2MiB SMMU HFI ring at +0x402000..+0x602000)'),
        (0x6B9B0, 0x52A00402, 0x52A00602, 'mov w2, #0x300000 (map 3MiB [0x901000,0xc01000) in ICP Cortex-A5 MMU covering all 4 HFI slots 0xa02000..0xc00000)'),
        (0x6B9E4, 0x52A00402, 0x52A00602, 'mov w2, #0x300000 (trace log HFI uncached heap size 3MiB)'),
    ))
    inject_q2q_section_isp(isys, ISP580_DIR / 'q2qisp580.bin', ISP580_DIR / 'trampolines.json')
    sign_sys_and_fix_checksum(isys)
    shutil.copyfile(VENDOR / 'CAMERA_ICP.elf', d / 'CAMERA_ICP_AAAAAA.elf')
    shutil.copyfile(VENDOR / 'CAMERA_ICP.elf', d / 'CAMERA_ICP_AAAAAAA.elf')
    dp.write_inf(inf, bump_date(txt), enc)
    sign_pkg(d)

    d = OUT / 'isp_ext'
    txt, enc, inf = dp.copy_bsp_package('Extensions/Camera/ISP/qccamisp_ext8350.inf', d)
    for dst_n, src_n in (('C2MD.bin', 'C2MD_Q2Q.bin'), ('CIPF.bin', 'CIPF_Q2Q.bin'),
                         ('IRS1.bin', 'IRS1_Q2Q.bin'), ('IRS2.bin', 'IRS2_Q2Q.bin')):
        shutil.copyfile(AEOB / src_n, d / dst_n)
    dp.write_inf(inf, bump_date(txt), enc)
    sign_pkg(d)

    # 4. All 5 Sensor Drivers (clean Date bump)
    for rel, name in (
        ('Drivers/Camera/RearSensor/qccamrearsensor8350.inf', 'rear_drv'),
        ('Drivers/Camera/FrontSensor/qccamfrontsensor8350.inf', 'front_drv'),
        ('Drivers/Camera/UltraWideSensor/qccamultrawidesensor8350.inf', 'uw_drv'),
        ('Drivers/Camera/TelePhotoSensor/qccamtelesensor8350.inf', 'tele_drv'),
        ('Drivers/Camera/AuxilarySensor/qccamauxsensor8350.inf', 'aux_drv'),
    ):
        d = OUT / name
        txt, enc, inf = dp.copy_bsp_package(rel, d)
        dp.write_inf(inf, bump_date(txt), enc)
        sign_pkg(d)

    # 5. All 5 Sensor Extensions (Fold3 RES + SCFG + QTI-converted sensormodules + default tuned)
    patch_sensor_ext(
        'Extensions/Camera/RearSensor/qccamrearsensor_extension8350.inf', OUT / 'rear_ext',
        {'CAMS_RES_MTP.bin': 'CAMS_RES_Q2Q.bin'},
        {'SCFG_REAR_MTP.bin': 'SCFG_REAR_Q2Q.bin'},
        ['com.qti.sensormodule.q2q_0_sony_imx555.bin'],
    )
    patch_sensor_ext(
        'Extensions/Camera/FrontSensor/qccamfrontsensor_extension8350.inf', OUT / 'front_ext',
        {'CAMF_RES_MTP.bin': 'CAMF_RES_Q2Q.bin', 'CAMF_RES_MTP_ALT.bin': 'CAMF_RES_Q2Q.bin'},
        {'SCFG_FRONT_MTP.bin': 'SCFG_FRONT_Q2Q.bin', 'SCF1_FRONT_MTP.bin': 'SCFG_FRONT_Q2Q.bin'},
        ['com.qti.sensormodule.q2q_1_sony_imx471.bin'],
    )
    # Dual-variant UW: primary SCFG=IMX258 (this unit) + ScfgExtnBinaryPath=S5K2LA (other Fold3 units)
    d_uw = OUT / 'uw_ext'
    txt, enc, inf = dp.copy_bsp_package('Extensions/Camera/UltraWideSensor/qccamultrawidesensor_extension8350.inf', d_uw)
    shutil.copyfile(AEOB / 'CAMU_RES_Q2Q.bin', d_uw / 'CAMU_RES_MTP.bin')
    shutil.copyfile(AEOB / 'SCFG_ULTRAWIDE_IMX258_Q2Q.bin', d_uw / 'SCFG_ULTRAWIDE_MTP.bin')
    shutil.copyfile(AEOB / 'SCFG_ULTRAWIDE_Q2Q.bin', d_uw / 'SCF1_ULTRAWIDE_MTP.bin')
    uw_sms = ['com.qti.sensormodule.q2q_2_lsi_s5k2la.bin', 'com.qti.sensormodule.q2q_2_sony_imx258.bin']
    for sm in uw_sms:
        shutil.copyfile(SM_DIR / sm, d_uw / sm)
    txt = bump_date(txt)
    txt = add_inf_lines(txt, '[SourceDisksFiles]', [f'{sm} = 0' for sm in uw_sms] + ['SCF1_ULTRAWIDE_MTP.bin = 0'])
    txt = add_inf_lines(txt, '[Binary_CopyFiles]', uw_sms + ['SCF1_ULTRAWIDE_MTP.bin'])
    txt = add_inf_lines(txt, '[CameraUltrawideSensor_SysReg]', ['HKR, Resources, "ScfgExtnBinaryPath", %REG_SZ%, %13%\\SCF1_ULTRAWIDE_MTP.bin'])
    dp.write_inf(inf, txt, enc)
    sign_pkg(d_uw)
    patch_sensor_ext(
        'Extensions/Camera/UltraWideSensor/qccamultrawidesensor_extension8350.inf', OUT / 'uw_ext_imx258',
        {'CAMU_RES_MTP.bin': 'CAMU_RES_Q2Q.bin'},
        {'SCFG_ULTRAWIDE_MTP.bin': 'SCFG_ULTRAWIDE_IMX258_Q2Q.bin'},
        ['com.qti.sensormodule.q2q_2_lsi_s5k2la.bin', 'com.qti.sensormodule.q2q_2_sony_imx258.bin'],
    )
    # Dual-variant Tele: primary SCFG=HI1337 (this unit) + ScfgExtnBinaryPath=S5K3M5 (other Fold3 units)
    patch_sensor_ext(
        'Extensions/Camera/TelePhotoSensor/qccamtelesensor_extension8350.inf', OUT / 'tele_ext',
        {'CAMT_RES_MTP.bin': 'CAMT_RES_Q2Q.bin'},
        {'SCFG_TELE_MTP.bin': 'SCFG_TELE_HI1337_Q2Q.bin', 'SCF1_TELE_MTP.bin': 'SCFG_TELE_Q2Q.bin'},
        ['com.qti.sensormodule.q2q_3_lsi_s5k3m5.bin', 'com.qti.sensormodule.q2q_3_hynix_hi1337.bin'],
    )
    patch_sensor_ext(
        'Extensions/Camera/TelePhotoSensor/qccamtelesensor_extension8350.inf', OUT / 'tele_ext_hi1337',
        {'CAMT_RES_MTP.bin': 'CAMT_RES_Q2Q.bin'},
        {'SCFG_TELE_MTP.bin': 'SCFG_TELE_HI1337_Q2Q.bin', 'SCF1_TELE_MTP.bin': 'SCFG_TELE_Q2Q.bin'},
        ['com.qti.sensormodule.q2q_3_lsi_s5k3m5.bin', 'com.qti.sensormodule.q2q_3_hynix_hi1337.bin'],
    )
    patch_sensor_ext(
        'Extensions/Camera/AuxilarySensor/qccamauxsensor_extension8350.inf', OUT / 'aux_ext',
        {'CAMI_RES_MTP.bin': 'CAMI_RES_Q2Q.bin', 'CAMI_RES_MTP_ALT.bin': 'CAMI_RES_Q2Q.bin'},
        {'SCFG_AUX_MTP.bin': 'SCFG_AUX_Q2Q.bin', 'SCF1_AUX_MTP.bin': 'SCFG_AUX_Q2Q.bin'},
        ['com.qti.sensormodule.q2q_11_sony_imx374.bin'],
    )

    # 6. AVStream Driver + Extension (plus no-DMFT fallback variant)
    patch_avs_drv(OUT / 'avs_drv')
    patch_avs_ext(OUT / 'avs_ext', strip_dmft=False)
    patch_avs_ext(OUT / 'avs_ext_nodmft', strip_dmft=True)

    # 7. Pack active 20-package install bundle + optional signed UW/Tele/no-DMFT variants into pkgs-stage3.zip
    active_pkgs = [
        'camp_drv', 'camp_ext', 'mpcs_drv', 'mpcs_ext', 'jpge_drv', 'jpge_ext', 'isp_drv', 'isp_ext',
        'rear_drv', 'rear_ext', 'front_drv', 'front_ext', 'uw_drv', 'uw_ext', 'uw_ext_imx258',
        'tele_drv', 'tele_ext', 'tele_ext_hi1337',
        'aux_drv', 'aux_ext', 'avs_drv', 'avs_ext', 'avs_ext_nodmft',
    ]
    zpath = OUT / 'pkgs-stage3.zip'
    with zipfile.ZipFile(zpath, 'w', compression=zipfile.ZIP_DEFLATED) as zf:
        for pname in active_pkgs:
            for f in sorted((OUT / pname).rglob('*')):
                if f.is_file():
                    zf.write(f, f.relative_to(OUT).as_posix())
    h = hashlib.sha256(zpath.read_bytes()).hexdigest()[:16]
    print(f'PACKED {zpath} ({zpath.stat().st_size} B, {len(active_pkgs)} signed pkgs, sha={h})')

    uzpath = OUT / 'camp_update.zip'
    with zipfile.ZipFile(uzpath, 'w', compression=zipfile.ZIP_DEFLATED) as zf:
        for pname in ('camp_drv', 'avs_ext_nodmft'):
            for f in sorted((OUT / pname).rglob('*')):
                if f.is_file():
                    zf.write(f, f.relative_to(OUT).as_posix())
    uh = hashlib.sha256(uzpath.read_bytes()).hexdigest()[:16]
    print(f'PACKED {uzpath} ({uzpath.stat().st_size} B, camp_drv+avs_ext_nodmft, sha={uh})')

    nzpath = OUT / 'avs_nodmft.zip'
    with zipfile.ZipFile(nzpath, 'w', compression=zipfile.ZIP_DEFLATED) as zf:
        for f in sorted((OUT / 'avs_ext_nodmft').rglob('*')):
            if f.is_file():
                zf.write(f, f.relative_to(OUT).as_posix())
    nh = hashlib.sha256(nzpath.read_bytes()).hexdigest()[:16]
    print(f'PACKED {nzpath} ({nzpath.stat().st_size} B, avs_ext_nodmft, sha={nh})')

    bind_pkgs = (
        'rear_ext', 'rear_drv', 'front_ext', 'front_drv', 'uw_ext', 'uw_drv',
        'tele_ext', 'tele_drv', 'aux_ext', 'aux_drv', 'avs_ext', 'avs_drv', 'avs_ext_nodmft',
    )
    bzpath = OUT / 'sensors_avs_bind.zip'
    with zipfile.ZipFile(bzpath, 'w', compression=zipfile.ZIP_DEFLATED) as zf:
        for pname in bind_pkgs:
            for f in sorted((OUT / pname).rglob('*')):
                if f.is_file():
                    zf.write(f, f.relative_to(OUT).as_posix())
    bh = hashlib.sha256(bzpath.read_bytes()).hexdigest()[:16]
    print(f'PACKED {bzpath} ({bzpath.stat().st_size} B, {len(bind_pkgs)} non-core pkgs, sha={bh})')

    azpath = OUT / 'avs_update.zip'
    with zipfile.ZipFile(azpath, 'w', compression=zipfile.ZIP_DEFLATED) as zf:
        for pname in ('avs_ext', 'avs_drv', 'avs_ext_nodmft'):
            for f in sorted((OUT / pname).rglob('*')):
                if f.is_file():
                    zf.write(f, f.relative_to(OUT).as_posix())
    ah = hashlib.sha256(azpath.read_bytes()).hexdigest()[:16]
    print(f'PACKED {azpath} ({azpath.stat().st_size} B, avs_ext+avs_drv+avs_ext_nodmft, sha={ah})')


if __name__ == '__main__':
    main()
