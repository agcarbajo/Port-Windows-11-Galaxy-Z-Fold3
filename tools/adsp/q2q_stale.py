"""Endpoint vs driver comparison (2026-12-07, microphone front, am5/am6): aligns the WASAPI capture (q2q_miccap WAV) with the raw
frames q2qmic copied to WaveRT in the same session (q2qmic-raw-<tag>.pcm) and counts samples that differ, so data read from the ring
before it was written (stale) shows up. gain = the driver's software gain applied after the raw copy (0.1.3: 2).
usage: q2q_stale.py <miccap.wav> <q2qmic-raw.pcm> [gain]"""
import struct
import sys
import wave


def main():
    w = wave.open(sys.argv[1])
    d = w.readframes(w.getnframes())
    wav = struct.unpack('<%dh' % (len(d) // 2), d)
    r = open(sys.argv[2], 'rb').read()
    g = int(sys.argv[3]) if len(sys.argv) > 3 else 1
    raw = [max(-32768, min(32767, g * v)) for v in struct.unpack('<%dh' % (len(r) // 2), r)]
    for start in (10000, 30000, 60000, 120000):
        key = list(wav[start:start + 32])
        idx = [i for i in range(len(raw) - 32) if raw[i:i + 32] == key]
        if idx:
            off = idx[0] - start
            break
    else:
        print('no alignment found (software volume or format conversion?)')
        return
    n = mism = 0
    for k in range(5000, len(wav)):
        if 0 <= k + off < len(raw):
            n += 1
            mism += wav[k] != raw[k + off]
    print('offset %d, compared %d samples, different %d (%.2f %%)' % (off, n, mism, 100.0 * mism / max(n, 1)))


if __name__ == '__main__':
    main()
