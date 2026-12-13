# q2qese (raw I2C to the K250A secure element, GPL-2.0-only)

KMDF driver for the Samsung K250A embedded secure element of the SM-F926B (`i2c@a80000` = QUP_1_SE_0, address 0x23). It only
moves I2C bytes; the T=1 framing and the APDUs are in `drivers/src/q2qfpadapter/q2qfp_ese.c`. The ACPI node is
`uefi/acpi/ssdt/SSDT-Q2QESE.asl` (controller `\_SB.I2C9`, `QCOM1A10` `_UID` 9), and the 1.8 V supply (pm8350c L3) is voted by
`uefi/drivers/Q2qL3cVoteDxe`. Only reads (authenticated GET) are used; nothing is written to the secure element.
Since 0.2.0 the device idles to D3 two seconds after the last handle is closed, stays in D0 while a handle is open and waits
50 ms after power-up before the first transfer.
