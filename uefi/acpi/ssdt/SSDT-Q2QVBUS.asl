/*
 * q2q 2026-11-18 Q2QVBUS (USB host without external power): \_SB.VBS0 (HID Q2QC0B02) served by src/q2qbatt 0.2.0.0 in
 * its VBUS role (MAX77705 OTG boost, Samsung max77705_set_otg logic, interlocked: CCStat SOURCE, no CHGIN, SOC >= 15 %).
 * Replaces Q2QRHPC (rhproxy RHP4: the user-mode service hung opening it in session 0). Connections, in the order the
 * driver expects, all on \_SB.I2C8 (QUP wrap0 SE7 0x99C000, the bus BAT0 already uses; shared like RHP4 was):
 *   [0] 0x25 MAX77705 USB-C / PD block (CC_STATUS0)
 * v2 (q2qbatt 0.3): only 0x25; charger 0x69 / gauge 0x36 are reached through BAT0's own connections (BAT0 declares them
 * Exclusive: v1 made BAT0 fail with STATUS_DEVICE_BUSY in vb3).
 */
DefinitionBlock ("", "SSDT", 2, "Q2Q   ", "Q2QVBUS", 0x00000002)
{
    External (\_SB.I2C8, DeviceObj)

    Scope (\_SB)
    {
        Device (VBS0)
        {
            Name (_HID, "Q2QC0B02")
            Name (_UID, One)
            Name (_DEP, Package (0x01) { \_SB.I2C8 })
            Name (_CRS, ResourceTemplate ()
            {
                I2cSerialBusV2 (0x0025, ControllerInitiated, 400000, AddressingMode7Bit, "\\_SB.I2C8",
                    0x00, ResourceConsumer, , Shared, )
            })
            Method (_STA, 0, NotSerialized)
            {
                Return (0x0F)
            }
        }
    }
}
