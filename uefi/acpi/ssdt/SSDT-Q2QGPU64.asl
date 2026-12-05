/* GPU0 registry override: enables 64-bit GPU addressing in the Adreno driver. */
DefinitionBlock ("", "SSDT", 2, "QCOMM ", "Q2QGPU64", 1)
{
    External (\_SB.GPU0, DeviceObj)
    Scope (\_SB.GPU0)
    {
        Method (REGR, 0, NotSerialized)
        {
            Return (Package ()
            {
                Package () { "GPU64bAddrEnabled", One }
            })
        }
    }
}
