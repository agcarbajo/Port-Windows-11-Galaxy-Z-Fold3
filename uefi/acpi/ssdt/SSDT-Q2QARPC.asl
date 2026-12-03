/*
 * q2q 2026-11-23 Q2QARPC (sensors ladder, rung 4): only ARPC, the FastRPC device of qcadsprpc8350. NOT APPLIED.
 * Trial image = EU3d + Q2QGLNK (unchanged) + Q2QSSDD (unchanged) + this table, loaded last.
 * Copied field for field from the SM8350 reference
 * (src/mu_aloha_platforms/Platforms/SurfaceDuo2Pkg/Device/qcom-qrd8350/ACPI/DSDT.dsl:17087-17098).
 * HID: qcadsprpc8350.inf:56 ACPI\QCOM1A5C. No _CRS in the reference, so none here.
 * _DEP targets: MMU0 (EU3d-DSDT.dsl:864), GLNK (Q2QGLNK), SCM0 (:3048), IMM0 (:3020). ARPD, ADSP, SCSS and SEN2 are deliberately absent.
 */
DefinitionBlock ("", "SSDT", 2, "Q2Q   ", "Q2QARPC", 0x00000001)
{
    External (\_SB.GLNK, DeviceObj)
    External (\_SB.IMM0, DeviceObj)
    External (\_SB.MMU0, DeviceObj)
    External (\_SB.PSUB, StrObj)
    External (\_SB.SCM0, DeviceObj)

    Scope (\_SB)
    {
        Device (ARPC)
        {
            Name (_DEP, Package (0x04)
            {
                \_SB.MMU0,
                \_SB.GLNK,
                \_SB.SCM0,
                \_SB.IMM0
            })
            Name (_HID, "QCOM1A5C")
            Alias (\_SB.PSUB, _SUB)
        }
    }
}
