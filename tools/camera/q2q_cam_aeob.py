"""Decode, inspect, and re-encode Qualcomm Camera AeoB TLV blobs (CAMP_RES, IRS1, IRS2, C1MD, C2MD, SCFG_*).
Format: 'AeoB' (4B) + total_len (u32) + top_count (u32) + sequence of TLV nodes:
  type 0: u64 integer (len=8, or little-endian int)
  type 1: NUL-terminated ASCII string
  type 2: raw buffer
  type 3: nested package of TLV nodes
"""
import re
import struct
import sys
from pathlib import Path


def parse_tlv(data, off, end):
    items = []
    while off < end:
        t, ln = struct.unpack_from('<HH', data, off)
        off += 4
        val = data[off:off + ln]
        off += ln
        if t == 0:
            v = struct.unpack('<Q', val)[0] if ln == 8 else int.from_bytes(val, 'little')
            items.append(('int', ln, v))
        elif t == 1:
            items.append(('str', val.rstrip(b'\0').decode('ascii', 'replace'), val.endswith(b'\0')))
        elif t == 2:
            items.append(('buf', val))
        elif t == 3:
            items.append(('pkg', parse_tlv(val, 0, len(val))))
        else:
            items.append(('raw', t, val))
    return items


def encode_tlv(items):
    parts = []
    for item in items:
        kind = item[0]
        if kind == 'int':
            _, ln, v = item
            payload = struct.pack('<Q', v) if ln == 8 else v.to_bytes(ln, 'little')
            parts.append(struct.pack('<HH', 0, len(payload)) + payload)
        elif kind == 'str':
            _, s, has_nul = item
            payload = s.encode('ascii') + (b'\0' if has_nul else b'')
            parts.append(struct.pack('<HH', 1, len(payload)) + payload)
        elif kind == 'buf':
            payload = item[1]
            parts.append(struct.pack('<HH', 2, len(payload)) + payload)
        elif kind == 'pkg':
            payload = encode_tlv(item[1])
            parts.append(struct.pack('<HH', 3, len(payload)) + payload)
        elif kind == 'raw':
            _, t, payload = item
            parts.append(struct.pack('<HH', t, len(payload)) + payload)
        else:
            raise ValueError('unknown kind: ' + repr(kind))
    return b''.join(parts)


def load_aeob(path):
    raw = Path(path).read_bytes()
    magic, tot, cnt = struct.unpack_from('<4sII', raw, 0)
    if magic != b'AeoB' or tot != len(raw):
        raise ValueError(f'{path}: unexpected header {magic!r} tot={tot} len={len(raw)}')
    items = parse_tlv(raw, 12, len(raw))
    return cnt, items


def save_aeob(items):
    body = encode_tlv(items)
    return struct.pack('<4sII', b'AeoB', 12 + len(body), len(items)) + body


def simplify(node):
    k = node[0]
    if k == 'int':
        return node[2]
    if k == 'str':
        return node[1]
    if k == 'buf':
        return ('BUF', len(node[1]), node[1][:16].hex())
    if k == 'pkg':
        return [simplify(x) for x in node[1]]
    return node


def main():
    root = Path(__file__).resolve().parents[1] / 'src/windows_oem_samsung_q2q/Extensions/Camera'
    for rel in ('ISP/IRS1.bin', 'ISP/IRS2.bin'):
        p = root / rel
        cnt, items = load_aeob(p)
        assert save_aeob(items) == p.read_bytes(), f'round-trip mismatch for {rel}'
        print(f'=== {rel} (cnt={cnt}, roundtrip OK) ===')
        for i, row in enumerate(simplify(items[0])):
            print(f'  IRS[{i:2d}] {row[0]} base=0x{row[1]:08X} size=0x{row[2]:X}')

    for rel in ('Platform/CAMP_RES_MTP.bin', 'Platform/CAMP_PERF_MTP.bin', 'MIPICSI/C1MD.bin', 'ISP/C2MD.bin',
                'RearSensor/CAMS_RES_MTP.bin', 'RearSensor/SCFG_REAR_MTP.bin'):
        p = root / rel
        cnt, items = load_aeob(p)
        assert save_aeob(items) == p.read_bytes(), f'round-trip mismatch for {rel}'
        txt = repr([simplify(x) for x in items])
        clks = sorted(set(re.findall(r"(?:cam_cc|gcc_camera)_[a-z0-9_]+", txt)))
        devs = sorted(set(re.findall(r"\\\\_SB\\.[A-Z0-9_]+", txt)))
        print(f'=== {rel} (cnt={cnt}, {p.stat().st_size}B, roundtrip OK) devs={devs} clks({len(clks)}) ===')
        if clks:
            print('  clks:', ', '.join(clks))
        if 'SCFG' in rel:
            print('  body:', txt[:800])


if __name__ == '__main__':
    main()
