"""Buffer-seam metric (2026-12-07, microphone front): per phase of a period, mean |x[n]-x[n-1]| (each difference clipped at
4x the file median so a few loud transients do not dominate) over the file mean. A clean stream gives ~1 at every phase; a buffer
seam gives a peak at one phase (960 samples = 20 ms at 48 kHz). Prints max/median phase ratio per period.
usage: q2q_seam.py <file.pcm|file.wav> [skip_samples]"""
import struct
import sys
import wave


def load(path):
    if path.lower().endswith('.wav'):
        w = wave.open(path)
        d = w.readframes(w.getnframes())
    else:
        d = open(path, 'rb').read()
    return struct.unpack('<%dh' % (len(d) // 2), d[:len(d) // 2 * 2])


def main():
    s = load(sys.argv[1])
    s = s[int(sys.argv[2]) if len(sys.argv) > 2 else 0:]
    d = [abs(s[i] - s[i - 1]) for i in range(1, len(s))]
    med = sorted(d)[len(d) // 2] or 1
    d = [min(v, 4 * med) for v in d]
    mean = sum(d) / len(d)
    out = []
    for per in (480, 960, 1920):
        prof = [sum(d[k] for k in range(ph, len(d), per)) / len(range(ph, len(d), per)) / mean for ph in range(per)]
        best = max(range(per), key=lambda i: prof[i])
        out.append('%d: max %.2f @%d (median phase %.2f)' % (per, prof[best], best, sorted(prof)[per // 2]))
    print(sys.argv[1].replace(chr(92), '/').split('/')[-1], 'n', len(s), ' | '.join(out))


if __name__ == '__main__':
    main()
