"""Idle interrupt sources of an isr.etl (q2q-isr.wprp kernel trace of the stress/perf kits) on the PC (2026-12-14).

usage: analyze_q2q_isr.py <isr.etl | dump.csv> [more ...]
Dumps the trace with xperf (Windows Performance Toolkit) next to a temp file, then per trace:
  * interrupts per vector (rate, ISR module, burst shape: size / period of groups closer than 3 ms)
  * DPCs per routine module
  * modules seen in the sampled stacks of bursts of the given vectors (who drives them)
  * idle-state entries and the rough interrupt total per second
Known q2q vectors (spa2, daily 2026-12-14): 2050 inner touch SPI GPI, 2075 I2C8 (q2qbatt VBS0), 2846 dxgkrnl vsync,
2816 storport UFS, 2331 qcuart, 2563 sensors IPC. Read only.
"""
import bisect
import collections
import subprocess
import sys
import tempfile
from pathlib import Path

XPERF = Path('C:/Program Files (x86)/Windows Kits/10/Windows Performance Toolkit/xperf.exe')
WATCH = ('2050', '2075', '2053', '2563')


def dump(path):
    path = Path(path)
    if path.suffix.lower() == '.csv':
        return path
    out = Path(tempfile.gettempdir()) / ('q2qisr-%s.csv' % abs(hash(str(path.resolve()))))
    subprocess.run([str(XPERF), '-i', str(path), '-o', str(out)], check=True, capture_output=True)
    return out


def analyze(csv):
    imgs, ints, isrmod, dpcs, stacks = [], collections.defaultdict(list), {}, collections.Counter(), collections.defaultdict(list)
    idle = 0
    t0 = t1 = None
    for line in open(csv, errors='replace'):
        p = [x.strip() for x in line.split(',')]
        if len(p) < 3 or p[1] == 'TimeStamp':
            continue
        t = p[0]
        if t in ('I-DCStart', 'I-Start'):
            try:
                imgs.append((int(p[3], 16), int(p[4], 16), p[8].strip('"').split('\\')[-1]))
            except (ValueError, IndexError):
                pass
            continue
        try:
            ts = int(p[1])
        except ValueError:
            continue
        if t == 'Interrupt':
            ints[p[4]].append(ts)
            isrmod[p[4]] = p[8].split('!')[0]
        elif t == 'DPC':
            dpcs[p[4]] += 1
        elif t == 'Stack':
            stacks[ts].append(int(p[4], 16))
        elif t == 'IDLE_EVENT_ENTER':
            idle += 1
        else:
            continue
        t0 = ts if t0 is None else min(t0, ts)
        t1 = ts if t1 is None else max(t1, ts)
    imgs.sort()
    bases = [b for b, _, _ in imgs]

    def mod(a):
        i = bisect.bisect_right(bases, a) - 1
        return imgs[i][2] if i >= 0 and a < imgs[i][1] else '?'

    span = max((t1 - t0) / 1e6, 1e-6)
    print('trace span %.1f s, interrupts %d (%.0f/s), idle entries %d (%.0f/s)' % (span, sum(map(len, ints.values())),
          sum(map(len, ints.values())) / span, idle, idle / span))
    dm = collections.Counter()
    for a, n in dpcs.items():
        dm[mod(int(a, 16))] += n
    print('DPC by module:', ', '.join('%s %.0f/s' % (m, n / span) for m, n in dm.most_common(8)))
    stack_ts = sorted(stacks)
    for v, a in sorted(ints.items(), key=lambda kv: -len(kv[1]))[:12]:
        bursts, cur = [], [a[0], a[0], 1]
        for t in a[1:]:
            if t - cur[1] < 3000:
                cur[1] = t
                cur[2] += 1
            else:
                bursts.append(cur)
                cur = [t, t, 1]
        bursts.append(cur)
        sizes = collections.Counter(b[2] for b in bursts).most_common(3)
        per = sorted(bursts[i + 1][0] - bursts[i][0] for i in range(len(bursts) - 1))
        p50 = per[len(per) // 2] / 1000 if per else 0
        line = 'vector %s %-16s %6.1f/s  bursts %d sizes %s period p50 %.1f ms' % (v, isrmod[v], len(a) / span, len(bursts), sizes, p50)
        if v in WATCH:
            c = collections.Counter()
            for w0, w1, _ in bursts:
                i = bisect.bisect_left(stack_ts, w0 - 2000)
                while i < len(stack_ts) and stack_ts[i] <= w1 + 500:
                    c.update(set(mod(x) for x in stacks[stack_ts[i]]))
                    i += 1
            drivers = [m for m, _ in c.most_common(30) if m.lower().startswith(('q2q', 'qc', 'spbcx')) or m.endswith('.sys') and m.lower() not in ('ntoskrnl.exe', 'wdf01000.sys', 'hal.dll')][:6]
            line += '  stacks: ' + ', '.join(drivers)
        print(line)


def main():
    for arg in sys.argv[1:]:
        print('==', arg)
        analyze(dump(arg))


if __name__ == '__main__':
    main()
