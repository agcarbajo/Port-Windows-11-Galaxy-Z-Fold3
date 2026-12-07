# q2qfp (side fingerprint sensor, GPL-2.0-only)

WBDI driver for the Goodix GW36T1 fingerprint sensor in the power key. Work in progress: built, not yet tested on the phone.

- KMDF, root-enumerated (`Root\Q2QFP`, class Biometric, created by `fp-install.ps1`), interface `GUID_DEVINTERFACE_BIOMETRIC_READER`.
- The sensor's SPI bus belongs to TrustZone: the normal world cannot even read the pad registers of gpio52-55. Every sensor
  transfer, the image processing and the matching run in Samsung's trusted app `securefp`. This driver only does what
  the Samsung kernel driver does in secure mode (`drivers/fingerprint/gw3x_common.c`, GPL-2.0):
  - power: LDO16 (3.3 V) of the main s2mpb02 sub-PMIC (bit-banged bus gpio78/79);
  - reset: gpio39;
  - interrupt: gpio38, polled every 4 ms while a waiter is pending.
- IOCTLs: the WBDI set (`CAPTURE_DATA` waits for the interrupt and returns a 4-byte marker) and vendor IOCTLs (power, reset,
  state, wait).
- `q2qfp.inf` installs the driver and the WinBio configuration. The adapter is `q2qfpadapter.dll` (sensor and engine adapter,
  see `../q2qfpadapter`); storage is the Microsoft storage adapter. The database is registered under `WbioSrvc\Databases`.
- Build: WDK 10.0.26100, KMDF 1.15, ARM64; sign the .sys, the adapter DLL and the catalog with your own test certificate.
