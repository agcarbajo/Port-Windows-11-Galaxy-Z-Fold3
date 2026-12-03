/*
 * q2q 2026-11-24 Q2QIPA (mobile data ladder R8): IPA bus node for qcipa8350.sys under a PRIVATE HID.
 * Resources: REF (SurfaceDuo2Pkg qcom-qrd8350 DSDT:17160-17201, same SM8350 silicon and the same Qualcomm driver) in its
 * order: IPA registers 0x1E40000+0x60000, IPA IRQ GSIV 0x2AE, GSI block 0x1E00000+0x30000, GSI IRQ GSIV 0x1D0.
 * DT (firmware/dt/q2q-bitj-merged.dts:16120): ipa-base 0x1e00000+0x84000, gsi-base 0x1e04000+0x23000, ipa-irq SPI 0x28E
 * (= GSIV 0x2AE), gsi-irq SPI 0x1B0 (= GSIV 0x1D0). Both GSIVs and the GSI block match; REF's IPA window ends 0x1C000 past
 * the DT ipa-base end (mapping only, kept as the driver's contract). REF triggers kept (Edge).
 * _DEP as REF: PEP0, RPEN, TREE, MMU0, GLNK, IPC0. No _SUB: the private INF (build/q2q-ipa-pkg-*) matches ACPI\Q2QI1A6A,
 * so no stock or BSP IPA package can bind it. With no driver in the store the node stays in problem 28 (inert).
 * Base required: Q2QGLNK (GLNK, IPC0).
 */
DefinitionBlock ("", "SSDT", 2, "Q2Q   ", "Q2QIPA", 0x00000001)
{
    External (\_SB.PEP0, DeviceObj)
    External (\_SB.RPEN, DeviceObj)
    External (\_SB.TREE, DeviceObj)
    External (\_SB.MMU0, DeviceObj)
    External (\_SB.GLNK, DeviceObj)
    External (\_SB.IPC0, DeviceObj)

    Scope (\_SB)
    {
        Device (IPA)
        {
            Name (_DEP, Package (0x06)
            {
                \_SB.PEP0,
                \_SB.RPEN,
                \_SB.TREE,
                \_SB.MMU0,
                \_SB.GLNK,
                \_SB.IPC0
            })
            Name (_HID, "Q2QI1A6A")
            Name (_UID, Zero)
            Method (_CRS, 0, NotSerialized)
            {
                Return (ResourceTemplate ()
                {
                    Memory32Fixed (ReadWrite, 0x01E40000, 0x00060000, )
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive, ,, ) { 0x000002AE }
                    Memory32Fixed (ReadWrite, 0x01E00000, 0x00030000, )
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive, ,, ) { 0x000001D0 }
                })
            }
            Method (_STA, 0, NotSerialized)
            {
                Return (0x0F)
            }

            Device (NTAD)
            {
                Name (_ADR, One)
            }
        }
    }
}
