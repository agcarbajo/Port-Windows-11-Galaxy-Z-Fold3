"""prov24c (2026-12-15, bootrdy): prov24b with the QMI service wait of the post-SSR re-open back to the stock 25 s. Host only.

Why (minidumps backups/bootrdy-minidumps-20261215, walked with scripts/q2q_minidump_stack.py and the local ntkrnlmp/Wdf01000
symbols): every modem failure of 2026-12-15 (br4, br5, br7) ended in a bugcheck at the restart, with the same QBI task-thread path
  qbi_task_run -> qbi_qmi_proc_modem_restart_cb -> qbi_qmi_ssr_handler -> qbi_qmi_internal_mbim_open -> qbi_msg_handle_open
  -> qbi_msg_send_open_done -> qbi_hc_tx -> filter tx (0x5700: the host callback + context registered by the adapter through the
  filter's query interface, 0x4440) -> qcmbbnetadapter8350 indication path (0xbad0) -> WdfWaitLockAcquire on the adapter context
br4: 0x10D WDF_VIOLATION 5 (invalid handle, type 0x1023, from imp_WdfWaitLockAcquire); br5: 0x7E 80000003 in
KeCheckStackAndTargetAddress (indirect call through a freed function pointer of the same context). The adapter never unregisters
from the filter, so QBI's MBIM_OPEN response reaches a NetAdapter context that was already freed.
How the window opens: after the modem failure (AMSSRestartEnabled 0: the modem never comes back in that boot), the SSR handler
re-opens the QMI clients and waits for each service with qbi_qmi_wait_for_svc_then_get_info, whose timeout prov22f raised from 25 s
to 180 s (literal 0xf3b0). During that wait QBI answers nothing; the MBB device was stopped ~94 s after the failure (br5/br7 poll:
'MBB present (was started)' at 144-147 s), and the open response goes out after the teardown (at the restart). With the stock 25 s
the response reaches the live adapter (behaviour before 2026-12-14: no data until the next boot, no bugcheck). No boot with the
180 s wait got the modem back (all three failures of 2026-12-15 stayed AMSS problem 43 to the end).

Change: the 8-byte literal at RVA 0xf3b0 = -1800000000 (180 s) -> -250000000 (25 s, the stock value). Nothing else; re-signed with the
project test certificate, PE checksum fixed.
"""
from datetime import datetime, timezone
import hashlib
import json
from pathlib import Path
import struct
import subprocess
import sys

import pefile

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'scripts'))
import build_q2qbatt as base  # noqa: E402  (SIGNTOOL, THUMBPRINT)

SRC = ROOT / 'build/q2q-mbbfilter-prov24b-20261214T085454Z/qcmbbnetadapterfilter8350.sys'
SRC_SHA = 'ae587aabe47f32d2e9e05fdd092977010c95a098102dab8fe54702cdb2f0b13b'
LIT = 0xf3b0


def main():
    raw = bytearray(SRC.read_bytes())
    if hashlib.sha256(raw).hexdigest() != SRC_SHA:
        raise SystemExit('source is not prov24b')
    pe = pefile.PE(data=bytes(raw), fast_load=True)
    off = pe.get_offset_from_rva(LIT)
    if struct.unpack_from('<q', raw, off)[0] != -1800000000:
        raise SystemExit('literal at 0xf3b0 is not the prov22f 180 s value')
    struct.pack_into('<q', raw, off, -250000000)
    target = ROOT / 'build' / ('q2q-mbbfilter-prov24c-' + datetime.now(timezone.utc).strftime('%Y%m%dT%H%M%SZ'))
    target.mkdir()
    out = target / 'qcmbbnetadapterfilter8350.sys'
    out.write_bytes(bytes(raw))
    subprocess.run([str(base.SIGNTOOL), 'sign', '/fd', 'SHA256', '/sha1', base.THUMBPRINT, str(out)], check=True, capture_output=True)
    subprocess.run([sys.executable, str(ROOT / 'scripts/pe_checksum.py'), str(out), '--fix'], check=True, capture_output=True)
    final = out.read_bytes()
    chk = pefile.PE(data=final, fast_load=True)
    if struct.unpack_from('<q', final, chk.get_offset_from_rva(LIT))[0] != -250000000:
        raise SystemExit('literal not in place after signing')
    sha = hashlib.sha256(final).hexdigest()
    (target / 'manifest.json').write_text(json.dumps(dict(
        state='built-signed-not-installed', base=str(SRC.relative_to(ROOT)), base_sha256=SRC_SHA, sys_sha256=sha,
        patches=[dict(rva=hex(LIT), why='qbi_qmi_wait_for_svc_then_get_info timeout 180 s -> 25 s (stock): no MBIM_OPEN response '
                                        'after the adapter teardown when a failed modem never comes back (bootrdy 2026-12-15)')]),
        indent=2), encoding='utf-8')
    print(target)
    print(sha)


if __name__ == '__main__':
    main()
