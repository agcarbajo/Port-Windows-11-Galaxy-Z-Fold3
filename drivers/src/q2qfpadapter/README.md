# q2qfpadapter (WinBio adapters for the side fingerprint sensor, GPL-2.0-only)

Works with Windows Hello (tested by the user, 2026-12-13): enrollment from Settings, unlock with every enrolled finger, other
fingers rejected. Needs a Windows account with a PIN, the boot task `services/Q2qFpSecure` and `drivers/src/q2qspss` (see
`research/fingerprint.md`).

- `q2qfpadapter.c`: WinBio sensor and engine adapter, interface version 3.0. Capture, templates and matching happen inside the
  Samsung trusted app `securefp` (TrustZone). The adapter drives its command sequence and waits for the sensor interrupt
  through the `q2qfp` driver. The WinBio database (Microsoft storage adapter) only keeps small records
  `{magic, TA biometric index}`; the TA's wrapped data stays in `C:\ProgramData\q2qfp`.
- `q2qfp_flow.c`: the TA command loop, modelled on the Android HAL:
  - every `*_do` returns an opcode, which is passed back on the next call;
  - 4 = wait for the interrupt.
  - Every step is logged to `C:\ProgramData\q2qfp\adapter.log`.
- `q2qfp_secure.c`: the secure start-up (keymaster64 start-up, credentials 0/1/11 from the K250A) used by `q2q_fptest secure`, which the boot task `services/Q2qFpSecure` runs once per boot. The adapter does not run it (inside the biometric service it made `wbiosrvc.dll` fail); it only reads the volatile marker `HKLM\SOFTWARE\q2qfp\Boot\SecureReady`.
- `q2qfp_ta.c`: TA client through the Qualcomm TrEE driver. The app is registered as a QcTrEE `AdditionalSecureServices` entry
  and opened through the device interface of its TrEE child (interface class = service GUID); see `research/fingerprint.md`. Requests go through `IOCTL_TR_EXECUTE_FUNCTION` (`trustedrt.h`);
  `FunctionCode` 0 is "send".
- `q2qfp_key.c`: the session key chain the Android HAL runs before every enroll or identify: Samsung keymaster `skeymast` →
  `authhat` → `securefp`.
- `q2qfp_gk.c`: Gatekeeper client for `skeymast` (enroll and verify of the adapter's own password, ASN.1 messages framed as
  `[u64 length][DER]`). It mints the hardware auth token (69 bytes) that `securefp` needs before an enrollment, and delivers
  it with the app's `hat_op` command. It uses its own Gatekeeper user id, never the phone owner's. The challenge comes from
  the app's pre-enroll control command (cmd 12, op 0x2b) and is the big-endian value of the 8 bytes it returns.
- Every `securefp` command checks the exact request and response lengths and answers 0x33 otherwise (cmd 19 0x40/0x80,
  `hat_op` 0x480/0x440 with the token at +4, control 0xfa140/0xfa040). The control command reads the output length from the
  response buffer, so QcTrEE must hand the caller's response to the app: `tools/fingerprint/build_q2qtree_mdtlen.py` (v3).
- `q2q_fptest.c`: bench client of the TA (type check, prepare, enroll/identify probes, raw commands; `getk` key chain,
  `gk` Gatekeeper token without a finger, `full` enroll + identify with the finger).
- `q2q_wbtest.c`: WinBio client check (unit list, identify with a timeout).
- `q2qfp_ese.c`: client of the K250A secure element through `q2qese.sys` (ISO 7816-3 T=1, `SECURE_NVM` applet, challenge and
  authenticated GET). `q2q_fptest hvrestore` restores the HwVault credentials 0, 1 and 11 from it (HwVault 0x2714 signs the
  request, 0x2715 verifies and caches), as One UI does at boot.
- `q2q_fptest kminit`: keymaster64 start-up (0x200, 0x207, 0x20d DMA bind, 0x215, 0x3121, 0x2116 CONFIGURE), needed before
  credential 11 can be unwrapped through the SPU.
- The TA image is OEM firmware. It is not part of this repository; take it from your own device's firmware.

Since `0.4.0` (2026-12-16): `q2qfp_flow.c` sends `TA_IDENTIFY_INIT` in up to 4 chunks (`0x258000` bytes total, matching the Android HAL) so multiple templates exceeding `0x96000` bytes do not truncate, validates the 12-byte template header on load and update, and writes updated templates atomically (`.new` + readback + `.prev` backup/recovery).
