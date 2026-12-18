"""Generate Stage 3b/4 SM8350/Fold3 Camera AeoB blobs (host-only -> build/q2q-cam-aeob/):
  1. CAMP_PCFG_Q2Q.bin: Master 8-slot platform config mapping all 5 Fold3 cameras to exact
     (CSIPhyIndex, I2cMasterIndex, Direction, Orientation, FaceAuth=0).
  2. C1MD_Q2Q.bin / C1PF_Q2Q.bin: 6-component (0..5) MPCS resource/perf blobs; components 4 & 5
     reference only PEP-known base titan_top/AXI clocks (q2qcamflt.sys clocks CSIPHY4/5 directly).
  3. CAMS_RES_Q2Q.bin, CAMF_RES_Q2Q.bin, CAMU_RES_Q2Q.bin, CAMT_RES_Q2Q.bin, CAMI_RES_Q2Q.bin:
     Pruned Fold3 sensor PEP resource blobs (no Kona PMICVREGVOTE/TLMMGPIO, exact Fold3 MCLK0..3).
  4. SCFG_*_Q2Q.bin (all 5 default + 2 alternate UW/Tele hardware variants).
"""
from pathlib import Path
import q2q_cam_aeob as aeob

ROOT = Path(__file__).resolve().parents[1]
CAM_EXT = ROOT / 'src/windows_oem_samsung_q2q/Extensions/Camera'
OUT = ROOT / 'build/q2q-cam-aeob'


CRITICAL_ALWAYS_ON_CLKS = {'gcc_camera_ahb_clk', 'gcc_camera_xo_clk', 'cam_cc_gdsc_clk'}


def strip_critical_clock_disables(node):
    """Strip op=2 (disable) for SM8350 critical always-on camera clocks."""
    if node[0] != 'pkg':
        return node
    new_ch = []
    for ch in node[1]:
        if ch[0] == 'pkg' and ch[1] and ch[1][0][0] == 'str' and ch[1][0][1] == 'CLOCK':
            s = aeob.simplify(ch)
            if len(s) >= 2 and isinstance(s[1], list) and len(s[1]) >= 2 and s[1][0] in CRITICAL_ALWAYS_ON_CLKS and s[1][1] == 2:
                continue
        new_ch.append(strip_critical_clock_disables(ch))
    return ('pkg', new_ch)


def pack_pcfg_slot(csiphy: int, i2c_master: int, direction: int, orientation: int, face_auth: int = 0) -> int:
    """Bitfield verified from qccamplatform8350.sys 0x3afc..0x3be0:
      bits[3:0]   = orientation (0=0, 1=90, 2=180, 3=270)
      bits[7:4]   = direction   (0=Back, 1=Front)
      bits[19:16] = I2C master  (0..15)
      bits[23:20] = CSI PHY idx (0..15)
      bit[24]     = FaceAuth    (0=RGB camera, 1=IR FaceAuth)
    """
    return (
        ((face_auth & 1) << 24)
        | ((csiphy & 0xF) << 20)
        | ((i2c_master & 0xF) << 16)
        | ((direction & 0xF) << 4)
        | (orientation & 0xF)
    )


def build_camp_pcfg():
    # Verified slot indices from all 5 sensor drivers' IOCTL 0x00232083 callers:
    #   Slot 0 = RearSensor (CAMS)      -> IMX555,       CSIPHY0, I2C 0 (CCI0 m0), Back,  90 deg
    #   Slot 1 = FrontSensor (CAMF)     -> IMX471,       CSIPHY5, I2C 1 (CCI0 m1), Front, 270 deg
    #   Slot 2 = AuxilarySensor (CAMI)  -> IMX374 UDC,   CSIPHY3, I2C 5 (QUP SE6), Front, 270 deg, FaceAuth=0
    #   Slot 3 = TelePhotoSensor (CAMT) -> S5K3M5/HI1337,CSIPHY2, I2C 4 (QUP SE11),Back,  90 deg
    #   Slot 4 = UltraWideSensor (CAMU) -> S5K2LA/IMX258,CSIPHY4, I2C 2 (CCI1 m0), Back,  90 deg
    vals = [
        0x1F,                                # enabled bitmask: slots 0..4
        pack_pcfg_slot(0, 0, 0, 1, 0),       # 0x00000001 Rear Main IMX555
        pack_pcfg_slot(5, 1, 1, 3, 0),       # 0x00510013 Cover Front IMX471
        pack_pcfg_slot(3, 5, 1, 3, 0),       # 0x00350013 Inner Screen UDC IMX374 (RGB, FaceAuth=0)
        pack_pcfg_slot(2, 4, 0, 1, 0),       # 0x00240001 Rear Tele S5K3M5 / HI1337
        pack_pcfg_slot(4, 2, 0, 1, 0),       # 0x00420001 Rear UW S5K2LA / IMX258
        0, 0, 0,
    ]
    items = [('pkg', [('int', 8, v) for v in vals])]
    raw = aeob.save_aeob(items)
    dst = OUT / 'CAMP_PCFG_Q2Q.bin'
    dst.write_bytes(raw)
    back = aeob.simplify(aeob.load_aeob(dst)[1][0])
    assert back == vals, f'CAMP_PCFG readback mismatch: {back}'
    print(f'WROTE {dst.name} ({len(raw)} B) slots={[hex(x) for x in back[:6]]}')


def make_mpcs_base_comp(comp_id: int):
    """Base titan_top/AXI/rail FSTATE 0/1 component for CSIPHY4 & CSIPHY5 (zero csiphy4/5 PEP clocks!)."""
    f0 = ('pkg', [
        ('str', 'FSTATE', True), ('int', 8, 0),
        ('pkg', [('str', 'NPARESOURCE', True), ('pkg', [('int', 8, 1), ('str', '/arc/client/rail_mmcx', True), ('int', 8, 48)])]),
        ('pkg', [('str', 'CLOCK', True), ('pkg', [('str', 'gcc_camera_xo_clk', True), ('int', 8, 1)])]),
        ('pkg', [('str', 'CLOCK', True), ('pkg', [('str', 'gcc_camera_ahb_clk', True), ('int', 8, 1)])]),
        ('pkg', [('str', 'CLOCK', True), ('pkg', [('str', 'cam_cc_gdsc_clk', True), ('int', 8, 1)])]),
        ('pkg', [('str', 'FOOTSWITCH', True), ('pkg', [('str', 'cam_cc_titan_top_gdsc', True), ('int', 8, 1)])]),
        ('pkg', [('str', 'CLOCK', True), ('pkg', [('str', 'cam_cc_camnoc_axi_clk', True), ('int', 8, 1)])]),
        ('pkg', [('str', 'CLOCK', True), ('pkg', [('str', 'cam_cc_cpas_ahb_clk', True), ('int', 8, 1)])]),
        ('pkg', [('str', 'NPARESOURCE', True), ('pkg', [('int', 8, 1), ('str', '/arc/client/rail_cx', True), ('int', 8, 64)])]),
        ('pkg', [('str', 'NPARESOURCE', True), ('pkg', [('int', 8, 1), ('str', '/arc/client/rail_mxa', True), ('int', 8, 64)])]),
    ])
    f1 = ('pkg', [
        ('str', 'FSTATE', True), ('int', 8, 1),
        ('pkg', [('str', 'NPARESOURCE', True), ('pkg', [('int', 8, 1), ('str', '/arc/client/rail_mxa', True), ('int', 8, 0)])]),
        ('pkg', [('str', 'NPARESOURCE', True), ('pkg', [('int', 8, 1), ('str', '/arc/client/rail_cx', True), ('int', 8, 0)])]),
        ('pkg', [('str', 'CLOCK', True), ('pkg', [('str', 'cam_cc_cpas_ahb_clk', True), ('int', 8, 2)])]),
        ('pkg', [('str', 'CLOCK', True), ('pkg', [('str', 'cam_cc_camnoc_axi_clk', True), ('int', 8, 2)])]),
        ('pkg', [('str', 'FOOTSWITCH', True), ('pkg', [('str', 'cam_cc_titan_top_gdsc', True), ('int', 8, 2)])]),
        ('pkg', [('str', 'CLOCK', True), ('pkg', [('str', 'cam_cc_gdsc_clk', True), ('int', 8, 2)])]),
        ('pkg', [('str', 'CLOCK', True), ('pkg', [('str', 'gcc_camera_ahb_clk', True), ('int', 8, 2)])]),
        ('pkg', [('str', 'CLOCK', True), ('pkg', [('str', 'gcc_camera_xo_clk', True), ('int', 8, 2)])]),
        ('pkg', [('str', 'NPARESOURCE', True), ('pkg', [('int', 8, 1), ('str', '/arc/client/rail_mmcx', True), ('int', 8, 0)])]),
    ])
    return ('pkg', [('str', 'COMPONENT', True), ('int', 8, comp_id), f0, f1])


def build_mpcs_6phy():
    _, c1md = aeob.load_aeob(CAM_EXT / 'MIPICSI/C1MD.bin')
    top = list(c1md[0][1])
    assert len(top) == 6  # DEVICE, \_SB.MPCS, COMP 0..3
    top.append(make_mpcs_base_comp(4))
    top.append(make_mpcs_base_comp(5))
    raw_md = aeob.save_aeob([('pkg', top)])
    dst_md = OUT / 'C1MD_Q2Q.bin'
    dst_md.write_bytes(raw_md)
    txt_md = repr(aeob.simplify(aeob.load_aeob(dst_md)[1][0]))
    assert txt_md.count("'COMPONENT'") == 6
    assert 'csiphy4' not in txt_md and 'csiphy5' not in txt_md and 'csi4phytimer' not in txt_md and 'csi5phytimer' not in txt_md
    for ck in CRITICAL_ALWAYS_ON_CLKS:
        assert f"['{ck}', 2]" in txt_md, f'Missing symmetric op=2 disable for {ck} in C1MD_Q2Q.bin'
    print(f'WROTE {dst_md.name} ({len(raw_md)} B, 6 components 0..5, no PEP-unknown csiphy4/5 clocks)')

    _, c1pf = aeob.load_aeob(CAM_EXT / 'MIPICSI/C1PF.bin')
    assert len(c1pf) == 4
    c1pf = list(c1pf) + [
        ('pkg', [('str', 'COMPONENT', True), ('int', 8, 4)]),
        ('pkg', [('str', 'COMPONENT', True), ('int', 8, 5)]),
    ]
    raw_pf = aeob.save_aeob(c1pf)
    dst_pf = OUT / 'C1PF_Q2Q.bin'
    dst_pf.write_bytes(raw_pf)
    back_pf = [aeob.simplify(x) for x in aeob.load_aeob(dst_pf)[1]]
    assert len(back_pf) == 6 and back_pf[4] == ['COMPONENT', 4] and back_pf[5] == ['COMPONENT', 5]
    print(f'WROTE {dst_pf.name} ({len(raw_pf)} B, 6 components 0..5)')


def build_sensor_res(dev_path: str, mclk_name: str, out_name: str, mclk_hz: int = 24000000):
    d0 = ('pkg', [
        ('str', 'DSTATE', True), ('int', 8, 0),
        ('pkg', [('str', 'NPARESOURCE', True), ('pkg', [('int', 8, 1), ('str', '/arc/client/rail_mmcx', True), ('int', 8, 48)])]),
        ('pkg', [('str', 'CLOCK', True), ('pkg', [('str', 'gcc_camera_xo_clk', True), ('int', 8, 1)])]),
        ('pkg', [('str', 'CLOCK', True), ('pkg', [('str', 'gcc_camera_ahb_clk', True), ('int', 8, 1)])]),
        ('pkg', [('str', 'CLOCK', True), ('pkg', [('str', 'cam_cc_gdsc_clk', True), ('int', 8, 1)])]),
        ('pkg', [('str', 'FOOTSWITCH', True), ('pkg', [('str', 'cam_cc_titan_top_gdsc', True), ('int', 8, 1)])]),
        ('pkg', [('str', 'CLOCK', True), ('pkg', [('str', 'cam_cc_camnoc_axi_clk', True), ('int', 8, 1)])]),
        ('pkg', [('str', 'CLOCK', True), ('pkg', [('str', 'cam_cc_cpas_ahb_clk', True), ('int', 8, 1)])]),
        ('pkg', [('str', 'CLOCK', True), ('pkg', [('str', mclk_name, True), ('int', 8, 8), ('int', 8, mclk_hz), ('int', 8, 3)])]),
        ('pkg', [('str', 'DELAY', True), ('pkg', [('int', 8, 2)])]),
    ])
    d3 = ('pkg', [
        ('str', 'DSTATE', True), ('int', 8, 3),
        ('pkg', [('str', 'CLOCK', True), ('pkg', [('str', mclk_name, True), ('int', 8, 12), ('int', 8, 0), ('int', 8, 3)])]),
        ('pkg', [('str', 'CLOCK', True), ('pkg', [('str', 'cam_cc_cpas_ahb_clk', True), ('int', 8, 2)])]),
        ('pkg', [('str', 'CLOCK', True), ('pkg', [('str', 'cam_cc_camnoc_axi_clk', True), ('int', 8, 2)])]),
        ('pkg', [('str', 'FOOTSWITCH', True), ('pkg', [('str', 'cam_cc_titan_top_gdsc', True), ('int', 8, 2)])]),
        ('pkg', [('str', 'CLOCK', True), ('pkg', [('str', 'cam_cc_gdsc_clk', True), ('int', 8, 2)])]),
        ('pkg', [('str', 'CLOCK', True), ('pkg', [('str', 'gcc_camera_ahb_clk', True), ('int', 8, 2)])]),
        ('pkg', [('str', 'CLOCK', True), ('pkg', [('str', 'gcc_camera_xo_clk', True), ('int', 8, 2)])]),
        ('pkg', [('str', 'NPARESOURCE', True), ('pkg', [('int', 8, 1), ('str', '/arc/client/rail_mmcx', True), ('int', 8, 0)])]),
    ])
    comp0 = ('pkg', [('str', 'COMPONENT', True), ('int', 8, 0), ('pkg', [('str', 'FSTATE', True), ('int', 8, 0)])])
    items = [('pkg', [('str', 'DEVICE', True), ('str', dev_path, True), comp0, d0, d3])]
    raw = aeob.save_aeob(items)
    dst = OUT / out_name
    dst.write_bytes(raw)
    txt = repr(aeob.simplify(aeob.load_aeob(dst)[1][0]))
    assert 'PMICVREGVOTE' not in txt and 'TLMMGPIO' not in txt and mclk_name in txt
    for ck in CRITICAL_ALWAYS_ON_CLKS:
        assert f"['{ck}', 2]" in txt, f'Missing symmetric op=2 disable for {ck} in {out_name}'
    print(f'WROTE {out_name:<20s} ({len(raw):4d} B) dev={dev_path} mclk={mclk_name}@{mclk_hz//1000000}MHz')


def build_scfg(out_name: str, sm_bin: str, slave8: int, id_reg: int, chip_id: int, tuned_bin: str = 'com.qti.tuned.default.bin'):
    # w20: bits[15:0]=slave8, bits[17:16]=1 (400kHz), bits[19:18]=1 (2-byte addr), bits[21:20]=1 (2-byte data) -> 0x00150000 | slave8
    w20 = 0x00150000 | (slave8 & 0xFFFF)
    w25 = ((chip_id & 0xFFFF) << 16) | (id_reg & 0xFFFF)
    items = [('pkg', [
        ('str', sm_bin, True),
        ('str', tuned_bin, True),
        ('int', 8, w20),
        ('int', 8, w25),
        ('int', 8, 0),
    ])]
    raw = aeob.save_aeob(items)
    dst = OUT / out_name
    dst.write_bytes(raw)
    back = aeob.simplify(aeob.load_aeob(dst)[1][0])
    assert back == [sm_bin, tuned_bin, w20, w25, 0]
    print(f'WROTE {out_name:<30s} ({len(raw):3d} B) sm={sm_bin} w20=0x{w20:06x} w25=0x{w25:08x}')


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    build_camp_pcfg()
    build_mpcs_6phy()

    # Exact Fold3 MCLKs (from live-twrp-bitj.dts + vendor eid=powerSetting):
    #   cam-sensor0  (Rear Main IMX555)   -> MCLK0 @ 19.2 MHz
    #   cam-sensor12 (Cover Front IMX471) -> MCLK2 @ 19.2 MHz
    #   cam-sensor2  (Rear UW S5K2LA/258) -> MCLK1 @ 19.2 MHz
    #   cam-sensor3  (Rear Tele 3M5/1337) -> MCLK0 @ 19.2 MHz
    #   cam-sensor11 (Inner UDC IMX374)   -> MCLK3 @ 24.0 MHz
    for dev, mclk, fname, mclk_hz in (
        ('\\_SB.CAMS', 'cam_cc_mclk0_clk', 'CAMS_RES_Q2Q.bin', 19200000),
        ('\\_SB.CAMF', 'cam_cc_mclk2_clk', 'CAMF_RES_Q2Q.bin', 19200000),
        ('\\_SB.CAMU', 'cam_cc_mclk1_clk', 'CAMU_RES_Q2Q.bin', 19200000),
        ('\\_SB.CAMT', 'cam_cc_mclk0_clk', 'CAMT_RES_Q2Q.bin', 19200000),
        ('\\_SB.CAMI', 'cam_cc_mclk3_clk', 'CAMI_RES_Q2Q.bin', 24000000),
    ):
        build_sensor_res(dev, mclk, fname, mclk_hz=mclk_hz)

    # All 5 default SCFG blobs + 2 alt UW/Tele hardware variants
    build_scfg('SCFG_REAR_Q2Q.bin',              'com.qti.sensormodule.q2q_0_sony_imx555.bin',   0x34, 0x0016, 0x0555)
    build_scfg('SCFG_FRONT_Q2Q.bin',             'com.qti.sensormodule.q2q_1_sony_imx471.bin',   0x20, 0x0016, 0x0471)
    build_scfg('SCFG_ULTRAWIDE_Q2Q.bin',         'com.qti.sensormodule.q2q_2_lsi_s5k2la.bin',    0x5A, 0x0000, 0x20CA)
    build_scfg('SCFG_ULTRAWIDE_IMX258_Q2Q.bin',  'com.qti.sensormodule.q2q_2_sony_imx258.bin',   0x34, 0x0016, 0x0258)
    build_scfg('SCFG_TELE_Q2Q.bin',              'com.qti.sensormodule.q2q_3_lsi_s5k3m5.bin',    0x5A, 0x0000, 0x30D5)
    build_scfg('SCFG_TELE_HI1337_Q2Q.bin',       'com.qti.sensormodule.q2q_3_hynix_hi1337.bin',  0x42, 0x0716, 0x1337)
    build_scfg('SCFG_AUX_Q2Q.bin',               'com.qti.sensormodule.q2q_11_sony_imx374.bin',  0x34, 0x0016, 0x0374)
    print('STAGE 3B/4 AEOB BLOBS BUILT & VERIFIED!')


if __name__ == '__main__':
    main()
