# q2qapr: APR client probe for the Fold3 audio DSP (trials only)

One-shot WDM driver (GPL-2.0) that talks APR, the Elite audio DSP protocol used by Android's `q6core`/`q6afe`/`q6adm`/`q6asm`,
to the phone's ADSP from Windows. It is a research tool for the microphone work, not an audio driver: there is no endpoint yet.

- Transport: the BSP GLINK driver's client interface (device interface class `{f9d15453-8335-434c-aa72-fcd925f135f3}`,
  `IRP_MN_QUERY_INTERFACE` `{dc424aec-4d0f-4a41-8ea6-b33f4ccadf28}`, 0xC0 bytes: the Qualcomm glink API), channel
  `apr_audio_svc` on the `lpass` edge. The callback layout follows the BSP's own GLINK clients (rx at +0x28, tx_done +0x40,
  state +0x48, rx_intent_req +0x50, rx_intent +0x58; +0x30 and +0x38 must stay NULL or no reply reaches rx).
- Replies from the ADSP carry 8-word (32-byte) APR headers; requests with the usual 5-word header are accepted.
- Steps come from a script in the service key (`Parameters\Script`, built by `tools/adsp/q2qapr_script.py`): APR commands with
  reply matching by token, LPASS register reads/writes (only after the clock votes succeed), a shared buffer for the DSP, and an
  ASM read loop that records level per 20 ms read and writes the PCM to `%SystemRoot%\Temp\q2qapr-capture.pcm`.
- Everything runs in DriverEntry; the GLINK channel is closed (LOCAL_DISCONNECTED) before the driver may unload. Results go to
  the volatile key `Services\Q2qApr\Dump` (`Regs`, `Rx`, `Mmio`).

Build: WDK 10.0.26100 ARM64, kernel driver, test-signed. Constants and packet layouts come from Linux
(`include/linux/soc/qcom/apr.h`, `sound/soc/qcom/qdsp6`), the Lahaina audio-kernel and the phone's device tree.
