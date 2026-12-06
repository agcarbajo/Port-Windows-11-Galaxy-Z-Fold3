# S Pen (inner panel digitizer)

Status 2026-12-06: the driver installs and starts on the phone (two boots, "HID-compliant pen" OK); drawing with a pen not tested yet.

## Hardware (from the phone's device tree)

- Wacom W90xx (`wacom,w90xx`, Samsung protocol) at I2C address `0x56` on `i2c@a88000` (QUP1 SE2, pads gpio44 SDA / gpio45 SCL,
  function `qup10`, pull-up). IRQ gpio50 (input, active low), FWE gpio47 (low = normal mode). Boot loader address `0x09`.
- Supply `wacom_avdd` = LDO11 of the **main** s2mpb02 sub-PMIC (0x59 on the bit-banged bus gpio78 SDA / gpio79 SCL), 3.3 V,
  `regulator-boot-on`. A second s2mpb02 (gpio76/77) holds the cover touch rails; its LDO11 is unused.
- Only the S Pen Fold Edition / S Pen Pro work on this panel.

## Findings under Windows

- The pads answer as plain GPIOs (a driven-low line reads back 0), the same way the cover touch works without its GENI
  serial engine.
- LDO11 is off under Windows, so the digitizer does not answer at all (no device on the bus).

## Protocol (Samsung kernel `drivers/input/wacom/wacom_i2c.c`, GPL-2.0)

- Query: a plain 32-byte read after power-on; bytes 16..31 hold the query (header `0x0F`, max X/Y, max pressure, firmware).
- `0x31` starts sampling, `0x30` stops it. Each IRQ = one 17-byte packet: byte 0 low nibble = packet type (1 = coordinates),
  bit 7 ready, bit 4 contact, `0x20` side button, `0x40` eraser; X/Y big endian in 1..4, pressure 12 bits in 5..6,
  height 7, tilt 8..9. The device tree axis setting `wacom,invert = <1 0 1>` = invert X, swap X/Y.

## Driver

`drivers/src/q2qspen` (GPL-2.0): KMDF lower filter under MsHidKmdf on a root-enumerated device `Root\Q2QSPEN`; switches
LDO11 on at D0 entry, reads the query, starts sampling, polls the IRQ line every 4 ms and reports a standard HID pen
(tip, barrel, eraser, invert, in range, X, Y, pressure, tilt). No firmware update path.
