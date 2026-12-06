# q2qbatt — battery and USB-C driver

KMDF driver for the MAX77705 PMIC of the Fold3, in two roles:

- **Battery** (`ACPI\Q2QC0B01`, SSDT Q2QBATD): a battery miniclass that reports one Windows battery
  from the MAX77705 fuel gauge, which measures the main and sub packs together (the hardware has no
  per-pack state of charge). Per-pack voltage and current from the two S2ASL01 limiters are
  published read-only for diagnostics. Charging configuration is left as the firmware set it, except
  the charge input limit (below).
- **USB-C** (`ACPI\Q2QC0B02`, SSDT Q2QVBUS): VBUS for host mode, and the USB-PD / DisplayPort alt
  mode sequence through the MAX77705 CC/PD controller (Discover Identity, SVIDs, Modes, Enter
  Mode, DP Configure, HPD). The alt-mode state is published in the device's
  `Device Parameters\Q2qLive` volatile key, which the GPU driver polls for the external display.
  Alt mode is on by default; `Device Parameters\Q2qAltOff = 1` turns it off.
- **Charging over USB-C**: when the phone is the sink (PC cable or a hub with its charger) and the
  source offers it (BC1.2 CDP / DCP or Type-C Rp 3.0 A), the charge input limit (`CHGIN_ILIM`) is
  raised to 1500 mA once per connection, except when charging from a hub;
  `Device Parameters\Q2qIlimOff = 1` turns it off. The battery charge current (`CHG_CC`), which
  Windows inherits from the previous boot (often 100 or 900 mA), is set to 1800 mA while charging,
  the value Samsung's driver uses on the same cable, and given back on unplug;
  `Device Parameters\Q2qCcOff = 1` turns it off.
- **Powered hub**: when the hub's charger makes the phone the sink, the driver starts the
  DisplayPort discovery itself (the MAX77705 only does it as source). While the phone powers the
  hub with the external display up, the boost limit is 1500 mA (`Q2qOtgHiOff = 1` turns it off).
- **Case cover**: the case-closed state is published as `CaseClosed` for the fold agent.
- **Battery temperature**: every 15 s the battery thermistor (and the sub-pack one) is read through the PMIC ADC
  (PMK8350 ADC7, channel `wpc_thm` of the PM8350, the channel Android's battery driver uses), through Qualcomm's
  `qcspmi` driver, and converted with the phone's own thermistor table. Windows gets it as the battery
  temperature (`BatteryTemperature`); `Q2qLive` has `BatTemp_0p1C` / `SubBatTemp_0p1C`. No reading = no value.
- The USB-C role writes its `Q2qLive` values only when one of them changes (and once a minute), not on every
  500 ms poll.

## Battery device

`ACPI\Q2QC0B01`, defined by [`uefi/acpi/ssdt/SSDT-Q2QBATD.asl`](../../../uefi/acpi/ssdt/SSDT-Q2QBATD.asl).
Connection order in `_CRS`:

| Index | Address | Chip | Bus |
| --- | --- | --- | --- |
| 0 | `0x36` | MAX77705 fuel gauge (required) | `\_SB.I2C8` |
| 1 | `0x69` | MAX77705 charger: status, input limit | `\_SB.I2C8` |
| 2 | `0x38` | S2ASL01 main-pack limiter | `\_SB.I2C2` |
| 3 | `0x39` | S2ASL01 sub-pack limiter | `\_SB.IC10` |

## Building

WDK 10.0.26100, KMDF 1.15, ARM64. Compile `q2qbatt.c` as C with `/kernel /D_ARM64_` and the KM and
KMDF include paths, link with `/DRIVER /SUBSYSTEM:NATIVE /ENTRY:FxDriverEntry` against `ntoskrnl.lib
hal.lib battc.lib ntstrsafe.lib wdfdriverentry.lib wdfldr.lib`, then:

```cmd
infverif /h q2qbatt.inf
inf2cat /driver:<package folder> /os:10_GE_ARM64
signtool sign /fd SHA256 /sha1 <your test certificate thumbprint> q2qbatt.sys q2qbatt.cat
```
