/*
 * q2q 2026-11-23 Q2QGLNK (sensors ladder): only GLNK (qcglink8350) and IPC0 (qcipcrouter8350). NOT APPLIED.
 * Both nodes are copied field for field from the SM8350 reference
 * (src/mu_aloha_platforms/Platforms/SurfaceDuo2Pkg/Device/qcom-qrd8350/ACPI/DSDT.dsl:17065-17085; qcom-mtp8350 is identical).
 * The only change is the order: GLNK is defined first so that IPC0._DEP is not a forward reference.
 *
 * No _CRS on purpose: the reference declares none. qcglink takes its physical addresses from the INF service parameters
 * (HWMutexReg 0x01F40000/0x20000, TZ_WONCE 0x01FD4000/8, IPC_REGISTER 0x17C0000C/4), not from ACPI.
 * HIDs: qcglink8350.inf:37 ACPI\QCOM1A84, qcipcrouter8350.inf:41 ACPI\QCOM1A0D (no SUBSYS in either match).
 * _DEP targets exist in the running EU3d DSDT: IPCC (EU3d-DSDT.dsl:305), RPEN (:3041); PSUB (:27).
 *
 * WARNING: starting qcglink is not read-only. It writes version[8] of the SMEM header and allocates SMEM items 0x4F, 0x4E and
 * 0x1A1; it bugchecks 0x121 if those fail. Its target-info path through TZ_WONCE has not been measured on this phone.
 */
DefinitionBlock ("", "SSDT", 2, "Q2Q   ", "Q2QGLNK", 0x00000001)
{
    External (\_SB.IPCC, DeviceObj)
    External (\_SB.PSUB, StrObj)
    External (\_SB.RPEN, DeviceObj)

    Scope (\_SB)
    {
        Device (GLNK)
        {
            Name (_DEP, Package (0x02)
            {
                \_SB.IPCC,
                \_SB.RPEN
            })
            Name (_HID, "QCOM1A84")
            Alias (\_SB.PSUB, _SUB)
            Name (_UID, Zero)
        }

        Device (IPC0)
        {
            Name (_DEP, Package (One)
            {
                \_SB.GLNK
            })
            Name (_HID, "QCOM1A0D")
            Alias (\_SB.PSUB, _SUB)
        }
    }
}
