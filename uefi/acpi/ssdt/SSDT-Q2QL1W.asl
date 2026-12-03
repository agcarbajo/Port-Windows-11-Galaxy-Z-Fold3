/*
 * q2q 2026-11-27 Q2QL1W (USB-C video, candidate l1v2, NOT run): the L1 rail vote of Q2QL1V (2026-11-23, never run) rebased on the
 * daily UEFI 0bf3453a. In 0bf3453a PEP0.STND already returns "DMPI" (= IPMD, SSDT Q2QPIPA: UFS0 + IPA), so the 2026-11-23
 * candidate (STND "DMPB" -> "DMQL", list = UFS0 + USB0) no longer applies: it would drop the IPA entry of the daily image.
 * This table: LQMD = the two IPMD entries of Q2QPIPA (UFS0, IPA), byte for byte, + the USB0 entry of Q2QL1V, byte for byte
 * (D0: PPP_RESOURCE_ID_LDO1_B 912 mV, enabled, mode 7; D3: 0 V, disabled, mode 4 = SM8350 reference URS0.USB0), and _DEP of
 * USB0 on PEP0. DSDT edit, same length: STND "DMPI" -> "DMQL"; PREL keeps "DMPB"; IPMD stays defined and unused.
 * Single variable against 0bf3453a: USB0 becomes a PEP device with one PMIC vote. No clock, no QMP/DP register, no other rail.
 */
DefinitionBlock ("", "SSDT", 2, "Q2Q   ", "Q2QL1W", 0x00000001)
{
    External (\_SB.PEP0, DeviceObj)
    External (\_SB.USB0, DeviceObj)

    Scope (\_SB.USB0)
    {
        Name (_DEP, Package (0x01)
        {
            \_SB.PEP0
        })
    }

    Scope (\_SB.PEP0)
    {
        Method (LQMD, 0, NotSerialized)
        {
            Return (QL2C)
        }

        Name (QL2C, Package (0x03)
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
            },

            Package (0x05)
            {
                "DEVICE",
                "\\_SB.USB0",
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
                        "PSTATE",
                        Zero
                    }
                },

                Package (0x03)
                {
                    "DSTATE",
                    Zero,
                    Package (0x02)
                    {
                        "PMICVREGVOTE",
                        Package (0x06)
                        {
                            "PPP_RESOURCE_ID_LDO1_B",
                            One,
                            0x000DEA80,
                            One,
                            0x07,
                            Zero
                        }
                    }
                },

                Package (0x03)
                {
                    "DSTATE",
                    0x03,
                    Package (0x02)
                    {
                        "PMICVREGVOTE",
                        Package (0x06)
                        {
                            "PPP_RESOURCE_ID_LDO1_B",
                            One,
                            Zero,
                            Zero,
                            0x04,
                            Zero
                        }
                    }
                }
            }
        })
    }
}
