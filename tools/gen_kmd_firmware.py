"""Generate the firmware include files the Q2qA660Pnp sources need, from the user's own files.

The Qualcomm firmware is not redistributed. Take the files from your phone or the BSP:

  a660_gmu.bin         /vendor/firmware/a660_gmu.bin                (55256 bytes)
  a660_sqe.fw          /vendor/firmware/a660_sqe.fw                 (40496 bytes)
  qcdxkmbase8350.bin   BSP: Drivers/Graphics/DXKM/qcdxkmbase8350.bin

Usage:
  python gen_kmd_firmware.py --gmu a660_gmu.bin --sqe a660_sqe.fw --qcdxkm qcdxkmbase8350.bin --out ..\\src\\q2qa660

Writes fw_gmu_firmware.inc, fw_gmu_code.inc, fw_sqe.inc and fw_g1md_f0.inc next to the sources.
The inputs are checked against the hashes of the versions the driver was built and tested with.
"""
import argparse
import hashlib
import struct
from pathlib import Path

import aeob

GMU_SHA = '6bb9360a1601253a86ee3ae1b9b916f5f1832a72d55e9b8573567f1740c94e2b'
SQE_SHA = 'f911a4badf7b56719cb130492bc39f9edb85335f54e8b4983b5c67eb9e6204bb'
QCDXKM_SHA = '13ede4df11ecc78866c20efd59d111d817df12b9048c3555e459153f3f9c9189'
GMU_CODE_SHA = 'b050be25c1cc5e0920904375e4f14af988bc6fc572d032dd9e604413faf8f20e'


def check(path, want):
    data = Path(path).read_bytes()
    got = hashlib.sha256(data).hexdigest()
    if got != want:
        raise SystemExit(f'{path}: sha256 {got}, expected {want}')
    return data


def g1md_f0(path):
    """G1MD component of the Qualcomm display KMD with INIT_FSTATE and PRELOAD_FSTATE set to F0."""
    _, _, methods = aeob.load(Path(path), 'G1MD')
    _, args, orig = methods[0]
    comp = args[0][1][3][1]
    if comp[0][1] != 'COMPONENT' or comp[1][1] != 1 or comp[4][1][0][1] != 'INIT_FSTATE' \
            or comp[5][1][0][1] != 'PRELOAD_FSTATE':
        raise SystemExit('unexpected G1MD component structure')
    comp[4][1][1] = (0, 0, 8)
    comp[5][1][1] = (0, 0, 8)
    body = aeob.ser_args(args)
    blob = struct.pack('<4sII', b'AeoB', 12 + len(body), len(args)) + body
    diffs = [i for i in range(len(orig)) if orig[i] != blob[i]]
    if len(blob) != 2072 or diffs != [1123, 1158]:
        raise SystemExit('G1MD payload must differ from the original only at INIT_FSTATE and PRELOAD_FSTATE')
    return blob


def write(out, name, data):
    rows = [','.join(str(b) for b in data[i:i + 32]) for i in range(0, len(data), 32)]
    (out / name).write_text(',\n'.join(rows) + '\n', encoding='ascii')
    print(name, len(data), 'bytes')


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--gmu', required=True)
    ap.add_argument('--sqe', required=True)
    ap.add_argument('--qcdxkm', required=True)
    ap.add_argument('--out', required=True)
    a = ap.parse_args()
    out = Path(a.out)
    gmu = check(a.gmu, GMU_SHA)
    sqe = check(a.sqe, SQE_SHA)
    check(a.qcdxkm, QCDXKM_SHA)
    code = gmu[684:684 + 54476]
    if hashlib.sha256(code).hexdigest() != GMU_CODE_SHA:
        raise SystemExit('GMU code block mismatch')
    write(out, 'fw_gmu_firmware.inc', gmu)
    write(out, 'fw_gmu_code.inc', code)
    write(out, 'fw_sqe.inc', sqe[4:])
    write(out, 'fw_g1md_f0.inc', g1md_f0(a.qcdxkm))


if __name__ == '__main__':
    main()
