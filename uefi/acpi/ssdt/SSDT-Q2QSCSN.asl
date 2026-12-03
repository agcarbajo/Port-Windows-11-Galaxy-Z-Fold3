/*
 * q2q 2026-11-23 Q2QSCSN (sensors ladder, rung 5a): SCSS node WITHOUT _SUB, for a node-only trial. NOT APPLIED.
 * Same as Q2QSCSS except that _SUB is deliberately omitted. qcsubsys_ext_scss8350.inf matches only
 * ACPI\VEN_QCOM&DEV_1A1F&SUBSYS_*, so without _SUB the extension (ImagePath, Interfaces, RSCS.bin) is not applied, while the base
 * qcsubsys8350.inf:51 still binds ACPI\QCOM1A1F. Expected: the driver fails its start cleanly and no image is loaded.
 * Mutually exclusive with Q2QSCSS: both define \_SB.SCSS. Load after Q2QGLNK, Q2QSSDD and Q2QARPC.
 * _CRS: GSIV 0x209 from the phone DT (PDC pin 9), not the reference's 0xC6. See Q2QSCSS.asl.
 */
DefinitionBlock ("", "SSDT", 2, "Q2Q   ", "Q2QSCSN", 0x00000001)
{
    External (\_SB.ARPC, DeviceObj)
    External (\_SB.GLNK, DeviceObj)
    External (\_SB.IPC0, DeviceObj)
    External (\_SB.PEP0, DeviceObj)
    External (\_SB.PILC, DeviceObj)
    External (\_SB.RPEN, DeviceObj)
    External (\_SB.SSDD, DeviceObj)

    Scope (\_SB)
    {
        Device (SCSS)
        {
            Name (_DEP, Package (0x07)
            {
                \_SB.PEP0,
                \_SB.PILC,
                \_SB.GLNK,
                \_SB.IPC0,
                \_SB.RPEN,
                \_SB.SSDD,
                \_SB.ARPC
            })
            Name (_HID, "QCOM1A1F")
            Method (_STA, 0, NotSerialized)
            {
                Return (0x0F)
            }

            Method (_CRS, 0, NotSerialized)
            {
                Name (RBUF, ResourceTemplate ()
                {
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive, ,, )
                    {
                        0x00000209,
                    }
                })
                Return (RBUF)
            }
        }
    }
}
