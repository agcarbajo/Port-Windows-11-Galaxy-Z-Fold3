/*
 * q2q 2026-11-24 Q2QMDEP (mobile data ladder, after mdm9): a private node whose only job is to run the QCCI (QMI client)
 * initialization inside the qcmpss8350.sys image.
 * Evidence: mdm9 bugcheck 0xA, stack qcmpss state INITIALIZE_QMI_SERVICES -> QCCI lookup -> KeWaitForSingleObject on the
 * never-initialized global mutex (qcmpss+0x77568; init flag qcmpss+0x77994 = 0 in MEMORY.DMP). The only caller of the
 * QCCI init is EvtDeviceSelfManagedIoInit of the driver's "Qualcomm Subsystem Dependency Device" type (add 0xB4600), and
 * the stock qcmpss INF has no model for that type (the BSP's SSDD binds to the separate qcsubsys image).
 * Private HID, bound by build/q2q-mssdep-* (INF only, same qcmpss service and binary). No resources. _DEP: GLNK, IPC0,
 * because QCCI opens the IPC router interface. Base required: Q2QGLNK.
 */
DefinitionBlock ("", "SSDT", 2, "Q2Q   ", "Q2QMDEP", 0x00000001)
{
    External (\_SB.GLNK, DeviceObj)
    External (\_SB.IPC0, DeviceObj)

    Scope (\_SB)
    {
        Device (SSDM)
        {
            Name (_HID, "Q2QD1A20")
            Name (_UID, One)
            Name (_DEP, Package (0x02)
            {
                \_SB.GLNK,
                \_SB.IPC0
            })
            Method (_STA, 0, NotSerialized)
            {
                Return (0x0F)
            }
        }
    }
}
