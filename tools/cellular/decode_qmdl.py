"""q2q 2026-12-09: modem F3 lines of the SIM/eSIM path from an Android diag_mdlog capture, masked; and the mask file for it.

  decode_qmdl.py mkcfg <out.cfg>
      the diag_mdlog mask file: HDLC-framed requests, the same ones q2qdiag sends under Windows (message masks only):
      7D 05 set all runtime message masks to MED..FATAL (0x1E). No log codes, no events, no NV/EFS/SPC command.
  decode_qmdl.py decode <qsr4 text> <out dir> <raw file> [...]
      HDLC frames (and non-HDLC 7E 01 <len> packets) of .qmdl/.qmdl2 files; DIAG_EXT_MSG 0x79, QSR 0x92, QSR4 0x99 (and the 0x98
      wrapper), decoded with the QShrink 4 text database. Keeps only SIM/slot/eSIM lines (file or text: uim, mmgsdi, gstk, slot,
      esim, euicc, switch, sim_check, lpa, iccid, eid, gpio, uicc, card, pmic), masks every digit run >= 3 and hex run >= 4 that has a
      digit in the message text, writes <out>/modem-uim.txt and summary.txt. It never writes a raw frame or an unmasked line; the
      caller deletes the raw files after it (run_modem_diag.sh does).
"""
import re
import struct
import sys
from collections import Counter
from pathlib import Path

KEEP = re.compile(r'uim|mmgsdi|gstk|slot|esim|euicc|switch|sim_check|lpa|iccid|eid|gpio|uicc|card|pmic', re.I)


def crc16(d):
    c = 0xFFFF
    for b in d:
        c ^= b
        for _ in range(8):
            c = (c >> 1) ^ 0x8408 if c & 1 else c >> 1
    return (~c) & 0xFFFF


def hdlc(body):
    d = body + struct.pack('<H', crc16(body))
    o = bytearray()
    for b in d:
        o += bytes([0x7D, b ^ 0x20]) if b in (0x7E, 0x7D) else bytes([b])
    return bytes(o) + b'\x7e'


def frames(buf):
    """yield (kind, payload): non-HDLC 7E 01 <u16 len> payload 7E, else HDLC frames with a valid CRC."""
    i, n, bad = 0, len(buf), 0
    cur, esc = bytearray(), False
    while i < n:
        if buf[i] == 0x7E and i + 4 <= n and buf[i + 1] == 0x01 and not cur:
            ln = buf[i + 2] | buf[i + 3] << 8
            if i + 4 + ln < n and buf[i + 4 + ln] == 0x7E:
                yield buf[i + 4:i + 4 + ln]
                i += 5 + ln
                continue
        b = buf[i]
        i += 1
        if b == 0x7E:
            if len(cur) > 2 and crc16(bytes(cur[:-2])) == (cur[-2] | cur[-1] << 8):
                yield bytes(cur[:-2])
            elif cur:
                bad += 1
            cur, esc = bytearray(), False
        elif esc:
            cur.append(b ^ 0x20)
            esc = False
        elif b == 0x7D:
            esc = True
        else:
            cur.append(b)
    frames.bad = bad


def load_qdb(path):
    q = {}
    t = Path(path).read_text('utf-8', 'replace')
    k = t.find('<Content>')
    for line in t[k if k >= 0 else 0:].splitlines():
        if line[:1].isdigit():
            f = line.split(':', 5)
            if len(f) == 6:
                try:
                    q[int(f[0])] = (int(f[1]), int(f[2]), int(f[3]), f[4], f[5])
                except ValueError:   # Qtrace-format and empty entries: skipped, as the lenient C loader ignores them
                    pass
    return q


SPEC = re.compile(r'%([-+ #0]*)(\d*)(?:\.(\d+))?(ll|l|h|hh|z|j|t)?([diuxXocsp%])')


def fmt_args(fmt, args):
    it = iter(args)

    def one(m):
        c = m.group(5)
        if c == '%':
            return '%'
        v = next(it, 0)
        if m.group(4) == 'll':
            v |= next(it, 0) << 32
        if c in 'di':
            v = v - (1 << 32) if v >= 1 << 31 and m.group(4) != 'll' else v
            return str(v)
        if c in 'uo':
            return str(v)
        if c in 'xX':
            return format(v, c)
        if c == 'p':
            return hex(v)
        if c == 'c':
            return chr(v) if 32 <= v < 127 else '?'
        return '<s>'
    try:
        return SPEC.sub(one, fmt)
    except Exception:
        return fmt


def mask(s):
    s = re.sub(r'[^\x20-\x7e]', '.', s)
    s = re.sub(r'(?<![G-Zg-z])[0-9A-Fa-f]*\d[0-9A-Fa-f]*', lambda m: '#' * len(m.group()) if (len(m.group()) >= 4) else m.group(), s)
    return re.sub(r'\d{3,}', lambda m: '#' * len(m.group()), s)


def decode(qdb, out, raws):
    q = load_qdb(qdb)
    lines, cmd, files, unknown, total, bad = [], Counter(), Counter(), 0, 0, 0
    ts0 = None
    for raw in raws:
        buf = Path(raw).read_bytes()
        if str(raw).lower().endswith('.qmdl2') and len(buf) >= 4:   # qmdl2: <u32 header length> header, then the frames
            hl = struct.unpack_from('<I', buf)[0]
            if 4 <= hl <= 65536 and hl < len(buf):
                buf = buf[hl:]
        for f in frames(buf):
            if not f:
                continue
            if f[0] == 0x98 and len(f) > 8:
                f = f[8:]
            cmd[f[0]] += 1
            rec = None
            if f[0] == 0x79 and len(f) >= 20:
                na = f[2]
                ts, line, ssid, _m = struct.unpack_from('<QHHI', f, 4)
                o = 20 + na * 4
                if o <= len(f) and na <= 32:
                    args = list(struct.unpack_from('<%dI' % na, f, 20))
                    rest = f[o:].split(b'\0')
                    rec = (ts, rest[1].decode('ascii', 'replace') if len(rest) > 1 else '?', line, rest[0].decode('ascii', 'replace'), args)
            elif f[0] == 0x92 and len(f) >= 24:
                na = f[2]
                ts, line, ssid, _m, h = struct.unpack_from('<QHHII', f, 4)
                if na <= 32 and 24 + na * 4 <= len(f):
                    e = q.get(h)
                    rec = (ts, e[3], line, e[4], list(struct.unpack_from('<%dI' % na, f, 24))) if e else None
            elif f[0] == 0x99 and len(f) >= 18:
                na, asz = f[2] >> 4, f[2] & 0xF
                ts, h = struct.unpack_from('<QI', f, 4)
                if 18 + na * asz == len(f) and asz <= 4:
                    args = [int.from_bytes(f[18 + i * asz:18 + (i + 1) * asz], 'little') for i in range(na)]
                    e = q.get(h)
                    rec = (ts, e[3], e[2], e[4], args) if e else None
            if f[0] in (0x79, 0x92, 0x99):
                total += 1
                if rec is None:
                    unknown += 1
                    continue
                ts, fn, line, fmt, args = rec
                files[fn] += 1
                if not (KEEP.search(fn) or KEEP.search(fmt)):
                    continue
                ts0 = ts0 or ts
                mt = ((ts >> 16) - (ts0 >> 16)) * 1.25 / 1000.0
                lines.append('mt=%.4f %s:%d %s' % (mt, fn, line, mask(fmt_args(fmt, args))))
        bad += getattr(frames, 'bad', 0)
    out = Path(out)
    out.mkdir(parents=True, exist_ok=True)
    (out / 'modem-uim.txt').write_text('\n'.join(lines) + '\n', 'ascii', 'replace')
    with open(out / 'summary.txt', 'w') as s:
        s.write('raw files %d; frames per command %s; messages %d, undecoded %d, crc-bad %d; kept %d lines; qdb %d entries\n'
                % (len(raws), dict((hex(k), v) for k, v in sorted(cmd.items())), total, unknown, bad, len(lines), len(q)))
        s.write('top files: %s\n' % ', '.join('%s %d' % kv for kv in files.most_common(40)))
    print('kept %d of %d messages (%d undecoded)' % (len(lines), total, unknown))


def main():
    if len(sys.argv) == 3 and sys.argv[1] == 'mkcfg':
        Path(sys.argv[2]).write_bytes(hdlc(bytes([0x7D, 0x05, 0x00, 0x00, 0x1E, 0x00, 0x00, 0x00])))
        return
    if len(sys.argv) >= 5 and sys.argv[1] == 'decode':
        return decode(sys.argv[2], sys.argv[3], sys.argv[4:])
    raise SystemExit(__doc__)


if __name__ == '__main__':
    main()
