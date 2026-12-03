/*
 * q2q 2026-11-18 Q2QUSBH (USB host plan step 2): the primary USB controller (DWC3 / DWC_usb31 1.10a at 0x0A600000, DT
 * snps,dwc3 reg 0xa600000 len 0xd93c, interrupts <0 0x85 4> -> GSIV 0xA5, same as the Lahaina reference URS0.USB0) as a
 * plain generic xHCI (PNP0D10, inbox usbxhci). No URS0 / UFN0 / UCS0: Windows never uses the device role here, and the
 * TWRP / UEFI gadget paths re-initialise the core themselves (Linux dwc3 soft reset, UEFI UsbfnDwc3Dxe).
 * Under Windows the UEFI leaves the core powered and clocked in DEVICE mode, stopped (dwmr2 probe: GCTL 0x00102000,
 * DCTL RUN_STOP 0, GDSC/master/AXI on, USB3 pipe clock off). _INI and _PS0 (before usbxhci starts) therefore:
 *   1. if QSCRATCH_GENERAL_CFG (0x0A6F8808) bit0 PIPE_UTMI_CLK_SEL is clear: Linux dwc3-qcom dwc3_qcom_select_utmi_clk()
 *      (set PIPE_UTMI_CLK_DIS bit8, set PIPE_UTMI_CLK_SEL bit0 | PIPE3_PHYSTATUS_SW bit3, clear PIPE_UTMI_CLK_DIS):
 *      the USB3 PHY is not clocked, so the core runs USB 2.0 only from the UTMI clock;
 *   2. GCTL (0x0A60C110) PRTCAPDIR bits 13:12 = 1 (host), as Linux dwc3_set_prtcap(DWC3_GCTL_PRTCAP_HOST).
 * The values seen before the writes are kept in GBEF / QBEF (diagnostics only).
 * q2q 2026-11-23 v2: 0. RCLK turns on the DWC3 reference clock gcc_usb30_prim_mock_utmi_clk (CBCR 0x10F01C bit 0, Linux gcc-sm8350.c). uclk1: it was off
 * under Windows and MFINDEX did not run; with it on MFINDEX runs at 8 per ms. Only if GDSC and the master/AGGRE/CFG NOC branches are on and the RCG is at
 * XO with no divider; bounded wait (1 ms), previous value restored on timeout. RBEF = CBCR before, RRES = 1 already on, 2 enabled, 3 timeout, 4/6 guard.
 */
DefinitionBlock ("", "SSDT", 2, "Q2Q   ", "Q2QUSBH", 0x00000002)
{
    Scope (\_SB)
    {
        Device (USB0)
        {
            Name (_HID, "PNP0D10")
            Name (_CID, "PNP0D10")
            Name (_UID, Zero)
            Name (_CCA, Zero)
            Name (_S0W, Zero)
            Name (_CRS, ResourceTemplate ()
            {
                Memory32Fixed (ReadWrite, 0x0A600000, 0x0000D93C, )
                Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive, ,, ) { 0x000000A5 }
            })
            OperationRegion (DWGC, SystemMemory, 0x0A60C110, 0x04)
            Field (DWGC, DWordAcc, NoLock, Preserve)
            {
                GCTL, 32
            }
            OperationRegion (DWQS, SystemMemory, 0x0A6F8808, 0x04)
            Field (DWQS, DWordAcc, NoLock, Preserve)
            {
                QGCF, 32
            }
            Name (GBEF, 0xFFFFFFFF)
            Name (QBEF, 0xFFFFFFFF)
            OperationRegion (GCUS, SystemMemory, 0x0010F000, 0x84)
            Field (GCUS, DWordAcc, NoLock, Preserve)
            {
                Offset (0x04),
                UGDS, 32,
                Offset (0x10),
                UMST, 32,
                Offset (0x1C),
                UMCK, 32,
                Offset (0x3C),
                URCF, 32,
                Offset (0x50),
                UPDV, 32,
                Offset (0x7C),
                UAGR, 32,
                UCNC, 32
            }
            Name (RBEF, 0xFFFFFFFF)
            Name (RRES, Zero)
            Method (RCLK, 0, Serialized)
            {
                Store (UMCK, Local0)
                If (LEqual (RBEF, 0xFFFFFFFF))
                {
                    Store (Local0, RBEF)
                }
                If (LAnd (LEqual (And (Local0, 0x80000000), Zero), LEqual (And (Local0, One), One)))
                {
                    If (LEqual (RRES, Zero))
                    {
                        Store (One, RRES)
                    }
                    Return (Zero)
                }
                Store (UGDS, Local2)
                If (LOr (LEqual (Local2, 0xFFFFFFFF), LEqual (And (Local2, 0x80000000), Zero)))
                {
                    Store (0x04, RRES)
                    Return (Zero)
                }
                If (LOr (And (UMST, 0x80000000), LOr (And (UAGR, 0x80000000), And (UCNC, 0x80000000))))
                {
                    Store (0x04, RRES)
                    Return (Zero)
                }
                If (LOr (And (URCF, 0x371F), And (UPDV, 0x0F)))
                {
                    Store (0x06, RRES)
                    Return (Zero)
                }
                Store (Or (Local0, One), UMCK)
                Store (Zero, Local1)
                While (LAnd (LLess (Local1, 0x0A), LNotEqual (And (UMCK, 0x80000000), Zero)))
                {
                    Stall (0x64)
                    Increment (Local1)
                }
                If (LNotEqual (And (UMCK, 0x80000000), Zero))
                {
                    Store (Local0, UMCK)
                    Store (0x03, RRES)
                }
                Else
                {
                    Store (0x02, RRES)
                }
                Return (Zero)
            }
            Method (HOST, 0, Serialized)
            {
                RCLK ()
                Store (QGCF, Local1)
                If (LEqual (QBEF, 0xFFFFFFFF))
                {
                    Store (Local1, QBEF)
                }
                If (LEqual (And (Local1, One), Zero))
                {
                    Store (Or (Local1, 0x0100), QGCF)
                    Sleep (One)
                    Store (Or (QGCF, 0x09), QGCF)
                    Sleep (One)
                    Store (And (QGCF, 0xFFFFFEFF), QGCF)
                    Sleep (One)
                }
                Store (GCTL, Local0)
                If (LEqual (GBEF, 0xFFFFFFFF))
                {
                    Store (Local0, GBEF)
                }
                Store (Or (And (Local0, 0xFFFFCFFF), 0x1000), GCTL)
            }
            Method (_INI, 0, NotSerialized)
            {
                HOST ()
            }
            Method (_PS0, 0, NotSerialized)
            {
                HOST ()
            }
            Method (_PS3, 0, NotSerialized)
            {
            }
            Method (_STA, 0, NotSerialized)
            {
                Return (0x0F)
            }
        }
    }
}
