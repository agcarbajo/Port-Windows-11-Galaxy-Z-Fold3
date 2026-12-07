/*
 * q2q 2026-12-07 Q2QSECA (fingerprint front; scripts/build_q2qseca_ssdt.py). See the generator docstring.
 * TZ apps OS service node (qcsecapp) only, as the Lahaina MTP reference TLOG.
 */
DefinitionBlock ("", "SSDT", 2, "Q2Q   ", "Q2QSECA", 0x00000001)
{
    External (\_SB.PSUB, StrObj)

    Scope (\_SB)
    {
        Device (TLOG)
        {
            Name (_HID, "QCOM1AE4")
            Alias (\_SB.PSUB, _SUB)
            Name (_UID, Zero)
        }
    }
}
