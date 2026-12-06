#!/usr/bin/env python3
"""Rebuild the q2q qcSensors.dll (Qualcomm SSC sensor UMDF driver) from the BSP binary.

Patches (ARM64, the image size does not change):
  v2-v4 (2026-11-26/27): sensor reports the Samsung SLPI build sends without the "has" bits Qualcomm's driver expects
        (proximity events, thresholds), and AmbientLight::InitializeProperties sets MinimumDataInterval_Ms = 50
        (SensorsCx refuses 0 on every client open, so the light sensor gave no readings).
  v6 (2026-12-06): the SLPI of the Galaxy Z Fold3 has two ambient light sensors: the TCS3407 on the inner side and the
        STK3A9X next to the cover panel. qcSensors keeps one sensor per SLPI datatype (map datatype -> sensor), so the
        second one was dropped. A small routine in the zero slack of .text renames the datatype of the STK3A9X SUID
        (6a96..1071) to the built-in "xyz" just before the creation routine, and the built-in type of "xyz" becomes the
        ambient light type: Windows gets a second light sensor (device interface reference {4795ECEA-145F-6A96-....-2EAC2A9A1071})
        and keeps the TCS3407 as its default one. q2qfold uses the cover one while the phone is folded.

The output is not signed: sign it (test certificate) before installing it over the BSP file of the qcSensors package.

Usage: python make_qcsensors_q2q.py <bsp>/Drivers/Sensors/SSC/qcSensors.dll <output.dll>
"""
import hashlib
import sys

BSP_SHA256 = '49909481b81e7bbf718ee8cf31057882432d0701e3f52fe2a07bab457894a9ec'
OUT_SHA256 = '182dbac02d3df1a563d31b56670aaa26bc1cc854f53f2dee42b6aa7d51e11396'
# (file offset, BSP bytes, q2q bytes)
PATCHES = (
    (0x000178, '93f0', '438c'),                                        # PE checksum (of v4)
    (0x000230, '0cdc', '00de'),                                        # v6: .text VirtualSize 0x15dc0c -> 0x15de00
    (0x00fb64, 'a10d0054', '1f2003d5'),                                # v2
    (0x0122bc, '1df2ff97', '552f0594'),                                # v6: bl 0xf730 -> bl 0x15ec10
    (0x01b24c, '4802', '8800'),                                        # v6: "xyz" built-in type 0x12 -> 4 (ambient light)
    (0x0474a0, '080080521f010071c1f6ff54', 'a80f40f91fe100b91fe500b9'),
    (0x047848, '080080521f010071c1f6ff54', 'e80b40f949068052090d01b9'),  # v4: MinimumDataInterval_Ms = 50
    (0x05eb6c, '28', '08'),
    (0x06079c, '28', '08'),
    (0x08ce40, 'a1000054', '05000014'),                                # v3: proximity events accepted
    (0x08cf61, '834039ec030c2a', '2b40f98c1140b9'),
    (0x08e648, '28', '08'),
    (0x15e010, '00' * 78,                                              # v6 routine (VA 0x15ec10) + its two SUID constants
     '090200583f0009eba1010054e90100580abc40925f0109eb21010054490c40f93f3d00f1c8000054'
     '092f8f52490fa072490000b9690080d2490800f9b9c2fa17966a5f14eaec954771109a2aac2e'),
)


def main():
    if len(sys.argv) != 3:
        raise SystemExit(__doc__)
    raw = bytearray(open(sys.argv[1], 'rb').read())
    if hashlib.sha256(raw).hexdigest() != BSP_SHA256:
        raise SystemExit('input is not the BSP qcSensors.dll ' + BSP_SHA256[:8])
    for off, old, new in PATCHES:
        old, new = bytes.fromhex(old), bytes.fromhex(new)
        if raw[off:off + len(old)] != old or len(old) != len(new):
            raise SystemExit('unexpected bytes at 0x%x' % off)
        raw[off:off + len(new)] = new
    if hashlib.sha256(raw).hexdigest() != OUT_SHA256:
        raise SystemExit('output hash mismatch')
    open(sys.argv[2], 'wb').write(raw)
    print('written', sys.argv[2], OUT_SHA256[:8], '(unsigned)')


if __name__ == '__main__':
    main()
