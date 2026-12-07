"""Real-sound check of a q2qapr capture (2026-12-07, microphone front, ap18b): the PCM of script ap17/ap18 is a DMIC1/3/5 sweep
(10 reads of 20 ms each, 960 samples per read) followed by DMIC1 only. Per microphone section: level per 100 ms window (5 reads), with
the first 4 reads after each mux change left out (HPF settling). Prints quiet (10th percentile) and loud (90th percentile / max) windows
and the windows above 3x the quiet rms, so silence and stimulus windows can be compared inside one capture.

usage: q2qapr_sound.py <capture.pcm> [<capture.pcm> ...]
"""
import math
import struct
import sys

READ = 960
SECTIONS = (('DMIC1-sweep', 0, 10), ('DMIC3-sweep', 10, 20), ('DMIC5-sweep', 20, 30), ('DMIC1', 30, None))


def windows(s, first, last, per=5, skip=4):
    out = []
    r = first + skip
    while r + per <= last:
        blk = s[r * READ:(r + per) * READ]
        out.append((r, math.sqrt(sum(v * v for v in blk) / len(blk)), max(abs(v) for v in blk)))
        r += per
    return out


def pct(vals, p):
    v = sorted(vals)
    return v[min(len(v) - 1, int(p * (len(v) - 1) + 0.5))]


def main():
    for path in sys.argv[1:]:
        raw = open(path, 'rb').read()
        n = len(raw) // 2
        s = struct.unpack('<%dh' % n, raw[:n * 2])
        reads = n // READ
        zeros = sum(1 for v in s if v == 0)
        print('%s: %d samples, %d reads (%.2f s), zero %.1f %%' % (path, n, reads, n / 48000.0, 100.0 * zeros / max(n, 1)))
        for name, a, b in SECTIONS:
            b = reads if b is None else min(b, reads)
            w = windows(s, a, b)
            if not w:
                continue
            rms = [x[1] for x in w]
            q = pct(rms, 0.10)
            loud = [x for x in w if x[1] > 3 * q]
            print('  %-12s %3d win  rms quiet(p10) %7.1f median %7.1f loud(p90) %7.1f max %7.1f | peak p10 %5d max %5d | windows >3x quiet: %d'
                  % (name, len(w), q, pct(rms, 0.5), pct(rms, 0.9), max(rms), pct([x[2] for x in w], 0.1), max(x[2] for x in w), len(loud)))
            if name == 'DMIC1':
                line = ' '.join('%d' % round(x[1]) for x in w)
                print('    rms per 100 ms: ' + line)


if __name__ == '__main__':
    main()
