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

## 2026-12-08: auth token solved, blocked on the trusted app's random number generator (cause corrected below)

1. **Session key.** Before every enroll or identify, the Android HAL runs a key chain: Samsung's keymaster app
   `skeymast` → `authhat` → `securefp`. `q2qfp_key.c` does the same from Windows and it works. Without it, the app answers
   0x33 at `identify_init` and when an enrollment reaches 100 %.
2. **Gatekeeper auth token.** `securefp` also wants a hardware auth token (`hw_auth_token`, 69 bytes) from Gatekeeper,
   which on Samsung phones lives inside `skeymast`. `q2qfp_gk.c` talks to it from Windows:
   - ASN.1 request/response messages framed as `[u64 length][DER]`; enroll is command 0x201, verify 0x202;
   - the first enroll must send the "current password" and "current handle" fields as empty, not absent;
   - the adapter uses its own Gatekeeper user id, never the phone owner's (user 0 has the owner's PIN);
   - result: a 58-byte password handle and a 69-byte token, which the app's `hat_op` command accepts.
3. **Enrollment.** With the finger, an enrollment now climbs cleanly to 100 % (20 samples). At 100 % the app still
   answers 0x33 and hands out no template.
4. **Cause.** The app's `generate_challenge` command fails exactly when its random-bytes call to the TrustZone PRNG service
   fails, and sealing the template needs random bytes too. Randomness itself works under Windows: `skeymast` (a 32-bit app
   using the same service) produces a different random id on every boot. Only `securefp`, a 64-bit app, gets no bytes.

Ruled out on the phone:
- bus votes for the PRNG/crypto paths in the Windows power engine's boot list (early blue screen);
- RPMh clock votes cast from UEFI for the key manager clock (HK0) and the crypto engine (CE0), both confirmed sent;
- the common library not being loaded (the app's other library calls work);
- a missing key-manager init from the OS (Linux only programs the storage-encryption side).

Next candidates:
- the second UEFI instance (Samsung's UEFI → ABL → this port's UEFI): its SCM driver logs 22 failed TrustZone
  commands at start;
- a reference run of the same command sequence under Android.

## 2026-12-08 (morning): the "random number" block was our own request sizes

The previous section's cause was wrong. TrustZone randomness works, under Android and under Windows.

1. **Exact command lengths.** Every command handler in `securefp` checks the request and response lengths exactly.
   A mismatch makes it log "invalid length" and return 0x33, the same code a failed random-bytes call returns.
   - `generate_challenge` (cmd 19): request 0x40, response 0x80. The challenge is a u64 at response +0x10.
   - `hat_op` (cmd 13): request 0x480, response 0x440. The Android HAL's 0x8c0 is one buffer holding both.
   - `decap_key` (cmd 15): request 0x440, response 0xa040. This one was already right.

   We were sending 0xa0c0/0xa0c0 for cmd 19 and 0x8c0/0x8c0 for cmd 13. The challenge therefore never existed, and the
   auth token never reached the app.
2. **Android reference.** A small qseecom client (`tools/fingerprint/q2q_qseeprobe.c`, static ARM64, run from tmpfs with
   root) uses the TA the HAL already loaded. With the old sizes it gets 0x33 under Android too. With 0x40/0x80 it gets
   status 0 and a new random challenge on every call. The same holds under Windows.
3. **Encoder bug.** The Gatekeeper encoder wrote any 64-bit integer whose top byte is non-zero as a zero-length INTEGER.
   A real challenge is such a value, so `skeymast` rejected the verify request. This is now fixed.
4. **Ruled out by the same runs:** the second UEFI instance, cmnlib64, and clock or bus votes. A pre-Windows UEFI probe
   shows `EFI_RNG_PROTOCOL` returning varying data. The normal world may not open TrustZone's PRNG object directly
   (expected).

5. **Where it stands now.** Under Windows, `generate_challenge` returns a real challenge. Gatekeeper mints a 69-byte token
   bound to it, and `hat_op` now reaches the app's code, which rejects the token's MAC (`IntegrityCheckAuthToken`, 0x1c).
   - `skeymast` signs tokens and exports the key for `securefp` (command 0x203) through the same key function. That
     function takes the HMAC key from StrongBox when it is available, or else falls back to a device-derived key.
   - The exported blob is identical on every boot, even when it is exported after Gatekeeper has fetched the StrongBox key.
   - The likely missing piece is the Keymaster 4 shared-HMAC setup. On Android, keystore runs it at boot between
     `skeymast` and StrongBox; under Windows nothing does.

Next: reverse the key selection in `skeymast` (`tz_get_key_ex`, `share_key`, shared HMAC commands), then an enrollment
with the finger.

## 2026-12-08 (later): the auth token is accepted (`hat_op` status 0)

The previous section's last lead was wrong: the key is fine. Three more mismatches between our client and the app were
found by reading `securefp` and the Android HAL, and fixed one by one. Each was confirmed on the phone without a finger.

1. **Token position.** `hat_op` takes the 69-byte `hw_auth_token` at request +4. Request +0x4d is an optional data blob,
   with its length at +0x44d. We had put the token at +0x4d, so the app read zeros as the token and answered 0x1c
   (`IntegrityCheckAuthToken`). With the blob length 0 (the HAL's "hidl" path), the app first checks that the token's
   challenge equals its stored pre-enroll challenge, then the HMAC.
2. **Which challenge.** `hat_op` compares with the challenge stored by the app's control command (cmd 12) with BAUTH op
   0x2b, pre-enroll, not with the one from `generate_challenge` (cmd 19). Otherwise it answers 0x3d.
   - The control command takes request and response of exactly 0xfa140 and 0xfa040 bytes.
   - It reads the output length it may use from the response buffer (+0xfa00c). The HAL writes it into the response part
     of its single shared buffer before sending.
   - Qualcomm's TrEE driver zeroes the caller's response and copies only the request into the shared buffer, so the app
     saw a length of 0 (0x33). `tools/fingerprint/build_q2qtree_mdtlen.py` now also builds v3 of the patched driver, which
     hands the caller's response to the app, as qseecom does. Windows boots and runs normally with it.
3. **Byte order.** The app stores the pre-enroll challenge as the big-endian value of the 8 random bytes it returns. The
   token must carry that value.

Result without a finger: session key chain 0, pre-enroll challenge, Gatekeeper verify 0 with a 69-byte token, `hat_op`
status 0. The WinBio adapter (`drivers/src/q2qfpadapter`) now runs the same session before every enrollment, uses the HAL
request layouts, and never identifies without a session key and a stored template.

Next, needs a finger: enrollment to 100 % with a template, identification with the same and with another finger, then
Windows Hello.

## 2026-12-12: the encryption credential is restored under Windows (tested on the phone, no finger)

`securefp` derives its template key through Samsung's TA `hwvault`, which needs three credentials in its cache. One UI
restores them at boot from the K250A secure element; credential 11 is wrapped by keymaster64's StrongBox, i.e. by the SPU.
Under Windows `securefp` answered 0x48 (credential missing). The order that works is the one of the Ubuntu port of the
Galaxy Tab S9 Ultra:

1. **Secure element** (`drivers/src/q2qese`, `q2qfp_ese.c`, `SSDT-Q2QESE`, `Q2qL3cVoteDxe`): the K250A answers once its
   1.8 V supply (pm8350c L3) is voted and its I2C controller is named `\_SB.I2C9`. Credentials 0 and 1 restore with only this.
2. **SPU** (`uefi/drivers/Q2qSpssPilDxe`, `drivers/src/q2qspss`): the UEFI boots it; the Windows driver runs GLINK and serves
   its secure NVM from its own files. The SP apps are inside the SPU firmware on SM8350 (loading them again is refused).
3. **SPL listener `0xB000`**: the SPU-backed TrustZone code waits for the SPU interrupt through this listener. Qualcomm's TrEE
   driver registers it for a TrEE OS service device that `q2qspss` creates; each `0x777` request is answered when the real
   IPCC interrupt (client 16, signal 1) arrives.
4. **keymaster64 start-up** (`q2q_fptest kminit`): `0x200`, `0x207`, `0x20d` (binds a 20 KiB buffer assigned to the SPU and
   TrustZone, never released), `0x215`, `0x3121`, `0x2116`.
5. `q2q_fptest hvrestore`: credentials 0, 1 and 11.

Results: without the SPU, credential 11 fails with `strongbox_unwrap -10007`; with the keymaster start-up but no listener,
`-2`; with all of it, `set_cached_cred id=11 ret=0`, about 28 listener requests answered with real interrupts, and the
`securefp` probe passes the key derivation that used to stop at 0x48. Next: enrollment and identification with a finger.

## 2026-12-13: the daily boot (tested on the phone, no finger)

- The secure start-up must not run inside the Windows Biometric service: run from the sensor adapter's attach, `wbiosrvc.dll`
  failed (0xC0000409) 0.7 s after the keymaster buffer bind, 26 times in a row. The same code in its own process works.
- Daily design: `q2qspss` as `Root\Q2qSpss` publishes a volatile `NvmReady` value when the SPU reaches NVM ready; the boot
  task `\q2q\FpSecure` (`q2q_fptest secure`) waits for it, runs the start-up once and sets a volatile `SecureReady` marker;
  the adapter only reads that marker.
- On two boots in a row with nothing installed: credential 11 restored by the task, the biometric service stable, the reader
  in the system pool; mobile data, sensors and modem unchanged.
- Windows Hello: Settings shows the fingerprint entry, but fingerprint, face and PIN all say "This option is currently
  unavailable". There is no TPM; the biometric service cannot start its Enhanced Sign-in Security component (event 1600, as
  expected without VBS) and keeps the reader in Basic mode. Next: find why the PIN is unavailable.

## 2026-12-13: Windows Hello works

- Windows Hello needs an account with a PIN. Without a PIN, Settings shows every Hello option as unavailable; with a PIN it
  works without a TPM.
- Adapter fixes:
  - Gatekeeper: a handle enrolled in an earlier boot no longer verifies (-506), so the adapter enrolls its own password again
    in each boot.
  - Enrolment: Windows Hello stops after about the sample hint + 1 captures. The trusted app answers 0x27 ("capture not
    usable", finger still resting) to about half of them, so that answer is now handled inside the same capture and the hint
    is 40.
  - Identification: every stored template is passed, concatenated, as the Android HAL does (`readAllTemplates` +
    `BAuth_Identify_Init`). A match is status 0 with a matched index that is one of the templates passed.
  - Identification: an unusable capture right after arming (the interrupt line already high) is re-armed silently instead
    of being reported as a failed scan.
- Tested by the user: two fingers enrolled, both unlock Windows, other fingers rejected.

## 2026-12-13 (night): service stop and screen-off unlock

- With the lock screen waiting for a finger, WinBio waits on the pending capture without calling the adapter, so stopping or
  restarting the service stayed in "stop pending". Adapter 0.3.9 watches the service state and cancels the pending sensor
  I/O when it stops: a restart with the lock screen open now takes under 1 s.
- The sensor also unlocks with the screen off. An option like Android's ("only with the screen on") would need a small
  settings app that the adapter reads before arming a capture; not planned yet.

## 2026-12-16: multi-template chunking and atomic persistence (adapter 0.4.0)

- After a legitimate match-time template update grew two stored templates to `616 988 B` (`302 086 B` + `314 902 B`), adapter `0.3.9` truncated the concatenated buffer at `0x96000` (`614 400 B`), causing `securefp` to return `op 0` immediately on `identify_do`.
- Disassembly of the Android HAL (`libbauthserver.so`) showed that `TA_IDENTIFY_INIT` accepts up to 4 chunks of `0x96000` bytes (`0x258000` bytes total, chunk index at request `+4`, terminated by a chunk `< 0x96000`) and checks the 12-byte template header (`be32(0)+0x74 == len || be32(8)+0x0a == len`).
- Adapter `0.4.0` implements multi-chunk `identify_init`, 12-byte header validation, atomic `.new` + readback + `.prev` backup/recovery on template updates, and a `sawCapture` resting-finger guard. Verified on device: both existing templates load across two chunks, `securefp` echoes `1:2:`, and `identify_do` reaches `op 4` with no re-enrollment needed.
