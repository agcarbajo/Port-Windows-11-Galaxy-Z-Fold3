/*
 * q2q 2026-12-17 Q2QCAMP (Stage 2b Camera Platform, SM8350 DT verified).
 * CPAS_TOP 0x0AC40000/0x1000, CAMNOC 0x0AC42000/0x8000, CCI0 0x0AC4F000/0x1000, CCI1 0x0AC50000/0x1000.
 * IRQs: CCI0 0x1EC, CCI1 0x12F, CAMNOC 0x1EB (GIC SPI + 0x20 from live-twrp-bitj.dts).
 */
DefinitionBlock ("", "SSDT", 2, "Q2Q   ", "Q2QCAMP", 0x00000001)
{
    External (\_SB.PSUB, StrObj)
    External (\_SB.PEP0, DeviceObj)
    External (\_SB.GIO0, DeviceObj)
    External (\_SB.MMU0, DeviceObj)
    External (\_SB.ARPC, DeviceObj)

    Scope (\_SB)
    {
        Device (CAMP)
        {
            Name (_DEP, Package (0x04)
            {
                \_SB.PEP0,
                \_SB.GIO0,
                \_SB.MMU0,
                \_SB.ARPC
            })
            Name (_HID, "QCOM1A32")
            Name (_UID, 0x1B)
            Alias (\_SB.PSUB, _SUB)
            Method (_STA, 0, NotSerialized)
            {
                Return (0x0F)
            }
            Method (_CRS, 0, NotSerialized)
            {
                Name (RBUF, ResourceTemplate ()
                {
                    Memory32Fixed (ReadWrite, 0x0AC40000, 0x00001000, )
                    Memory32Fixed (ReadWrite, 0x0AC42000, 0x00008000, )
                    Memory32Fixed (ReadWrite, 0x0AC4F000, 0x00001000, )
                    Memory32Fixed (ReadWrite, 0x0AC50000, 0x00001000, )
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive, ,, ) { 0x000001EC }
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive, ,, ) { 0x0000012F }
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive, ,, ) { 0x000001EB }
                })
                Return (RBUF)
            }
        }
    }
}
