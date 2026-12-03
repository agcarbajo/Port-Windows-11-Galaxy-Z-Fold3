/*
 * q2q 2026-11-24 Q2QMDSM (mobile data ladder R6): PEP0 _DSM UUID 8d5ca34c listing ONLY the modem. DRAFT, NOT APPLIED, qcpep use not audited yet.
 * Shape copied from the SM8350 reference (DSDT.dsl:2042-2215). The reference lists adsp, slpi, cdsp, modem and spss; here the other four
 * are left out so that this table cannot change how qcpep treats them. Function 5 returns AMSS._STA as in the reference.
 * The EU3e PEP0 has no _DSM (EU3d-DSDT.dsl:337-863), so this adds the method rather than replacing one. Base required: Q2QAMSS.
 */
DefinitionBlock ("", "SSDT", 2, "Q2Q   ", "Q2QMDSM", 0x00000001)
{
    External (\_SB.AMSS, DeviceObj)
    External (\_SB.AMSS._STA, MethodObj)
    External (\_SB.PEP0, DeviceObj)

    Scope (\_SB.PEP0)
    {
        Method (_DSM, 4, NotSerialized)
        {
            If ((ToBuffer (Arg0) == ToUUID ("8d5ca34c-ae83-4a2a-9dd1-a74ffead548b")))
            {
                Local0 = ToInteger (Arg2)
                If ((Local0 == Zero))
                {
                    If ((ToInteger (Arg1) == Zero))
                    {
                        Return (0x7E)
                    }

                    Return (Zero)
                }

                If ((Local0 == One))
                {
                    Return (Package (0x01)
                    {
                        Package (0x03)
                        {
                            "modem",
                            One,
                            0x05
                        }
                    })
                }

                If ((Local0 == 0x05))
                {
                    Return (\_SB.AMSS._STA ())
                }

                Return (Zero)
            }

            Return (Zero)
        }
    }
}
