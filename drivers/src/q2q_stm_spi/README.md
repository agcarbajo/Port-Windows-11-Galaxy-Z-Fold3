---
page_type: sample
description: "Demonstrates how to write a HID minidriver using User-Mode Driver Framework (UMDF)."
languages:
- cpp
products:
- windows
- windows-wdk
---

# Local q2q protocol prototype — 2026-10-01

This working copy now includes an unvalidated q2q STM SPI branch in the minidriver, `driver/q2q_stm_spi.c`, a portable 16-byte event/FIFO/HID-state module and standalone tests. SPI uses full-duplex transfers, bounded timeouts and strict transferred-byte checks. Its startup sends only volatile scan-on plus FIFO reads; it does not run the legacy I2C reset/drain path or flash firmware/calibration/NVM. The passive interrupt path stores contact states and pending releases until a HID request is delivered. An ARM64-only prototype INF is present but no signed catalog or deployable package exists. Compile/tests passing do not establish controller/clock/GPIO/rail or q2q hardware compatibility. Do not install either the old base artifact or the unsigned prototype on the phone.

The upstream license and notices are retained. Protocol layout/framing was checked against the local Samsung `drivers/input/sec_input/stm_spi` reference and the live `stm_ts_spi` binding, rather than using the older legacy `fts9cu80f_spi` folder as the active driver.

# HID Minidriver Sample (UMDF version 2)

The *HID minidriver* sample demonstrates how to write a HID minidriver using User-Mode Driver Framework (UMDF).

The sample demonstrates how to communicate with an HID minidriver from an HID client using a custom-feature item in order to control certain features of the HID minidriver. This is needed since other conventional modes for communicating with a driver, like custom IOCTL or WMI, do not work with the HID minidriver. The sample also is useful in testing the correctness of a HID report descriptor without using a physical device.

## Related topics

[Creating WDF HID Minidrivers](https://docs.microsoft.com/windows-hardware/drivers/wdf/creating-umdf-hid-minidrivers)

[Human Input Devices Design Guide](https://docs.microsoft.com/windows-hardware/drivers/hid/)

[Human Input Devices Reference](https://docs.microsoft.com/windows-hardware/drivers/ddi/content/_hid/)

[UMDF HID Minidriver IOCTLs](https://docs.microsoft.com/windows-hardware/drivers/ddi/content/hidport/)
