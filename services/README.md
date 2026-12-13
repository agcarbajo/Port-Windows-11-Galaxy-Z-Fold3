# Windows services

Boot-time tasks that bring up hardware Windows cannot start on its own. Each runs as a SYSTEM
scheduled task (`install/firstboot/task-*.xml`; Q2qDpxDaily and Q2qDwmPin register their own with
`dpxdaily-install.ps1` and `dwmpin-install.ps1`) and stops doing anything if a file named
`disabled` exists in its folder.

| Folder | Installed to | Purpose |
| --- | --- | --- |
| `Q2qDataUp` | `C:\Windows\Q2qDataUp` | Starts the modem (AMSS) and IPA so mobile data comes up, about 80–90 s after boot |
| `Q2qSensUp` | `C:\Windows\Q2qSensUp` | Starts the sensor DSP (SLPI): accelerometer, gyroscope, magnetometer, light, proximity |
| `Q2qDpxDaily` | `C:\Windows\Q2qDpxDaily` | USB-C display: checks the PHY rails (L1 / L6) and tells the GPU driver it may use them; tracks the inner panel rotation for duplicate mode; logs USB-C changes to `log\pdlog.log` |
| `Q2qDwmPin` | `C:\Windows\Q2qDwmPin` | Keeps DWM's composition thread on the X1 core (smoother scrolling, less DWM CPU) |
| `Q2qFpSecure` | `C:\Windows\Q2qFpSecure` | Fingerprint: keymaster start-up and the encryption credentials 0/1/11 from the secure element, once per boot, after the SPU is ready (`q2q_fptest secure`, built from `drivers/src/q2qfpadapter`); no `disabled` switch, remove the task to stop it |
| `dualboot` | `C:\q2q-dualboot` | `rearm-data-marker.ps1`: re-arms mobile data after a modem failure |

The dual boot agent and the "Switch to Android" tool are in [`apps/woa-helper-q2q/windows`](../apps/woa-helper-q2q/windows).

Helper binaries these scripts use are built from [`drivers/src`](../drivers/src): `q2qload`,
`q2qrmtassign` (Q2qDataUp) and `q2qsubl9` (Q2qSensUp).
