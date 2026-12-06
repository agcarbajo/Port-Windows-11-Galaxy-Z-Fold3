/*
 * q2q 2026-12-06 Q2QTZ (temperatures front; scripts/build_q2qtz_ssdt.py). See the generator docstring.
 * Zones:
 *   \_TZ.CPUL  CPU pequenos (cpu-0-0..3, cpuss-0/1)
 *   \_TZ.CPUB  CPU grandes (cpu-1-0..7)
 *   \_TZ.GPUS  GPU (gpuss-0/1)
 *   \_TZ.NSPS  NPU/DSP (nspss-0..2)
 *   \_TZ.DDRM  memoria (ddr)
 *   \_TZ.MDMS  modem (mdmss-0..3)
 *   \_TZ.CAMS  camara (camera-0/1)
 *   \_TZ.VIDS  video (video)
 *   \_TZ.AOSS  always-on (aoss-0/1)
 */
DefinitionBlock ("", "SSDT", 2, "Q2Q   ", "Q2QTZ", 0x00000001)
{
    Scope (\_TZ)
    {
        OperationRegion (TSR0, SystemMemory, 0x0C2630A0, 0x40)
        Field (TSR0, DWordAcc, NoLock, Preserve)
        {
            S00, 32,
            S01, 32,
            S02, 32,
            S03, 32,
            S04, 32,
            S05, 32,
            S06, 32,
            S07, 32,
            S08, 32,
            S09, 32,
            S0A, 32,
            S0B, 32,
            S0C, 32,
            S0D, 32,
            S0E, 32,
            S0F, 32
        }
        OperationRegion (TSR1, SystemMemory, 0x0C2650A0, 0x40)
        Field (TSR1, DWordAcc, NoLock, Preserve)
        {
            S10, 32,
            S11, 32,
            S12, 32,
            S13, 32,
            S14, 32,
            S15, 32,
            S16, 32,
            S17, 32,
            S18, 32,
            S19, 32,
            S1A, 32,
            S1B, 32,
            S1C, 32,
            S1D, 32,
            S1E, 32,
            S1F, 32
        }
        /* TM_SN_STATUS word -> tenths of Kelvin; 0 when VALID (bit 21) is clear */
        Method (TCVT, 1, NotSerialized)
        {
            If (!(Arg0 & 0x00200000)) { Return (Zero) }
            Local0 = (Arg0 & 0x0FFF)
            If ((Local0 & 0x0800)) { Return ((0x0AAC - (0x1000 - Local0))) }
            Return ((0x0AAC + Local0))
        }

        ThermalZone (CPUL)
        {
            Name (_TZP, 100)
            Method (_TMP, 0, Serialized)
            {
                Local3 = Zero
                Local0 = S01
                If (!(Local0 & 0x00200000)) { Local0 = S01 }
                If (!(Local0 & 0x00200000)) { Local0 = S01 }
                Local2 = TCVT (Local0)
                If ((Local2 > Local3)) { Local3 = Local2 }
                Local0 = S02
                If (!(Local0 & 0x00200000)) { Local0 = S02 }
                If (!(Local0 & 0x00200000)) { Local0 = S02 }
                Local2 = TCVT (Local0)
                If ((Local2 > Local3)) { Local3 = Local2 }
                Local0 = S03
                If (!(Local0 & 0x00200000)) { Local0 = S03 }
                If (!(Local0 & 0x00200000)) { Local0 = S03 }
                Local2 = TCVT (Local0)
                If ((Local2 > Local3)) { Local3 = Local2 }
                Local0 = S04
                If (!(Local0 & 0x00200000)) { Local0 = S04 }
                If (!(Local0 & 0x00200000)) { Local0 = S04 }
                Local2 = TCVT (Local0)
                If ((Local2 > Local3)) { Local3 = Local2 }
                Local0 = S05
                If (!(Local0 & 0x00200000)) { Local0 = S05 }
                If (!(Local0 & 0x00200000)) { Local0 = S05 }
                Local2 = TCVT (Local0)
                If ((Local2 > Local3)) { Local3 = Local2 }
                Local0 = S06
                If (!(Local0 & 0x00200000)) { Local0 = S06 }
                If (!(Local0 & 0x00200000)) { Local0 = S06 }
                Local2 = TCVT (Local0)
                If ((Local2 > Local3)) { Local3 = Local2 }
                Return (Local3)
            }
        }

        ThermalZone (CPUB)
        {
            Name (_TZP, 100)
            Method (_TMP, 0, Serialized)
            {
                Local3 = Zero
                Local0 = S07
                If (!(Local0 & 0x00200000)) { Local0 = S07 }
                If (!(Local0 & 0x00200000)) { Local0 = S07 }
                Local2 = TCVT (Local0)
                If ((Local2 > Local3)) { Local3 = Local2 }
                Local0 = S08
                If (!(Local0 & 0x00200000)) { Local0 = S08 }
                If (!(Local0 & 0x00200000)) { Local0 = S08 }
                Local2 = TCVT (Local0)
                If ((Local2 > Local3)) { Local3 = Local2 }
                Local0 = S09
                If (!(Local0 & 0x00200000)) { Local0 = S09 }
                If (!(Local0 & 0x00200000)) { Local0 = S09 }
                Local2 = TCVT (Local0)
                If ((Local2 > Local3)) { Local3 = Local2 }
                Local0 = S0A
                If (!(Local0 & 0x00200000)) { Local0 = S0A }
                If (!(Local0 & 0x00200000)) { Local0 = S0A }
                Local2 = TCVT (Local0)
                If ((Local2 > Local3)) { Local3 = Local2 }
                Local0 = S0B
                If (!(Local0 & 0x00200000)) { Local0 = S0B }
                If (!(Local0 & 0x00200000)) { Local0 = S0B }
                Local2 = TCVT (Local0)
                If ((Local2 > Local3)) { Local3 = Local2 }
                Local0 = S0C
                If (!(Local0 & 0x00200000)) { Local0 = S0C }
                If (!(Local0 & 0x00200000)) { Local0 = S0C }
                Local2 = TCVT (Local0)
                If ((Local2 > Local3)) { Local3 = Local2 }
                Local0 = S0D
                If (!(Local0 & 0x00200000)) { Local0 = S0D }
                If (!(Local0 & 0x00200000)) { Local0 = S0D }
                Local2 = TCVT (Local0)
                If ((Local2 > Local3)) { Local3 = Local2 }
                Local0 = S0E
                If (!(Local0 & 0x00200000)) { Local0 = S0E }
                If (!(Local0 & 0x00200000)) { Local0 = S0E }
                Local2 = TCVT (Local0)
                If ((Local2 > Local3)) { Local3 = Local2 }
                Return (Local3)
            }
        }

        ThermalZone (GPUS)
        {
            Name (_TZP, 100)
            Method (_TMP, 0, Serialized)
            {
                Local3 = Zero
                Local0 = S11
                If (!(Local0 & 0x00200000)) { Local0 = S11 }
                If (!(Local0 & 0x00200000)) { Local0 = S11 }
                Local2 = TCVT (Local0)
                If ((Local2 > Local3)) { Local3 = Local2 }
                Local0 = S12
                If (!(Local0 & 0x00200000)) { Local0 = S12 }
                If (!(Local0 & 0x00200000)) { Local0 = S12 }
                Local2 = TCVT (Local0)
                If ((Local2 > Local3)) { Local3 = Local2 }
                Return (Local3)
            }
        }

        ThermalZone (NSPS)
        {
            Name (_TZP, 100)
            Method (_TMP, 0, Serialized)
            {
                Local3 = Zero
                Local0 = S13
                If (!(Local0 & 0x00200000)) { Local0 = S13 }
                If (!(Local0 & 0x00200000)) { Local0 = S13 }
                Local2 = TCVT (Local0)
                If ((Local2 > Local3)) { Local3 = Local2 }
                Local0 = S14
                If (!(Local0 & 0x00200000)) { Local0 = S14 }
                If (!(Local0 & 0x00200000)) { Local0 = S14 }
                Local2 = TCVT (Local0)
                If ((Local2 > Local3)) { Local3 = Local2 }
                Local0 = S15
                If (!(Local0 & 0x00200000)) { Local0 = S15 }
                If (!(Local0 & 0x00200000)) { Local0 = S15 }
                Local2 = TCVT (Local0)
                If ((Local2 > Local3)) { Local3 = Local2 }
                Return (Local3)
            }
        }

        ThermalZone (DDRM)
        {
            Name (_TZP, 100)
            Method (_TMP, 0, Serialized)
            {
                Local3 = Zero
                Local0 = S17
                If (!(Local0 & 0x00200000)) { Local0 = S17 }
                If (!(Local0 & 0x00200000)) { Local0 = S17 }
                Local2 = TCVT (Local0)
                If ((Local2 > Local3)) { Local3 = Local2 }
                Return (Local3)
            }
        }

        ThermalZone (MDMS)
        {
            Name (_TZP, 100)
            Method (_TMP, 0, Serialized)
            {
                Local3 = Zero
                Local0 = S18
                If (!(Local0 & 0x00200000)) { Local0 = S18 }
                If (!(Local0 & 0x00200000)) { Local0 = S18 }
                Local2 = TCVT (Local0)
                If ((Local2 > Local3)) { Local3 = Local2 }
                Local0 = S19
                If (!(Local0 & 0x00200000)) { Local0 = S19 }
                If (!(Local0 & 0x00200000)) { Local0 = S19 }
                Local2 = TCVT (Local0)
                If ((Local2 > Local3)) { Local3 = Local2 }
                Local0 = S1A
                If (!(Local0 & 0x00200000)) { Local0 = S1A }
                If (!(Local0 & 0x00200000)) { Local0 = S1A }
                Local2 = TCVT (Local0)
                If ((Local2 > Local3)) { Local3 = Local2 }
                Local0 = S1B
                If (!(Local0 & 0x00200000)) { Local0 = S1B }
                If (!(Local0 & 0x00200000)) { Local0 = S1B }
                Local2 = TCVT (Local0)
                If ((Local2 > Local3)) { Local3 = Local2 }
                Return (Local3)
            }
        }

        ThermalZone (CAMS)
        {
            Name (_TZP, 100)
            Method (_TMP, 0, Serialized)
            {
                Local3 = Zero
                Local0 = S1C
                If (!(Local0 & 0x00200000)) { Local0 = S1C }
                If (!(Local0 & 0x00200000)) { Local0 = S1C }
                Local2 = TCVT (Local0)
                If ((Local2 > Local3)) { Local3 = Local2 }
                Local0 = S1D
                If (!(Local0 & 0x00200000)) { Local0 = S1D }
                If (!(Local0 & 0x00200000)) { Local0 = S1D }
                Local2 = TCVT (Local0)
                If ((Local2 > Local3)) { Local3 = Local2 }
                Return (Local3)
            }
        }

        ThermalZone (VIDS)
        {
            Name (_TZP, 100)
            Method (_TMP, 0, Serialized)
            {
                Local3 = Zero
                Local0 = S16
                If (!(Local0 & 0x00200000)) { Local0 = S16 }
                If (!(Local0 & 0x00200000)) { Local0 = S16 }
                Local2 = TCVT (Local0)
                If ((Local2 > Local3)) { Local3 = Local2 }
                Return (Local3)
            }
        }

        ThermalZone (AOSS)
        {
            Name (_TZP, 100)
            Method (_TMP, 0, Serialized)
            {
                Local3 = Zero
                Local0 = S00
                If (!(Local0 & 0x00200000)) { Local0 = S00 }
                If (!(Local0 & 0x00200000)) { Local0 = S00 }
                Local2 = TCVT (Local0)
                If ((Local2 > Local3)) { Local3 = Local2 }
                Local0 = S10
                If (!(Local0 & 0x00200000)) { Local0 = S10 }
                If (!(Local0 & 0x00200000)) { Local0 = S10 }
                Local2 = TCVT (Local0)
                If ((Local2 > Local3)) { Local3 = Local2 }
                Return (Local3)
            }
        }
    }
}
