/* 2026-11-22: minimal ACPI node of the cover touch for the GPIO transport of q2q_stm_fold 0.4.0.0 (covbb1: the chip answers
 * on gpio72/73 without SE17/GSI). No QGP2, no CT17, no resources: the driver owns the four bus pads and the attn line. */
DefinitionBlock ("", "SSDT", 2, "QCOMM ", "Q2QCTBB", 1)
{
    Scope (\_SB)
    {
        Device (TSCV)
        {
            Name (_HID, "Q2QC0059")
            Name (_UID, One)
        }
    }
}
