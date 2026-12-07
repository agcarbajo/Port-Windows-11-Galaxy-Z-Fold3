# Fingerprint sensor (power key)

Status 2026-12-07: not working yet. The driver stack is written; the first test boots are pending.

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
  buffers to it ("SecureApp" service, function 0 = send). Whether TrustZone accepts loading `securefp` from Windows is the
  next test.
- Driver stack: `drivers/src/q2qfp` (WBDI: power, reset, interrupt) and `drivers/src/q2qfpadapter` (WinBio sensor and engine
  adapters on the TA). Storage is the Microsoft storage adapter. Tools are in `tools/fingerprint`.
