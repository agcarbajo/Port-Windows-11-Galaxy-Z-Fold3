# q2qfpadapter (WinBio adapters for the side fingerprint sensor, GPL-2.0-only)

Work in progress: tested on the phone up to the WinBio unit (the app loads, the sensor answers, Windows lists the reader); enrollment not tested yet.

- `q2qfpadapter.c`: WinBio sensor and engine adapter, interface version 3.0. Capture, templates and matching happen inside the
  Samsung trusted app `securefp` (TrustZone). The adapter drives its command sequence and waits for the sensor interrupt
  through the `q2qfp` driver. The WinBio database (Microsoft storage adapter) only keeps small records
  `{magic, TA biometric index}`; the TA's wrapped data stays in `C:\ProgramData\q2qfp`.
- `q2qfp_flow.c`: the TA command loop, modelled on the Android HAL:
  - every `*_do` returns an opcode, which is passed back on the next call;
  - 4 = wait for the interrupt.
  - Every step is logged to `C:\ProgramData\q2qfp\adapter.log`.
- `q2qfp_ta.c`: TA client through the Qualcomm TrEE driver. The app is registered as a QcTrEE `AdditionalSecureServices` entry
  and opened through the device interface of its TrEE child (interface class = service GUID); see `research/fingerprint.md`. Requests go through `IOCTL_TR_EXECUTE_FUNCTION` (`trustedrt.h`);
  `FunctionCode` 0 is "send".
- `q2q_fptest.c`: bench client of the TA (type check, prepare, enroll/identify probes, raw commands).
- `q2q_wbtest.c`: WinBio client check (unit list, identify with a timeout).
- The TA image is OEM firmware. It is not part of this repository; take it from your own device's firmware.
