/*
 * q2q 2026-11-24 Q2QMRFS (mobile data ladder R2 + R3): TFTP and the file-only remote file system node. No AMSS, QSM or IPA.
 * TFTP is copied from the SM8350 reference (DSDT.dsl:10963-10975).
 * RFSF replaces the reference RFS0 (DSDT.dsl:17111-17158) with the PRIVATE id Q2QR1A15, bound only by
 * build/q2q-remotefs-files-20261124T004415Z. The stock qcremotefs package matches ACPI\QCOM1A15 and uses the real partitions, so
 * that id must never exist on this phone.
 * _CRS: qcremotefs keeps only the FIRST memory descriptor (PrepareHardware, RVA 0x79C4-0x7A0C), so only the rmtfs window is declared.
 * Revision 2: revision 1 used 0x82480000, which the mdm2 run showed is Windows RAM (run 0x80C00000-0x85200000); the audit's MPSS_EFS entry
 * does not exist in the q2q memory map. It never bound and no modem ran.
 * 0x89480000+0x280000 has the DT rmtfs size and is the top of the hole 0x88200000-0x89700000 inside "PIL Reserved": not Windows RAM, and no
 * DT region uses it on q2q (Samsung moved SLPI to 0x9C700000). It DOES overlap the BSP PIL SLPI reservation 0x88200000+0x1500000, so SLPI
 * must not be loaded at that base while this node exists. Whether MSS can access this window is NOT proven.
 * Base required: Q2QGLNK (IPC0).
 */
DefinitionBlock ("", "SSDT", 2, "Q2Q   ", "Q2QMRFS", 0x00000002)
{
    External (\_SB.IPC0, DeviceObj)
    External (\_SB.PSUB, StrObj)

    Scope (\_SB)
    {
        Device (TFTP)
        {
            Name (_HID, "QCOM1ADC")
            Alias (\_SB.PSUB, _SUB)
            Name (_DEP, Package (0x01)
            {
                \_SB.IPC0
            })
            Method (_STA, 0, NotSerialized)
            {
                Return (0x0F)
            }
        }

        Device (RFSF)
        {
            Name (_HID, "Q2QR1A15")
            Name (_UID, Zero)
            Name (_DEP, Package (0x01)
            {
                \_SB.IPC0
            })
            Method (_CRS, 0, NotSerialized)
            {
                Return (ResourceTemplate ()
                {
                    Memory32Fixed (ReadWrite, 0x89480000, 0x00280000, )
                })
            }
            Method (_STA, 0, NotSerialized)
            {
                Return (0x0F)
            }
        }
    }
}
