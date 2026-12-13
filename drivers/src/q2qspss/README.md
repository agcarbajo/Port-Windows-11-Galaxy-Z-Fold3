# q2qspss (SPU link, secure NVM and SPL listener, GPL-2.0-only)

Work in progress. Since 2026-12-13 a Plug and Play root device (`Root\Q2qSpss`, `q2qspss.inf`, created with `q2q_fptest spssinst install` or the clean-install fingerprint step) that starts at every boot and does nothing if the UEFI did not boot the SPU. At NVM ready it re-arms `\q2q\spss-pil.once` on the ESP (`Parameters\EspCrumbDir`) and sets the volatile `Services\Q2qSpss\Boot\NvmReady`. It replaces, for Windows, what Android does with
the kernel GLINK/SPCOM drivers and the `sec_nvm` and `spdaemon` daemons for the Secure Processing Unit (SPU). It reimplements
the Linux `qcom_glink_spss.c`/`qcom_glink_native.c` transport and the SPCOM framing (GPL-2.0), so it is GPL-2.0-only.

- The UEFI boots the SPU (`uefi/drivers/Q2qSpssPilDxe`) and only reserves the GLINK edge in SMEM (item 478). The driver
  advertises it, runs GLINK and answers every channel the SPU opens.
- Secure NVM: serves the SPU's `sec_nvm_*` requests (create/open/commit/abort/scratch buffers, A/B segment files with
  counters and markers) from its own files in `C:\ProgramData\Q2qSecNvm`. Android's NVM is never read or written. The shared
  buffers come from a contiguous pool below 4 GiB, assigned by SCM to HLOS and `CP_SPSS_HLOS_SHARED`.
- On SM8350 the SP apps (`cryptoapp`, `sp_keymaster`) are part of the SPU firmware: nothing is loaded.
- SPL listener `0xB000`: a TrEE "OS service" device (`{9B73E85E-CA62-4CCE-A9BB-016E362D7F18}`) that Qualcomm's TrEE driver
  turns into its external listener when `Services\QcTrEE\Parameters\OsServices\{guid}` has `ListenerId` = `0xB000`.
  Command `0x777` waits for the SPU interrupt (IPCC client 16, signal 1, taken from `qcipcc`'s query interface) and answers
  `0xaa` only for a real interrupt.
- Keymaster DMA buffer: 20 KiB never mapped by Windows, assigned by SCM to `CP_SPSS_SP_SHARED`; its physical address is
  published in `Services\Q2qSpss\Parameters\KmDmaPa` for the `0x20d` bind (`q2q_fptest kminit`).
- `hosttest/`: the secure-NVM server compiled as an x64 user-mode program with a test of every request type.

Build: ARM64 WDM driver, `cl /kernel` + `armasm64` (`smc.asm`), linked with `ntoskrnl.lib`, `hal.lib`, `ntstrsafe.lib`;
test-signed. See `research/fingerprint.md`.
