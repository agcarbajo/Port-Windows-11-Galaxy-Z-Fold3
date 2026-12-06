"""q2qapr capture analysis (2026-12-06, microphone front): raw 48 kHz mono s16le PCM from q2qapr (ASMREAD) -> WAV next to it,
plus level per 100 ms window (RMS dBFS, peak) and the share of exactly-zero samples.
usage: q2qapr_pcm.py <capture.pcm> [rate]"""
import math
import struct
import sys
import wave


def main():
    path = sys.argv[1]
    rate = int(sys.argv[2]) if len(sys.argv) > 2 else 48000
    raw = open(path, 'rb').read()
    n = len(raw) // 2
    s = struct.unpack('<%dh' % n, raw[:n * 2])
    with wave.open(path.rsplit('.', 1)[0] + '.wav', 'wb') as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(rate)
        w.writeframes(raw[:n * 2])
    zeros = sum(1 for v in s if v == 0)
    print('samples %d (%.2f s), zero %.1f %%, min %d max %d' % (n, n / rate, 100.0 * zeros / max(n, 1), min(s), max(s)))
    win = rate // 10
    for i in range(0, n - win + 1, win):
        blk = s[i:i + win]
        ms = sum(v * v for v in blk) / win
        rms = math.sqrt(ms)
        print('%6.1f s  rms %8.1f (%6.1f dBFS)  peak %5d' % (i / rate, rms, 20 * math.log10(rms / 32768) if rms else -999, max(abs(v) for v in blk)))


if __name__ == '__main__':
    main()
