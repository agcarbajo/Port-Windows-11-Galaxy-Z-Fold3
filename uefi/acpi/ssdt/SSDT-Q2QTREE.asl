/* TrEE device (QCOM05DE) for the Qualcomm TrustZone driver. The _CRS pair is the native Lahaina
 * no-TGCM marker, not an address. */
DefinitionBlock ("", "SSDT", 2, "QCOMM ", "Q2QTREE ", 1)
{
    External (\_SB.PSUB, StrObj)
    Scope (\_SB)
    {
        Device (TREE)
        {
            Name (_HID, "QCOM05DE")
            Alias (\_SB.PSUB, _SUB)
            Name (_UID, Zero)
            // Native Lahaina no-TGCM marker. The original TrEE driver skips
            // mapping this pair; it is not an address of phone MMIO or RAM.
            Name (_CRS, ResourceTemplate ()
            {
                Memory32Fixed (ReadWrite, 0xDEADBEEF, 0xBEEFDEAD)
            })
        }
    }
}
