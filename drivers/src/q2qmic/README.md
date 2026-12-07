# q2qmic: microphone capture driver (PortCls WaveRT)

Kernel audio miniport (GPL-2.0) that gives Windows a normal capture endpoint, "Microphone (Galaxy Z Fold3 microphone (q2q))",
fed by the phone's main microphone (DMIC1) through the ADSP. Apps (Sound settings, Voice Recorder, messaging apps) use it
like any other microphone.

- Root-enumerated (`Root\Q2qMic`, class MEDIA). Topology filter: microphone pin -> bridge; wave filter: bridge -> ADC ->
  capture pin, 48 kHz, 16-bit, mono only.
- Data path: when a stream runs, a session thread opens the APR channel `apr_audio_svc` on the ADSP (same GLINK client and
  step engine as `../q2qapr`) and runs a compiled session script: LPASS votes, VA/TX codec clocks, codec setup for
  DMIC1 -> TX DEC0, codec DMA port `TX_CDC_DMA_TX_3`, ASM/ADM capture session. Four 20 ms ASM reads stay queued; each
  completed read is copied into the WaveRT cyclic buffer and queued again. Stopping the stream runs the cleanup.
- Position: reported smoothly at 48 kHz, 30 ms behind the data written. With the raw 20 ms steps the Windows audio engine
  read up to one frame past the position and picked up stale ring data (a click every 20 ms).
- Gain: TX DEC0 +24 dB in the codec (silence level close to Android's), plus a software gain read from
  `HKLM\SYSTEM\CurrentControlSet\Services\q2qmic\Parameters\SoftwareGainDb` (0-30 dB, default 18) at every stream start.
- Session script: `tools/adsp/q2qapr_script.py` (`script_mic`), compiled into `q2qmic_script.h` at build time.

Requirements on the phone: the ADSP node (`\_SB.ADSP`, SSDT Q2QADSP), the ADSP loaded with the phone's own firmware and a
PEP resource file that votes pm8350c L12 (the microphone supply; generator `tools/adsp/build_q2q_rads_micvdd.py`, the BSP
file it starts from is not distributed). `tools/adsp/q2qmicup.ps1` does this at every boot (scheduled task `q2q\MicUp`) and
enables the device afterwards. `tools/adsp/q2q_miccap.cpp` is a small WASAPI test tool (list endpoints, capture N seconds
with level per 100 ms).

Build: WDK 10.0.26100 ARM64, C/C++ kernel driver, links portcls/stdunk/ks; test-signed.
