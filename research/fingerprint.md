# Fingerprint sensor (power key)

Status 2026-12-07: the trusted app loads from Windows and reads the sensor; Windows lists the reader. Enrolling a finger is not tested yet.

## Hardware (from the device tree and the Samsung kernel)

- Goodix GW36T1 (`goodix,fingerprint`, node `gw3x`). The chip id read is `F0 00 00`, then `F1` + 4 bytes; GW36T1 = 0x002507.
- SPI on QUP SE12 (pads gpio52 MISO, 53 MOSI, 54 CLK, 55 CS); Linux has no SPI node for it: Android runs the sensor in
  secure mode, the Samsung trusted app `securefp` owns the bus (`qup_l0..l3[12]` in the app).
- Power LDO16 (3.3 V) of the main s2mpb02 sub-PMIC (bit-banged I2C gpio78/79), reset gpio39, interrupt gpio38.

## Findings under Windows

- Direct access is impossible. A probe (`tools/fingerprint/q2qfpbb.c`) left non-volatile breadcrumbs before each step. Reading
  the TLMM registers of gpio38/39 works; the first read of the gpio52 page crashes Windows. The sensor pads are protected
  from the normal world by TrustZone, so neither bit-banged SPI nor the SE12 engine is usable.
- Remaining path: talk to Samsung's trusted app `securefp` from Windows.
  - The app is the complete Samsung "bauth" engine: capture, templates and matching run inside TrustZone. It returns wrapped
    templates for storage outside.
  - Its command set (prepare, enroll/identify init/do/final, cancel, type check...) and the request/response sizes were
    read from the app and the Android client library.
  - Each `*_do` call returns an opcode telling the host what to do next. Opcode 4 means "wait for the sensor interrupt".
- Windows side: the Qualcomm TrEE driver can load an extra secure app (`AdditionalSecureServices`) and forward command
  buffers to it ("SecureApp" service, function 0 = send). Loading it needed two fixes (below).
- Driver stack: `drivers/src/q2qfp` (WBDI: power, reset, interrupt) and `drivers/src/q2qfpadapter` (WinBio sensor and engine
  adapters on the TA). Storage is the Microsoft storage adapter. Tools are in `tools/fingerprint`.

## Loading the trusted app from Windows (2026-12-07, tested on the phone)

1. **The TrEE driver hid the app.** Qualcomm's TrEE driver creates a child device for each secure service
   (`{4E815EE1-...}\{service GUID}`, driver WindowsTrustedRTProxy). That child exposes a device interface whose class GUID is
   the service GUID; clients open that interface, not `<master interface>\{GUID}`. Children appear only when the service's OS
   dependencies are met. Every file-loaded app (`AdditionalSecureServices`) depends on the "TZ apps" OS service
   {1CFE8948-...}. That service comes from `qcsecapp.sys`, which binds ACPI `QCOM1AE4`, a node our tables did not have.
   `uefi/acpi/ssdt/SSDT-Q2QSECA.asl` adds it (device `TLOG`, as in the SM8350 reference tables). With it the `securefp`
   child is created and opens.
2. **TrustZone refused the load.** Calls failed with `0xC0000001`. The driver's WPP trace was read without format files
   (`tools/fingerprint/q2q_wpp_map.py` maps message numbers to code sites; `q2q_wpp_dump.py` lists the raw events).
   - It showed `TZ_OS_APP_START` (SMC 0x32000101) answered with -2 (`EINVAL_ARG`).
   - The driver passes metadata length 0 and the whole image; Samsung's TrustZone rejects that form, also for a small app
     of the phone's own firmware.
   - Linux (qseecom) passes the `.mdt` (ELF header + program headers + hash segment) followed by every `.bNN` segment, with
     metadata length = size of the `.mdt`.
   - `tools/fingerprint/build_q2qtree_mdtlen.py` patches the TrEE driver to compute that length from the image's program
     headers. It is re-signed with the own test certificate.
   - `tools/fingerprint/q2q_mdt_linux.py` builds the image in the Linux layout. With both, the app loads.
3. **The sensor answers.** Type check returns 6 with the sensor powered (LDO16 on) and 0 without. `prepare` returns the
   app's metadata (about 23 KB, kept in `C:\ProgramData\q2qfp`). Enroll and identify `*_do` calls return opcode 4 (wait
   for the finger interrupt).
4. **WinBio.** The adapter must be linked with `/INTEGRITYCHECK`, or the biometric service refuses to load it. It must
   answer the calibration calls with `E_NOTIMPL`, or the service drops the unit. With both, Windows creates the biometric
   unit (event 1108) and `WinBioEnumBiometricUnits` lists it.

Next: enroll a finger in Windows Hello and check the response fields of `enroll_do` / `identify_do` (progress, index,
score), which are still guesses in `q2qfp_flow.c`.

What the setup needs:
- the UEFI with `SSDT-Q2QSECA`;
- the patched TrEE driver;
- the app image from your own device's firmware, in the Linux layout, under `C:\Windows\System32\Q2qFp`;
- its `AdditionalSecureServices` entry under the TrEE device;
- the `q2qfp` package.

The other file-loaded apps of the BSP extension INFs are signed with a different chain. They are disabled
(`Enabled` 0).
