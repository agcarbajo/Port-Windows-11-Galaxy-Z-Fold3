/*
 * q2q 2026-11-23 Q2QSSDD (sensors ladder, rung 3): only SSDD, the Subsystem Dependency Device of qcsubsys8350. NOT APPLIED.
 * Trial image = EU3d + Q2QGLNK (unchanged) + this table, loaded after Q2QGLNK.
 * Copied field for field from the SM8350 reference
 * (src/mu_aloha_platforms/Platforms/SurfaceDuo2Pkg/Device/qcom-qrd8350/ACPI/DSDT.dsl:10833-10845).
 * HID: qcsubsys8350.inf:48 ACPI\QCOM1A20. No _CRS in the reference, so none here. Only dependency: \_SB.GLNK.
 *
 * Deliberately absent: SCSS, ADSP, CDSP, SPSS, AMSS, PDSR, ARPC, SEN2. qcsubsys dispatches AddDevice on the device description:
 * "Qualcomm(R) Subsystem Dependency Device" -> 0xA55B0, which never reaches the subsystem state machine at 0xACBE0.
 */
DefinitionBlock ("", "SSDT", 2, "Q2Q   ", "Q2QSSDD", 0x00000001)
{
    External (\_SB.GLNK, DeviceObj)
    External (\_SB.PSUB, StrObj)

    Scope (\_SB)
    {
        Device (SSDD)
        {
            Name (_HID, "QCOM1A20")
            Alias (\_SB.PSUB, _SUB)
            Name (_DEP, Package (One)
            {
                \_SB.GLNK
            })
            Method (_STA, 0, NotSerialized)
            {
                Return (0x0F)
            }
        }
    }
}
