# q2qspen (S Pen, GPL-2.0-only)

HID pen driver for the Wacom W90xx digitizer of the inner panel. Protocol facts come from the Samsung kernel driver
(`drivers/input/wacom/wacom_i2c.c`, GPL-2.0), so this driver is GPL-2.0-only too.

- KMDF lower filter under MsHidKmdf, root-enumerated (`Root\Q2QSPEN`, created by `spen-install.ps1`).
- Transport: gpio44/45 bit-banged I2C (no GENI SE), IRQ gpio50 polled every 4 ms.
- Power: LDO11 (3.3 V) of the main s2mpb02 sub-PMIC (bit-banged bus gpio78/79), on at D0 entry, back off at D0 exit.
- Device Parameters: `InvertX` / `InvertY` / `Swap` (default 1 1 0; the device tree values 1 0 1 left the pen rotated 90 degrees); diagnostics `Q2qSpenState`,
  `Q2qSpenQuery`, `Q2qSpenPackets`.
- `q2qspen_protocol_test.c`: host test of the packet decoder and the HID report.
- Build: WDK 10.0.26100, KMDF 1.15, ARM64; sign the .sys and catalog with your own test certificate.
