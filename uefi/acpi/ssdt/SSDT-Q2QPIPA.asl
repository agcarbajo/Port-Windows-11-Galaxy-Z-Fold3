/*
 * q2q 2026-11-24 Q2QPIPA (ipa7): static PEP device list for \_SB.IPA, so qcpep already knows the device when PoFx
 * prepares it (ipa2-ipa6: the IPA register accesses after PoFxActivateComponent reset the SoC; the only IPA_CORE vote
 * is in the driver's runtime registration of ipa_resources.bin, sent from IPAEvtDeviceAdd).
 * qcpep contract (static audit of qcpep8350.sys b5773ed4, the same binary as the phone's driver store):
 *   - the loader at 0x272018 evaluates \_SB.PEP0.STND and \_SB.PEP0.PREL; each string names a device-list method,
 *     byte-reversed ("DMPB" -> BPMD, REF STNX "XMPL" -> LPMX). The PREPARE handler (0x75570) waits for that load and
 *     then looks the device up by name (0xc5da0); not found -> not accepted.
 *   - device packages are parsed by the same DEVICE parser (0x2448d0) as the runtime registration (0x205e0).
 * Pairing: the DSDT of the base image is patched in ONE byte, STND {"DMPB"} -> {"DMPI"} (method IPMD below). PREL keeps
 * {"DMPB"} (BPMD, UFS0) unchanged.
 * QPAD[0] = the DSDT FPCC UFS0 package, byte-identical (checked by the build script), so STND still lists UFS0 exactly as
 * before. QPAD[1] = ipa_resources.bin of the BSP qcipa8350 package (b20b6c96), value by value: the same content the
 * driver already sends at runtime; only the time it reaches qcpep changes. Device evidence: DT q2q-bitj-merged.dts:16120
 * gives the IPA core clock as an RPMh clock (clocks = <0x37 0x16>, core_clk), i.e. the IP0 BCM behind ICBID IPA_CORE;
 * "/ipa/pc" is a resource defined inside qcpep (0x1b6530). No other platform's values are used.
 * Names IPMD and QPAD appear in no table of the base image (checked by the build script). NOT "IPCC": \_SB.PEP0.IPCC would
 * capture the relative IPCC in PEP0._DEP (the IPC controller \_SB.IPCC).
 * NTAD (mbbntad_resources.bin) is not listed: qcipa sends it in the same AddDevice call, before the IPA bus creates the
 * IPAB\QCOM1AD7 child, so its runtime entry already exists when that child is prepared.
 * Not added: the five-subsystem PEP0 _DSM. Base required: Q2QIPA (\_SB.IPA) and the patched DSDT.
 */
DefinitionBlock ("", "SSDT", 2, "Q2Q   ", "Q2QPIPA", 0x00000001)
{
    External (\_SB.PEP0, DeviceObj)

    Scope (\_SB.PEP0)
    {
        Method (IPMD, 0, NotSerialized)
        {
            Return (QPAD)
        }

        Name (QPAD, Package (0x02)
        {
            Package (0x05)
            {
                "DEVICE",
                "\\_SB.UFS0",
                Package (0x04)
                {
                    "COMPONENT",
                    Zero,
                    Package (0x02)
                    {
                        "FSTATE",
                        Zero
                    },

                    Package (0x02)
                    {
                        "FSTATE",
                        One
                    }
                },

                Package (0x02)
                {
                    "DSTATE",
                    Zero
                },

                Package (0x02)
                {
                    "DSTATE",
                    0x03
                }
            },

            Package (0x03)
            {
                "DEVICE",
                "\\_SB.IPA",
                Package (0x05)
                {
                    "COMPONENT",
                    Zero,
                    Package (0x03)
                    {
                        "FSTATE",
                        Zero,
                        Package (0x02)
                        {
                            "BUSARB",
                            Package (0x06)
                            {
                                0x03,
                                "ICBID_MASTER_IPA_CORE",
                                "ICBID_SLAVE_IPA_CORE",
                                0x9218,
                                Zero,
                                "HLOS_DRV"
                            }
                        }
                    },

                    Package (0x03)
                    {
                        "FSTATE",
                        One,
                        Package (0x02)
                        {
                            "BUSARB",
                            Package (0x06)
                            {
                                0x03,
                                "ICBID_MASTER_IPA_CORE",
                                "ICBID_SLAVE_IPA_CORE",
                                Zero,
                                Zero,
                                "HLOS_DRV"
                            }
                        }
                    },

                    Package (0x05)
                    {
                        "PSTATE_SET",
                        Zero,
                        Package (0x03)
                        {
                            "PSTATE",
                            Zero,
                            Package (0x02)
                            {
                                "NPARESOURCE",
                                Package (0x03)
                                {
                                    One,
                                    "/ipa/pc",
                                    Zero
                                }
                            }
                        },

                        Package (0x03)
                        {
                            "PSTATE",
                            One,
                            Package (0x02)
                            {
                                "NPARESOURCE",
                                Package (0x03)
                                {
                                    One,
                                    "/ipa/pc",
                                    One
                                }
                            }
                        },

                        Package (0x02)
                        {
                            "PREPARE_PSTATE",
                            Zero
                        }
                    }
                }
            }
        })
    }
}
