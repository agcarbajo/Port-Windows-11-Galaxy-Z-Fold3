/*
 * q2q 2026-12-09 Q2QESE (fingerprint front; scripts/build_q2qese_ssdt.py). See the generator docstring.
 * QUP_1_SE_0 I2C controller and the K250A secure element client (0x23).
 */
DefinitionBlock ("", "SSDT", 2, "Q2Q   ", "Q2QESE", 0x00000001)
{
    External (\_SB.PSUB, StrObj)
    External (\_SB.PEP0, DeviceObj)

    Scope (\_SB)
    {
        Device (I2C9)
        {
            Name (_HID, "QCOM1A10")
            Alias (\_SB.PSUB, _SUB)
            Name (_UID, 0x09)
            Name (_DEP, Package (0x01) { \_SB.PEP0 })
            Name (_CCA, Zero)
            Name (_STR, Unicode ("QUP_1_SE_0"))
            Method (_CRS, 0, Serialized)
            {
                Name (RBUF, ResourceTemplate ()
                {
                    Memory32Fixed (ReadWrite, 0x00A80000, 0x00004000, )
                    Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive, ,, ) { 0x00000181 }
                })
                Return (RBUF)
            }
        }

        Device (ESE0)
        {
            Name (_HID, "Q2QE0250")
            Name (_UID, One)
            Name (_DEP, Package (0x01) { \_SB.I2C9 })
            Method (_STA, 0, NotSerialized) { Return (0x0F) }
            Method (_CRS, 0, NotSerialized)
            {
                Name (RBUF, ResourceTemplate ()
                {
                    I2cSerialBusV2 (0x0023, ControllerInitiated, 0x00061A80, AddressingMode7Bit, "\\_SB.I2C9", 0x00, ResourceConsumer, , Exclusive, )
                })
                Return (RBUF)
            }
        }
    }
}
