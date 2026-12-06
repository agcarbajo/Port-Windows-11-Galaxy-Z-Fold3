/*
 * q2q 2026-12-06 Q2QADSP (microphone front, audio plan step B; scripts/build_q2qadsp_ssdt.py). See the generator docstring.
 * ADSP (LPASS Q6) subsystem node only: no _SUB (the hook arms the Samsung image), no children.
 */
DefinitionBlock ("", "SSDT", 2, "Q2Q   ", "Q2QADSP", 0x00000002)
{
    External (\_SB.PEP0, DeviceObj)
    External (\_SB.PILC, DeviceObj)
    External (\_SB.GLNK, DeviceObj)
    External (\_SB.IPC0, DeviceObj)
    External (\_SB.RPEN, DeviceObj)
    External (\_SB.SSDD, DeviceObj)
    External (\_SB.ARPC, DeviceObj)
    External (\_SB.TFTP, DeviceObj)
    External (\_SB.PDSR, DeviceObj)
    External (\_SB.MMU0, DeviceObj)
    External (\_SB.IMM0, DeviceObj)
    External (\_SB.PSUB, StrObj)

    Scope (\_SB)
    {
        Device (ADSP)
        {
            Name (_DEP, Package (0x09)
            {
                \_SB.PEP0,
                \_SB.PILC,
                \_SB.GLNK,
                \_SB.IPC0,
                \_SB.RPEN,
                \_SB.SSDD,
                \_SB.ARPC,
                \_SB.TFTP,
                \_SB.PDSR
            })
            Name (_HID, "QCOM1A1B")
            Method (_STA, 0, NotSerialized)
            {
                Return (0x0F)
            }

            Method (_CRS, 0, NotSerialized)
            {
                Name (RBUF, ResourceTemplate ()
                {
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive, ,, )
                    {
                        0x00000206,
                    }
                })
                Return (RBUF)
            }

            Device (ADCM)
            {
                Alias (\_SB.PSUB, _SUB)
                Name (_ADR, One)
                Name (_DEP, Package (0x02)
                {
                    \_SB.MMU0,
                    \_SB.IMM0
                })
                Method (_STA, 0, NotSerialized)
                {
                    Return (0x0F)
                }

                Method (CHLD, 0, NotSerialized)
                {
                    Return (Package (0x01)
                    {
                        "ADCM\\QCOM1AC1"
                    })
                }
            }
        }
    }
}
