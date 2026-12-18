/*
 * q2q 2026-12-17 Q2QCAM3 (Stage 3b/4: 6-CSIPHY MPCS + JPGE + VFE0 + all 5 Fold3 cameras incl. Inner UDC).
 */
DefinitionBlock ("", "SSDT", 2, "Q2Q   ", "Q2QCAM3", 0x00000001)
{
    External (\_SB.PSUB, StrObj)
    External (\_SB.PEP0, DeviceObj)
    External (\_SB.GIO0, DeviceObj)
    External (\_SB.MMU0, DeviceObj)
    External (\_SB.CAMP, DeviceObj)

    Scope (\_SB)
    {
        Device (MPCS)
        {
            Name (_DEP, Package (0x02)
            {
                \_SB.PEP0,
                \_SB.CAMP
            })
            Name (_HID, "QCOM1A98")
            Name (_UID, 0x18)
            Alias (\_SB.PSUB, _SUB)
            Method (_STA, 0, NotSerialized) { Return (0x0F) }
            Method (_CRS, 0, NotSerialized)
            {
                Name (RBUF, ResourceTemplate ()
                {
                    Memory32Fixed (ReadWrite, 0x0AC6A000, 0x00002000, )
                    Memory32Fixed (ReadWrite, 0x0AC6C000, 0x00002000, )
                    Memory32Fixed (ReadWrite, 0x0AC6E000, 0x00002000, )
                    Memory32Fixed (ReadWrite, 0x0AC70000, 0x00002000, )
                    Memory32Fixed (ReadWrite, 0x0AC72000, 0x00002000, )
                    Memory32Fixed (ReadWrite, 0x0AC74000, 0x00002000, )
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive, ,, ) { 0x000001FD }
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive, ,, ) { 0x000001FE }
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive, ,, ) { 0x000001FF }
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive, ,, ) { 0x000001E0 }
                })
                Return (RBUF)
            }
        }

        Device (JPGE)
        {
            Name (_DEP, Package (0x02)
            {
                \_SB.CAMP,
                \_SB.MMU0
            })
            Name (_HID, "QCOM1A33")
            Name (_UID, 0x17)
            Alias (\_SB.PSUB, _SUB)
            Method (_STA, 0, NotSerialized) { Return (0x0F) }
            Method (_CRS, 0, NotSerialized)
            {
                Name (RBUF, ResourceTemplate ()
                {
                    Memory32Fixed (ReadWrite, 0x0AC53000, 0x00004000, )
                    Memory32Fixed (ReadWrite, 0x0AC57000, 0x00004000, )
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive, ,, ) { 0x000001FA }
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive, ,, ) { 0x000001FB }
                })
                Return (RBUF)
            }
        }

        Device (VFE0)
        {
            Name (_DEP, Package (0x04)
            {
                \_SB.MMU0,
                \_SB.PEP0,
                \_SB.CAMP,
                \_SB.GIO0
            })
            Name (_HID, "QCOM1A25")
            Name (_UID, 0x16)
            Name (_CCA, 0x00)
            Alias (\_SB.PSUB, _SUB)
            Method (_STA, 0, NotSerialized) { Return (0x0F) }
            Method (_CRS, 0, NotSerialized)
            {
                Name (RBUF, ResourceTemplate ()
                {
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive, ,, ) { 0x000001ED }
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive, ,, ) { 0x000001E8 }
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive, ,, ) { 0x0000013F }
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive, ,, ) { 0x0000031F }
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive, ,, ) { 0x0000031E }
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive, ,, ) { 0x000001EF }
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive, ,, ) { 0x000001F5 }
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive, ,, ) { 0x00000188 }
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive, ,, ) { 0x00000319 }
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive, ,, ) { 0x00000318 }
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive, ,, ) { 0x000001FC }
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive, ,, ) { 0x000001F4 }
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive, ,, ) { 0x00000187 }
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive, ,, ) { 0x00000317 }
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive, ,, ) { 0x00000316 }
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive, ,, ) { 0x000001F1 }
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive, ,, ) { 0x000001F0 }
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive, ,, ) { 0x000001F3 }
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive, ,, ) { 0x000001F2 }
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive, ,, ) { 0x000002A1 }
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive, ,, ) { 0x000002A0 }
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive, ,, ) { 0x0000031C }
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive, ,, ) { 0x0000031A }
                })
                Return (RBUF)
            }
        }

        Device (CAMS)
        {
            Name (_DEP, Package (0x04)
            {
                \_SB.PEP0,
                \_SB.CAMP,
                \_SB.MPCS,
                \_SB.VFE0
            })
            Name (_HID, "QCOM1A26")
            Name (_UID, 0x10)
            Alias (\_SB.PSUB, _SUB)
            Method (_STA, 0, NotSerialized) { Return (0x0F) }
            Name (_PLD, Package (One)
            {
                ToPLD (
                    PLD_Revision           = 0x02,
                    PLD_IgnoreColor        = 0x01,
                    PLD_Panel              = "BACK",
                    PLD_VerticalPosition   = "UPPER",
                    PLD_HorizontalPosition = "LEFT",
                    PLD_Shape              = "ROUND",
                    PLD_GroupToken         = 0x01,
                    PLD_GroupPosition      = 0x01,
                    PLD_UserVisible        = 0x01)
            })
        }

        Device (CAMF)
        {
            Name (_DEP, Package (0x04)
            {
                \_SB.PEP0,
                \_SB.CAMP,
                \_SB.MPCS,
                \_SB.VFE0
            })
            Name (_HID, "QCOM1A06")
            Name (_UID, 0x11)
            Alias (\_SB.PSUB, _SUB)
            Method (_STA, 0, NotSerialized) { Return (0x0F) }
            Name (_PLD, Package (One)
            {
                ToPLD (
                    PLD_Revision           = 0x02,
                    PLD_IgnoreColor        = 0x01,
                    PLD_Panel              = "FRONT",
                    PLD_VerticalPosition   = "UPPER",
                    PLD_HorizontalPosition = "CENTER",
                    PLD_Shape              = "ROUND",
                    PLD_GroupToken         = 0x01,
                    PLD_GroupPosition      = 0x02,
                    PLD_UserVisible        = 0x01)
            })
        }

        Device (CAMU)
        {
            Name (_DEP, Package (0x04)
            {
                \_SB.PEP0,
                \_SB.CAMP,
                \_SB.MPCS,
                \_SB.VFE0
            })
            Name (_HID, "QCOM1ACF")
            Name (_UID, 0x12)
            Alias (\_SB.PSUB, _SUB)
            Method (_STA, 0, NotSerialized) { Return (0x0F) }
            Name (_PLD, Package (One)
            {
                ToPLD (
                    PLD_Revision           = 0x02,
                    PLD_IgnoreColor        = 0x01,
                    PLD_Panel              = "BACK",
                    PLD_VerticalPosition   = "UPPER",
                    PLD_HorizontalPosition = "CENTER",
                    PLD_Shape              = "ROUND",
                    PLD_GroupToken         = 0x01,
                    PLD_GroupPosition      = 0x03,
                    PLD_UserVisible        = 0x01)
            })
        }

        Device (CAMT)
        {
            Name (_DEP, Package (0x04)
            {
                \_SB.PEP0,
                \_SB.CAMP,
                \_SB.MPCS,
                \_SB.VFE0
            })
            Name (_HID, "QCOM1ACE")
            Name (_UID, 0x13)
            Alias (\_SB.PSUB, _SUB)
            Method (_STA, 0, NotSerialized) { Return (0x0F) }
            Name (_PLD, Package (One)
            {
                ToPLD (
                    PLD_Revision           = 0x02,
                    PLD_IgnoreColor        = 0x01,
                    PLD_Panel              = "BACK",
                    PLD_VerticalPosition   = "UPPER",
                    PLD_HorizontalPosition = "RIGHT",
                    PLD_Shape              = "ROUND",
                    PLD_GroupToken         = 0x01,
                    PLD_GroupPosition      = 0x04,
                    PLD_UserVisible        = 0x01)
            })
        }

        Device (CAMI)
        {
            Name (_DEP, Package (0x04)
            {
                \_SB.PEP0,
                \_SB.CAMP,
                \_SB.MPCS,
                \_SB.VFE0
            })
            Name (_HID, "QCOM1A99")
            Name (_UID, 0x14)
            Alias (\_SB.PSUB, _SUB)
            Method (_STA, 0, NotSerialized) { Return (0x0F) }
            Name (_PLD, Package (One)
            {
                ToPLD (
                    PLD_Revision           = 0x02,
                    PLD_IgnoreColor        = 0x01,
                    PLD_Panel              = "FRONT",
                    PLD_VerticalPosition   = "UPPER",
                    PLD_HorizontalPosition = "RIGHT",
                    PLD_Shape              = "ROUND",
                    PLD_GroupToken         = 0x01,
                    PLD_GroupPosition      = 0x05,
                    PLD_UserVisible        = 0x01)
            })
        }

    }
}
