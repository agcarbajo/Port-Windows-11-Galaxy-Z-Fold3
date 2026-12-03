/*
 * q2q 2026-11-24 Q2QAMSS (mobile data ladder R5): AMSS node WITHOUT _SUB, so the ext INF (ARB 6 BSP image, persistent ImagePath) cannot match.
 * Copied from the SM8350 reference (DSDT.dsl:10787-10814); the only changes are no _SUB (the reference has none either) and RFS0 -> RFSF
 * (private file-only RFS). IRQ 0x128 = SPI 0x108 as in the reference (Edge); the DT declares it level-high. Without configuration in
 * Class\<driver>\AMSS the driver is expected to fail cleanly and make no PIL call. Base required: Q2QGLNK, Q2QSSDD, Q2QPDSR, Q2QMRFS.
 */
DefinitionBlock ("", "SSDT", 2, "Q2Q   ", "Q2QAMSS", 0x00000001)
{
    External (\_SB.GLNK, DeviceObj)
    External (\_SB.IPC0, DeviceObj)
    External (\_SB.PDSR, DeviceObj)
    External (\_SB.PEP0, DeviceObj)
    External (\_SB.PILC, DeviceObj)
    External (\_SB.RFSF, DeviceObj)
    External (\_SB.RPEN, DeviceObj)
    External (\_SB.SSDD, DeviceObj)
    External (\_SB.TFTP, DeviceObj)

    Scope (\_SB)
    {
        Device (AMSS)
        {
            Name (_CCA, Zero)
            Name (_DEP, Package (0x09)
            {
                \_SB.PEP0,
                \_SB.GLNK,
                \_SB.PILC,
                \_SB.RFSF,
                \_SB.RPEN,
                \_SB.SSDD,
                \_SB.IPC0,
                \_SB.TFTP,
                \_SB.PDSR
            })
            Name (_HID, "QCOM1A1C")
            Method (_CRS, 0, NotSerialized)
            {
                Name (RBUF, ResourceTemplate ()
                {
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive, ,, )
                    {
                        0x00000128,
                    }
                })
                Return (RBUF)
            }
            Method (_STA, 0, NotSerialized)
            {
                Return (0x0F)
            }
        }
    }
}
