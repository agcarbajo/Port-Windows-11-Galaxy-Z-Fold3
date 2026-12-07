"""ap16 (2026-12-07, microphone front): PEP resource file for \_SB.ADSP = the BSP RADS.bin (978e4812) plus PMIC votes for the
pm8350c rails that Android keeps always-on WITHOUT any consumer, the candidates for the DMIC supply.

Evidence:
  - Android ground truth (logs/android-mic-20261207, s1): AudioRecord MIC gives real level; NO regulator changes state while
    recording (/sys/class/regulator); the DMIC route is the same as q2qapr's (DMIC1 -> TX DEC0 -> TX_CDC_DMA_TX_3).
  - Enabled in Android with no consumer (consumers.txt): pm8350c_l12 1.8 V (rpmh ldoc12), pm8350c_l9 2.9 V (ldoc9), both
    regulator-always-on in the DT (firmware/dt/q2q-bitj-merged.dts 3961-3980, 4019-4038; init-mode 4 = HPM), and the s2mpb02 BB/L12/L18
    (I2C, not RPMh). Windows: q2qapr ap11-ap15, the DMIC clock reaches the pad and the data pad stays 0.
  - PPP_RESOURCE_ID_LDO9_C / LDO12_C are in this phone's DSDT PEP resource list; ldoc9 / ldoc12 are in its cmd-db (ipa10-CmdDb.bin).
Form: as scripts/build_q2q_rscs_l2.py (sns13, proven: pm8350c L2 READY/EN at 1800 mV): PMICVREGVOTE {id, 1, uV, 1, 7, 0} in every
PSTATE (0, 1, 2), because qcsubsys leaves PSTATE 0 ~0.4 s after the load (sns12). --rails picks the votes (default l12,l9).
Output: build/q2q-rads-micvdd-<stamp>/{RADS.bin, manifest.json}; the hook ships it as RADS.bin (adsp-arm-c3 points the volatile
Resources\BinaryPath of the ADSP at the hook copy). Writes nothing to the phone.
"""
import hashlib
import importlib.util
import json
import sys
from datetime import datetime, timezone
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SRC = ROOT / 'src/windows_oem_samsung_q2q/Extensions/Subsystems/Audio/RADS.bin'
SRC_SHA = '978e4812fe4625158657f345f2688ba39382b689783981e0636563c486026088'
RAILS = {'l12': ('PPP_RESOURCE_ID_LDO12_C', 1800000), 'l9': ('PPP_RESOURCE_ID_LDO9_C', 2900000)}
spec = importlib.util.spec_from_file_location('aeob', ROOT / 'scripts/build_q2q_pep_ipa_srdl.py')
aeob = importlib.util.module_from_spec(spec)
spec.loader.exec_module(aeob)
sha = lambda b: hashlib.sha256(b).hexdigest()  # noqa: E731


def vote(rid, uv, w):
    return ('p', [('s', 'PMICVREGVOTE', None), ('p', [('s', rid, None)] + [('i', v, w) for v in [1, uv, 1, 7, 0]], None)], None)


def main():
    rails = sys.argv[sys.argv.index('--rails') + 1].split(',') if '--rails' in sys.argv else ['l12', 'l9']
    old = SRC.read_bytes()
    if sha(old) != SRC_SHA or aeob.encode(aeob.decode(old)) != old:
        raise SystemExit('RADS.bin changed or round trip not exact')
    tree = aeob.decode(old)
    want = [aeob.plain(x) for x in tree]
    if len(tree) != 1 or want[0][0] != 'DEVICE' or want[0][2] != r'\_SB.ADSP' or want[0][3][0] != 'COMPONENT':
        raise SystemExit('unexpected RADS layout')
    dev = tree[0][1]
    comp = dev[3][1]
    w = dev[1][2]
    done = []
    for i, node in enumerate(comp):
        p = aeob.plain(node)
        if isinstance(p, list) and p[0] == 'PSTATE':
            if any(isinstance(x, list) and x[0] == 'PMICVREGVOTE' for x in p):
                raise SystemExit('a PMIC vote is already there')
            for r in rails:
                node[1].append(vote(*RAILS[r], w))
                want[0][3][i].append(aeob.plain(vote(*RAILS[r], w)))
            done.append(p[1])
    if done != [0, 1, 2]:
        raise SystemExit('PSTATEs not 0, 1, 2: %r' % done)
    new = aeob.encode(tree)
    if [aeob.plain(x) for x in aeob.decode(new)] != want:
        raise SystemExit('new file does not decode to the original plus exactly the added votes')
    out = ROOT / 'build' / ('q2q-rads-micvdd-' + datetime.now(timezone.utc).strftime('%Y%m%dT%H%M%SZ'))
    out.mkdir()
    (out / 'RADS.bin').write_bytes(new)
    (out / 'manifest.json').write_text(json.dumps(dict(
        state='built-not-applied', source=str(SRC.relative_to(ROOT)), source_sha256=SRC_SHA, sha256=sha(new), length=len(new),
        rails=rails, votes=[aeob.plain(vote(*RAILS[r], w)) for r in rails], on_states=[0, 1, 2],
        tool_sha256=sha(Path(__file__).read_bytes())), indent=2), encoding='utf-8')
    print('RADS-MICVDD', out, len(old), '->', len(new), sha(new)[:8])


if __name__ == '__main__':
    main()
