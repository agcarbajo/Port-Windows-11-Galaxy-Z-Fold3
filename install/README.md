# Clean install scripts

Scripts of the driver pack used to set up a clean Windows on the Fold3. The pack itself (BSP
drivers, patched Qualcomm binaries, firmware) is not published; these are its installer halves.

| File | Runs | Purpose |
| --- | --- | --- |
| `Install-Q2qOffline.ps1` | PC, phone in TWRP with the UFS exported as mass storage | Adds the drivers to the offline Windows, copies the services, writes the registry values they need |
| `firstboot/Q2qFirstBoot.ps1` | Phone, first boot | Trusts the test certificate, creates the scheduled tasks |
| `firstboot/Q2qBcd.ps1` | PC (offline store) or phone (first boot) | BCD settings: test signing, no integrity checks, no recovery loop, bad memory list |
| `firstboot/task-*.xml` | — | Scheduled task definitions for the services in [`services/`](../services) |
| `fingerprint/Install-Q2qFingerprint.ps1`, `fingerprint/fingerprint.json` | Phone, first boot (step 5g) | Fingerprint stack: trusted apps (from the user's own firmware), patched TrEE load form, TrEE secure services, `q2qese`, `q2qfp`, `q2qspss`, task `\q2q\FpSecure` |
| `tools/validate_pack.py` | PC | Checks a built pack against its manifest |
| `tools/plan_sz_values.py`, `tools/hive-twrp.sh` | PC + TWRP | Plans offline registry edits and writes the hive from TWRP with hash checks |

Everything is signed with a development certificate, so test signing must stay enabled.
