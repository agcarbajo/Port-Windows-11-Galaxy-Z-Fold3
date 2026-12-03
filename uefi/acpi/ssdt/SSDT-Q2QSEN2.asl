/*
 * q2q 2026-11-24 Q2QSEN2 (sensors ladder S5): the qcSensors node, NOT APPLIED, NOT IN ANY IMAGE.
 * Copied verbatim from the SM8350 reference (src/mu_aloha_platforms/Platforms/SurfaceDuo2Pkg/Device/qcom-qrd8350/ACPI/DSDT.dsl:19763-19806):
 * HID QCOM1A93 (qcSensorsConfig8350 node 1, matched with _SUB = \_SB.PSUB = "MTP08350"), CID QCOM1A67 (qcSensors.inf), _DEP IPC0/SCSS/ARPC.
 * No _CRS in the reference: the sensors are reached through the SLPI (QMI over \.\IPC + FastRPC), not through resources.
 * The node 2 (QCOM1A94) of the config INF has no reference node and is not added. Needs Q2QARPC and Q2QSCSN in the image.
 * The _PLD is the reference's (MTP); the per-sensor orientation of this phone lives in the Samsung JSON (orient x/y/z), not here.
 */
DefinitionBlock ("", "SSDT", 2, "Q2Q   ", "Q2QSEN2", 0x00000001)
{
    External (\_SB.ARPC, DeviceObj)
    External (\_SB.IPC0, DeviceObj)
    External (\_SB.PSUB, StrObj)
    External (\_SB.SCSS, DeviceObj)

    Scope (\_SB)
    {
        Device (SEN2)
        {
            Name (_DEP, Package (0x03)  // _DEP: Dependencies
            {
                \_SB.IPC0, 
                \_SB.SCSS, 
                \_SB.ARPC
            })
            Name (_HID, "QCOM1A93")  // _HID: Hardware ID
            Alias (\_SB.PSUB, _SUB)
            Name (_CID, "QCOM1A67")  // _CID: Compatible ID
            Name (_PLD, Package (0x01)  // _PLD: Physical Location of Device
            {
                ToPLD (
                    PLD_Revision           = 0x2,
                    PLD_IgnoreColor        = 0x1,
                    PLD_Red                = 0x0,
                    PLD_Green              = 0x0,
                    PLD_Blue               = 0x0,
                    PLD_Width              = 0x0,
                    PLD_Height             = 0x0,
                    PLD_UserVisible        = 0x0,
                    PLD_Dock               = 0x0,
                    PLD_Lid                = 0x1,
                    PLD_Panel              = "TOP",
                    PLD_VerticalPosition   = "UPPER",
                    PLD_HorizontalPosition = "LEFT",
                    PLD_Shape              = "UNKNOWN",
                    PLD_GroupOrientation   = 0x0,
                    PLD_GroupToken         = 0x0,
                    PLD_GroupPosition      = 0x0,
                    PLD_Bay                = 0x0,
                    PLD_Ejectable          = 0x0,
                    PLD_EjectRequired      = 0x0,
                    PLD_CabinetNumber      = 0x0,
                    PLD_CardCageNumber     = 0x0,
                    PLD_Reference          = 0x0,
                    PLD_Rotation           = 0x0,
                    PLD_Order              = 0x0,
                    PLD_VerticalOffset     = 0xFFFF,
                    PLD_HorizontalOffset   = 0xFFFF)

            })
        }
    }
}
