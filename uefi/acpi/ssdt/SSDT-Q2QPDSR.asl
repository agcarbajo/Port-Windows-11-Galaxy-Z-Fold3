/*
 * q2q 2026-11-24 Q2QPDSR (mobile data ladder, rung 1): only PDSR, the Protection Domain Service Registry. DRAFT, NOT APPLIED.
 * Copied field for field from the SM8350 reference
 * (src/mu_aloha_platforms/Platforms/SurfaceDuo2Pkg/Device/qcom-qrd8350/ACPI/DSDT.dsl:10847-10861).
 * HID: qcpdsr.inf:43 ACPI\QCOM1ADF. No _CRS in the reference, so none here.
 * Base required: EU3e + Q2QGLNK (GLNK, IPC0). EU3e alone does NOT define them.
 *
 * _SUB is kept on purpose: qcpdsr's JSON loader (RVA 0x29DA8) returns 0xC0000001 when the JSON key is missing, and that key is
 * only written by the qcsubsys_ext_* PDSR sections, which match ACPI\VEN_QCOM&DEV_1ADF&SUBSYS_MTP08350.
 * Deliberately absent: AMSS, QSM, RFS0, TFTP, IPA. Nothing in this table can reach PAS or auth-and-reset.
 */
DefinitionBlock ("", "SSDT", 2, "Q2Q   ", "Q2QPDSR", 0x00000001)
{
    External (\_SB.GLNK, DeviceObj)
    External (\_SB.IPC0, DeviceObj)
    External (\_SB.PEP0, DeviceObj)
    External (\_SB.PSUB, StrObj)

    Scope (\_SB)
    {
        Device (PDSR)
        {
            Name (_HID, "QCOM1ADF")
            Alias (\_SB.PSUB, _SUB)
            Name (_DEP, Package (0x03)
            {
                \_SB.PEP0,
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
