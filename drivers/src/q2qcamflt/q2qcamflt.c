/* SPDX-License-Identifier: GPL-2.0-only
 * q2qcamflt (2026-12-17): KMDF Upper Filter on Qualcomm Camera Platform (ACPI\QCOM1A32 / qccamplatform8350.sys)
 * for Samsung Galaxy Z Fold3 (SM-F926B / q2q) all-5-cameras bring-up:
 *   1. Intercepts IOCTL 0x002326A7 (GET_PRIVATE_CONTROL_FUNCTION_TABLE) on completion and wraps
 *      CAMP's PrivateControl callback (offset +0x30 in output struct, context at +0x28).
 *   2. Manages Fold3 hardware camera rails & resets (reference-counted per sensor master slot):
 *        - Master 0 (CCI0_M0, Rear Main IMX555):    main s2mpb02 LDO3/1/7/14 + BUCK2, rst gpio136
 *        - Master 1 (CCI0_M1, Cover Front IMX471):  main s2mpb02 LDO5/9/15 + BUCK2, rst gpio202, cam_cc_csiphy5 + csi5phytimer
 *        - Master 2 (CCI1_M0, Rear UW S5K2LA/258):  main s2mpb02 LDO4/6/12 + BUCK2, rst gpio106, cam_cc_csiphy4 + csi4phytimer
 *        - Master 4 (Virtual QUP SE11 gpio48/49, Rear Tele S5K3M5/HI1337):
 *              main s2mpb02 BUCK1/2 + LDO6/17 + gpio116 core LDO, rst gpio93 + full I2C emulation on gpio48/49
 *        - Master 5 (Virtual QUP SE6 gpio28/29, Inner UDC IMX374):
 *              sub s2mpb02 LDO3/7/13 + pca953x@22 pin 21 reset (gpio171/172 + gpio122)
 *              + full I2C emulation on gpio28/29
 *              + sets volatile HKLM\SYSTEM\CurrentControlSet\Services\Q2qA660Pnp\Live\UdcMaskActive = 1 (on) / 0 (off)
 *                so Q2qA660Pnp toggles the Inner OLED UDC Self-Mask (DSI0: F0 5A 5A / 7A 05 00 00 00|02 / F0 A5 A5).
 *   3. Forwards all CCI (masters 0..3) and non-I2C CAMP PrivateControl calls transparently to qccamplatform8350.sys.
 */
#include <ntddk.h>
#include <wdf.h>

#ifndef ARM64_CNTVCT
#define ARM64_CNTVCT 0x5F02
#endif

#define IOCTL_CAMP_GET_PRIVATE_TABLE   0x002326A7u

#define CAMP_I2C_INIT                  0x00232003u
#define CAMP_I2C_DEINIT                0x00232007u
#define CAMP_I2C_READ                  0x0023200Bu
#define CAMP_I2C_WRITE                 0x0023200Fu
#define CAMP_I2C_SET_FREQ              0x00232013u
#define CAMP_POWER_ACQUIRE             0x00232017u
#define CAMP_POWER_RELEASE             0x0023201Bu
#define CAMP_I2C_SEQ_WRITE             0x00232033u
#define CAMP_I2C_ASYNC_SEQ_WRITE       0x0023203Fu
#define CAMP_I2C_ASYNC_WRITE           0x00232047u
#define CAMP_I2C_WAIT_SYNC             0x0023204Bu
#define CAMP_I2C_WRITE_DELAY           0x0023204Fu

#define TLMM_PAGE(pin)     (0x0F100000ULL + 0x1000ULL * (ULONGLONG)(pin))
#define GCC_CAM_BASE       0x00126000ULL
#define CAM_CC_PHY_BASE    0x0AD0E000ULL

#define CFG_OE             0x200u
#define CFG_FUNC(c)        (((c) >> 2) & 0xFu)
#define IO_IN              1u
#define IO_OUT             2u

#define PMIC_ADDR          0x59
#define PMIC_REG_BST2      0x1D
#define PMIC_LDO_EN        0x80
#define PMIC_BUCK_EN       0xC0

#define PCA_ADDR           0x22
#define PCA_OUT2           0x06
#define PCA_DIR2           0x0E
#define PCA_PIN21_BIT      0x20

typedef ULONG (*PFN_CAMP_PRIVATE_CONTROL)(
    PVOID Ctx,
    ULONG IoControlCode,
    PVOID InBuf,
    ULONG InLen,
    PVOID OutBuf,
    ULONG OutLen
);

#pragma pack(push, 1)
typedef struct _CAMP_I2C_PKT {
    ULONG  Reserved0;      /* +0x00 */
    ULONG  FreqKhz;        /* +0x04 */
    UCHAR  SlaveAddr8;     /* +0x08 */
    UCHAR  Pad09[3];       /* +0x09 */
    ULONG  Flags;          /* +0x0C: bit1=2-byte reg addr */
    ULONGLONG Reserved10;  /* +0x10 */
    PVOID  DataPtr;        /* +0x18 */
    PVOID  ExtraPtr;       /* +0x20 */
    USHORT RegAddr;        /* +0x28 */
    USHORT DataLen;        /* +0x2A */
    USHORT Count;          /* +0x2C */
    UCHAR  Pad2E[14];      /* +0x2E */
    ULONG  I2cMasterIndex; /* +0x3C */
} CAMP_I2C_PKT;

typedef struct _CAMP_REG_ARRAY_ENTRY {
    USHORT RegAddr;        /* +0x00 */
    USHORT RegData;        /* +0x02: native LE (MSB first on wire when DataLen == 2) */
    ULONG  DelayUs;        /* +0x04 */
} CAMP_REG_ARRAY_ENTRY;

typedef struct _CAMP_SEQ_ENTRY {
    ULONG  Op;             /* +0x00: 1=SET_SID, 8=WRITE, 2/0x40=WAIT */
    ULONG  Reserved4;      /* +0x04 */
    USHORT Field8;         /* +0x08: master (op=1) or regAddr (op=8) */
    USHORT FieldA;         /* +0x0A: [low=sid, high=slaveAddr8] (op=1) or regData (op=8) */
    UCHAR  ByteC;          /* +0x0C: addrBytes (op=8) or waitUnitLo (op=2/0x40) */
    UCHAR  ByteD;          /* +0x0D: dataBytes (op=8) or waitUnitHi */
    USHORT FieldE;         /* +0x0E: waitVal (op=2/0x40) */
} CAMP_SEQ_ENTRY;
#pragma pack(pop)

typedef struct {
    volatile ULONG *Sda;
    volatile ULONG *Scl;
    ULONG ReleasedSda;
    ULONG ReleasedScl;
    ULONG HalfUs;
} I2C_BUS;

typedef struct {
    UCHAR Reg;
    UCHAR Orig;
    BOOLEAN Saved;
} SAVED_REG;

typedef struct {
    LONG RefCount;
    SAVED_REG PmicSaved[8];
    ULONG PmicSavedCount;
    BOOLEAN IsSubPmic;
    UCHAR PcaOrigOut2;
    UCHAR PcaOrigDir2;
    BOOLEAN PcaSaved;
    ULONG RstPin;
    ULONG RstOrigCfg;
    ULONG RstOrigIo;
    BOOLEAN RstSaved;
    ULONG ExtraPin;
    ULONG ExtraOrigCfg;
    ULONG ExtraOrigIo;
    BOOLEAN ExtraSaved;
    BOOLEAN SelfEnabledMclk;
    BOOLEAN CampPowerHeld;
    BOOLEAN HasWrittenI2c;
} SLOT_STATE;

static PFN_CAMP_PRIVATE_CONTROL g_OrigFn = NULL;
static PVOID g_OrigCtx = NULL;
static KEVENT g_Lock;
static BOOLEAN g_LockInit = FALSE;
static SLOT_STATE g_Slots[6];
static LONG g_MclkSelfRef[4] = {0, 0, 0, 0};
static LONG g_PmicRegRef[2][64];
static UCHAR g_PmicRegOrig[2][64];
static volatile LONG g_StatCalls = 0;
static volatile LONG g_StatVirtI2c = 0;
static volatile LONG g_StatUdcMask = 0;
static volatile LONG g_StatPreStart = 0;
static volatile LONG g_StatTableHooked = 0;
static volatile LONG g_StatSlotMask = 0;
static volatile LONG g_StatLastIoctl = 0;
static volatile LONG g_StatInitOk = 0;
static volatile LONG g_StatReadOk = 0;

/* ---- MMIO & Delay helpers ---- */
static VOID SleepMs(ULONG ms)
{
    LARGE_INTEGER t;
    if (KeGetCurrentIrql() > PASSIVE_LEVEL) {
        while (ms--) KeStallExecutionProcessor(1000);
        return;
    }
    t.QuadPart = -(LONGLONG)ms * 10000LL;
    KeDelayExecutionThread(KernelMode, FALSE, &t);
}

static volatile ULONG *MapReg(ULONGLONG pa_u64, SIZE_T sz)
{
    PHYSICAL_ADDRESS pa;
    pa.QuadPart = (LONGLONG)pa_u64;
    return (volatile ULONG *)MmMapIoSpaceEx(pa, sz, PAGE_READWRITE | PAGE_NOCACHE);
}

static VOID UnmapReg(volatile ULONG *p, SIZE_T sz)
{
    if (p) MmUnmapIoSpace((PVOID)p, sz);
}

/* ---- Open-drain I2C bit-bang ---- */
static VOID I2cDelayHalf(ULONG halfUs)
{
    ULONGLONG ticks = (ULONGLONG)halfUs * 24ULL; /* 19.2 MHz CNTVCT: 24 ticks = 1.25 us (~400 kHz for halfUs=1) */
    ULONGLONG start = _ReadStatusReg(ARM64_CNTVCT);
    while ((_ReadStatusReg(ARM64_CNTVCT) - start) < ticks) {
        __yield();
    }
}

static VOID LineSda(const I2C_BUS *b, BOOLEAN high)
{
    if (high) {
        WRITE_REGISTER_ULONG((PULONG)b->Sda, b->ReleasedSda);
    } else {
        WRITE_REGISTER_ULONG((PULONG)(b->Sda + 1), 0);
        WRITE_REGISTER_ULONG((PULONG)b->Sda, b->ReleasedSda | CFG_OE);
    }
}

static VOID LineScl(const I2C_BUS *b, BOOLEAN high)
{
    if (high) {
        WRITE_REGISTER_ULONG((PULONG)b->Scl, b->ReleasedScl);
    } else {
        WRITE_REGISTER_ULONG((PULONG)(b->Scl + 1), 0);
        WRITE_REGISTER_ULONG((PULONG)b->Scl, b->ReleasedScl | CFG_OE);
    }
}

static BOOLEAN GetLine(volatile ULONG *cfg)
{
    return (READ_REGISTER_ULONG((PULONG)(cfg + 1)) & IO_IN) != 0;
}

static BOOLEAN SclHigh(const I2C_BUS *b)
{
    ULONG w;
    LineScl(b, TRUE);
    for (w = 0; w < 1000 && !GetLine(b->Scl); w++) KeStallExecutionProcessor(1);
    I2cDelayHalf(b->HalfUs);
    return GetLine(b->Scl);
}

static VOID I2cStart(const I2C_BUS *b)
{
    LineSda(b, TRUE); I2cDelayHalf(b->HalfUs);
    SclHigh(b);
    LineSda(b, FALSE); I2cDelayHalf(b->HalfUs);
    LineScl(b, FALSE); I2cDelayHalf(b->HalfUs);
}

static VOID I2cStop(const I2C_BUS *b)
{
    LineSda(b, FALSE); I2cDelayHalf(b->HalfUs);
    SclHigh(b);
    LineSda(b, TRUE); I2cDelayHalf(b->HalfUs);
}

static BOOLEAN I2cWriteByte(const I2C_BUS *b, UCHAR v)
{
    LONG bit;
    BOOLEAN ack;
    for (bit = 7; bit >= 0; bit--) {
        LineSda(b, ((v >> bit) & 1) != 0);
        I2cDelayHalf(b->HalfUs);
        SclHigh(b);
        LineScl(b, FALSE);
    }
    LineSda(b, TRUE); I2cDelayHalf(b->HalfUs);
    SclHigh(b);
    ack = !GetLine(b->Sda);
    LineScl(b, FALSE); I2cDelayHalf(b->HalfUs);
    return ack;
}

static UCHAR I2cReadByte(const I2C_BUS *b, BOOLEAN ack)
{
    LONG bit;
    UCHAR v = 0;
    LineSda(b, TRUE);
    for (bit = 7; bit >= 0; bit--) {
        I2cDelayHalf(b->HalfUs);
        SclHigh(b);
        v = (UCHAR)((v << 1) | (GetLine(b->Sda) ? 1u : 0u));
        LineScl(b, FALSE);
    }
    LineSda(b, !ack); I2cDelayHalf(b->HalfUs);
    SclHigh(b);
    LineScl(b, FALSE);
    LineSda(b, TRUE); I2cDelayHalf(b->HalfUs);
    return v;
}

static BOOLEAN I2cBusIdle(const I2C_BUS *b)
{
    ULONG k;
    LineSda(b, TRUE); LineScl(b, TRUE);
    I2cDelayHalf(b->HalfUs * 4u);
    for (k = 0; k < 9 && !GetLine(b->Sda); k++) {
        LineScl(b, FALSE); I2cDelayHalf(b->HalfUs); SclHigh(b);
    }
    I2cStop(b);
    return GetLine(b->Sda) && GetLine(b->Scl);
}

static BOOLEAN I2cRead8(const I2C_BUS *b, UCHAR addr7, UCHAR reg, UCHAR *val)
{
    I2cStart(b);
    if (!I2cWriteByte(b, (UCHAR)(addr7 << 1)) || !I2cWriteByte(b, reg)) { I2cStop(b); return FALSE; }
    I2cStart(b);
    if (!I2cWriteByte(b, (UCHAR)((addr7 << 1) | 1))) { I2cStop(b); return FALSE; }
    *val = I2cReadByte(b, FALSE);
    I2cStop(b);
    return TRUE;
}

static BOOLEAN I2cWrite8Checked(const I2C_BUS *b, UCHAR addr7, UCHAR reg, UCHAR val)
{
    ULONG tries;
    UCHAR rb = 0;
    for (tries = 0; tries < 4; tries++) {
        BOOLEAN ok;
        if (tries) SleepMs(4);
        if (!I2cBusIdle(b)) continue;
        I2cStart(b);
        ok = I2cWriteByte(b, (UCHAR)(addr7 << 1)) && I2cWriteByte(b, reg) && I2cWriteByte(b, val);
        I2cStop(b);
        if (ok && I2cRead8(b, addr7, reg, &rb) && rb == val) return TRUE;
    }
    return FALSE;
}

/* ---- s2mpb02 / pca953x / cam_cc CSIPHY4-5 helpers ---- */
static BOOLEAN PmicOpen(BOOLEAN isSub, I2C_BUS *b, ULONG *origSda, ULONG *origScl)
{
    ULONG sdaPin = isSub ? 76u : 78u;
    ULONG sclPin = isSub ? 77u : 79u;
    ULONG tries;
    UCHAR bst2 = 0;
    b->Sda = MapReg(TLMM_PAGE(sdaPin), 8);
    b->Scl = MapReg(TLMM_PAGE(sclPin), 8);
    if (!b->Sda || !b->Scl) { UnmapReg(b->Sda, 8); UnmapReg(b->Scl, 8); b->Sda = b->Scl = NULL; return FALSE; }
    *origSda = READ_REGISTER_ULONG((PULONG)b->Sda);
    *origScl = READ_REGISTER_ULONG((PULONG)b->Scl);
    if (CFG_FUNC(*origSda) != 0 || CFG_FUNC(*origScl) != 0) {
        UnmapReg(b->Sda, 8); UnmapReg(b->Scl, 8); b->Sda = b->Scl = NULL; return FALSE;
    }
    b->ReleasedSda = 0; b->ReleasedScl = 0; b->HalfUs = 5;
    for (tries = 0; tries < 5; tries++) {
        if (tries) SleepMs(8);
        if (I2cBusIdle(b) && I2cRead8(b, PMIC_ADDR, PMIC_REG_BST2, &bst2) && bst2 == 0x90) return TRUE;
    }
    LineSda(b, TRUE); LineScl(b, TRUE);
    WRITE_REGISTER_ULONG((PULONG)b->Sda, *origSda & ~CFG_OE);
    WRITE_REGISTER_ULONG((PULONG)b->Scl, *origScl & ~CFG_OE);
    UnmapReg(b->Sda, 8); UnmapReg(b->Scl, 8); b->Sda = b->Scl = NULL;
    return FALSE;
}

static VOID PmicClose(I2C_BUS *b, ULONG origSda, ULONG origScl)
{
    if (!b->Sda || !b->Scl) return;
    LineSda(b, TRUE); LineScl(b, TRUE);
    WRITE_REGISTER_ULONG((PULONG)b->Sda, origSda & ~CFG_OE);
    WRITE_REGISTER_ULONG((PULONG)b->Scl, origScl & ~CFG_OE);
    UnmapReg(b->Sda, 8); UnmapReg(b->Scl, 8); b->Sda = b->Scl = NULL;
}

static BOOLEAN PmicWriteRegRef(const I2C_BUS *b, BOOLEAN isSub, UCHAR reg, UCHAR targetVal, UCHAR preMask, UCHAR preVal, BOOLEAN usePre, SLOT_STATE *st)
{
    ULONG bus = isSub ? 1u : 0u;
    UCHAR orig = 0;
    if (reg >= 64u || st->PmicSavedCount >= 8u) return FALSE;
    if (g_PmicRegRef[bus][reg] == 0) {
        if (!I2cRead8(b, PMIC_ADDR, reg, &orig)) return FALSE;
        if (usePre && (orig & 0x7Fu) != (targetVal & 0x7Fu)) {
            if (!I2cWrite8Checked(b, PMIC_ADDR, reg, (UCHAR)((orig & preMask) | preVal))) return FALSE;
        }
        if (!I2cWrite8Checked(b, PMIC_ADDR, reg, targetVal)) return FALSE;
        g_PmicRegOrig[bus][reg] = orig;
        g_PmicRegRef[bus][reg] = 1;
    } else {
        if (!I2cWrite8Checked(b, PMIC_ADDR, reg, targetVal)) return FALSE;
        g_PmicRegRef[bus][reg]++;
    }
    st->PmicSaved[st->PmicSavedCount].Reg = reg;
    st->PmicSaved[st->PmicSavedCount].Orig = 0;
    st->PmicSaved[st->PmicSavedCount].Saved = TRUE;
    st->PmicSavedCount++;
    return TRUE;
}

static BOOLEAN PmicSetLdo(const I2C_BUS *b, ULONG ldo, ULONG uv, SLOT_STATE *st)
{
    UCHAR reg = (UCHAR)(0x1E + (ldo - 1));
    ULONG step = (ldo <= 5) ? 12500u : 25000u;
    UCHAR vsel = (UCHAR)((uv - 600000u) / step);
    return PmicWriteRegRef(b, st->IsSubPmic, reg, (UCHAR)(PMIC_LDO_EN | vsel), PMIC_LDO_EN, vsel, TRUE, st);
}

static BOOLEAN PmicSetBuck(const I2C_BUS *b, ULONG buck, ULONG uv, SLOT_STATE *st)
{
    UCHAR c1 = (buck == 1) ? 0x0B : 0x0D;
    UCHAR c2 = (UCHAR)(c1 + 1);
    UCHAR vsel = (UCHAR)((uv - 400000u) / 6250u);
    ULONG bus = st->IsSubPmic ? 1u : 0u;
    UCHAR o1 = 0, t1 = 0;
    if (st->PmicSavedCount + 2 > 8u) return FALSE;
    if (!PmicWriteRegRef(b, st->IsSubPmic, c2, vsel, 0, 0, FALSE, st)) return FALSE;
    if (g_PmicRegRef[bus][c1] == 0) {
        if (!I2cRead8(b, PMIC_ADDR, c1, &o1)) return FALSE;
        t1 = (UCHAR)((o1 & ~PMIC_BUCK_EN) | PMIC_BUCK_EN);
        if (o1 != t1 && !I2cWrite8Checked(b, PMIC_ADDR, c1, t1)) return FALSE;
        g_PmicRegOrig[bus][c1] = o1;
        g_PmicRegRef[bus][c1] = 1;
    } else {
        if (I2cRead8(b, PMIC_ADDR, c1, &o1)) {
            t1 = (UCHAR)((o1 & ~PMIC_BUCK_EN) | PMIC_BUCK_EN);
            if (o1 != t1) (VOID)I2cWrite8Checked(b, PMIC_ADDR, c1, t1);
        }
        g_PmicRegRef[bus][c1]++;
    }
    st->PmicSaved[st->PmicSavedCount].Reg = c1;
    st->PmicSaved[st->PmicSavedCount].Orig = 0;
    st->PmicSaved[st->PmicSavedCount].Saved = TRUE;
    st->PmicSavedCount++;
    return TRUE;
}

static VOID PmicRestoreSlot(SLOT_STATE *st)
{
    I2C_BUS b = {0};
    ULONG os = 0, oc = 0;
    ULONG bus = st->IsSubPmic ? 1u : 0u;
    BOOLEAN opened = FALSE;
    LONG i;
    if (!st->PmicSavedCount) return;
    for (i = (LONG)st->PmicSavedCount - 1; i >= 0; i--) {
        UCHAR reg;
        if (!st->PmicSaved[i].Saved) continue;
        reg = st->PmicSaved[i].Reg;
        if (reg >= 64u) continue;
        if (g_PmicRegRef[bus][reg] > 0) g_PmicRegRef[bus][reg]--;
        if (g_PmicRegRef[bus][reg] == 0) {
            if (!opened) opened = PmicOpen(st->IsSubPmic, &b, &os, &oc);
            if (opened) (VOID)I2cWrite8Checked(&b, PMIC_ADDR, reg, g_PmicRegOrig[bus][reg]);
        }
    }
    if (opened) PmicClose(&b, os, oc);
    st->PmicSavedCount = 0;
}

static VOID PcaSetPin21(SLOT_STATE *st, BOOLEAN high, BOOLEAN restore)
{
    I2C_BUS b = {0};
    volatile ULONG *rst = MapReg(TLMM_PAGE(122), 8);
    ULONG os, oc;
    UCHAR out2 = 0, dir2 = 0;
    if (rst) {
        ULONG rcfg = READ_REGISTER_ULONG((PULONG)rst);
        ULONG rio  = READ_REGISTER_ULONG((PULONG)(rst + 1));
        if (CFG_FUNC(rcfg) == 0 && (rcfg & CFG_OE) && !(rio & IO_OUT)) {
            WRITE_REGISTER_ULONG((PULONG)(rst + 1), IO_OUT);
            SleepMs(2);
        }
        UnmapReg(rst, 8);
    }
    b.Sda = MapReg(TLMM_PAGE(171), 8);
    b.Scl = MapReg(TLMM_PAGE(172), 8);
    if (!b.Sda || !b.Scl) { UnmapReg(b.Sda, 8); UnmapReg(b.Scl, 8); return; }
    os = READ_REGISTER_ULONG((PULONG)b.Sda);
    oc = READ_REGISTER_ULONG((PULONG)b.Scl);
    if (CFG_FUNC(os) == 0 && CFG_FUNC(oc) == 0) {
        b.ReleasedSda = os & ~CFG_OE; b.ReleasedScl = oc & ~CFG_OE; b.HalfUs = 5;
        if (I2cBusIdle(&b) && I2cRead8(&b, PCA_ADDR, PCA_OUT2, &out2) && I2cRead8(&b, PCA_ADDR, PCA_DIR2, &dir2)) {
            if (!st->PcaSaved) { st->PcaOrigOut2 = out2; st->PcaOrigDir2 = dir2; st->PcaSaved = TRUE; }
            if (restore) {
                (VOID)I2cWrite8Checked(&b, PCA_ADDR, PCA_OUT2, st->PcaOrigOut2);
                (VOID)I2cWrite8Checked(&b, PCA_ADDR, PCA_DIR2, st->PcaOrigDir2);
                st->PcaSaved = FALSE;
            } else {
                UCHAR no = high ? (UCHAR)(out2 | PCA_PIN21_BIT) : (UCHAR)(out2 & ~PCA_PIN21_BIT);
                UCHAR nd = (UCHAR)(dir2 & ~PCA_PIN21_BIT);
                (VOID)I2cWrite8Checked(&b, PCA_ADDR, PCA_OUT2, no);
                (VOID)I2cWrite8Checked(&b, PCA_ADDR, PCA_DIR2, nd);
            }
        }
        LineSda(&b, TRUE); LineScl(&b, TRUE);
        WRITE_REGISTER_ULONG((PULONG)b.Sda, os & ~CFG_OE);
        WRITE_REGISTER_ULONG((PULONG)b.Scl, oc & ~CFG_OE);
    }
    UnmapReg(b.Sda, 8); UnmapReg(b.Scl, 8);
}

static VOID GpioSetPin(ULONG pin, BOOLEAN high, ULONG *origCfg, ULONG *origIo, BOOLEAN *saved, BOOLEAN restore)
{
    volatile ULONG *p = MapReg(TLMM_PAGE(pin), 8);
    if (!p) return;
    if (restore) {
        if (*saved) {
            WRITE_REGISTER_ULONG((PULONG)(p + 1), (*origIo) & IO_OUT);
            WRITE_REGISTER_ULONG((PULONG)p, *origCfg);
            *saved = FALSE;
        }
    } else {
        if (!*saved) {
            *origCfg = READ_REGISTER_ULONG((PULONG)p);
            *origIo  = READ_REGISTER_ULONG((PULONG)(p + 1));
            *saved = TRUE;
        }
        WRITE_REGISTER_ULONG((PULONG)(p + 1), high ? IO_OUT : 0u);
        WRITE_REGISTER_ULONG((PULONG)p, (((*origCfg) & 0x0800u) ? 0x1000u : 0u) | CFG_OE | (1u << 6));
    }
    UnmapReg(p, 8);
}

/* Program SM8350 v2 Zonda 5LPE cam_cc_pll2 (0x0AD02000) CONFIG_CTL + USER_CTL BIT(3) PLLOUT_EARLY
 * needed for 24 MHz cam_cc_mclk3_clk (IMX374 Inner UDC). Caller MUST verify gcc_camera_ahb_clk
 * and cam_cc_titan_top_gdsc PWR_ON are active before calling. */
static VOID ConfigureSm8350V2CamCcPll2(VOID)
{
    volatile ULONG *pll2 = MapReg(0x0AD02000ULL, 0x30);
    ULONG mode, userCtl, cfg0, w;
    if (!pll2) return;
    mode = READ_REGISTER_ULONG((PULONG)((PUCHAR)pll2 + 0x00u));
    cfg0 = READ_REGISTER_ULONG((PULONG)((PUCHAR)pll2 + 0x10u));
    if ((mode & 0x80000007u) != 0x80000007u || cfg0 != 0x08200800u) {
        /* Lock Zonda 5LPE cam_cc_pll2 with SM8350 v2 CONFIG_CTL + PLLOUT_EARLY (960 MHz VCO) */
        ULONG baseMode = mode & ~7u;
        WRITE_REGISTER_ULONG((PULONG)((PUCHAR)pll2 + 0x00u), baseMode);
        KeStallExecutionProcessor(5);
        WRITE_REGISTER_ULONG((PULONG)((PUCHAR)pll2 + 0x04u), 0x32u);       /* L = 0x32 (960 MHz VCO) */
        WRITE_REGISTER_ULONG((PULONG)((PUCHAR)pll2 + 0x08u), 0u);          /* ALPHA = 0 */
        WRITE_REGISTER_ULONG((PULONG)((PUCHAR)pll2 + 0x10u), 0x08200800u); /* CONFIG_CTL (SM8350 v2) */
        WRITE_REGISTER_ULONG((PULONG)((PUCHAR)pll2 + 0x14u), 0x05028011u); /* CONFIG_CTL_U */
        WRITE_REGISTER_ULONG((PULONG)((PUCHAR)pll2 + 0x18u), 0x08000000u); /* CONFIG_CTL_U1 */
        userCtl = READ_REGISTER_ULONG((PULONG)((PUCHAR)pll2 + 0x0Cu));
        WRITE_REGISTER_ULONG((PULONG)((PUCHAR)pll2 + 0x0Cu), userCtl | 0x0Fu);
        WRITE_REGISTER_ULONG((PULONG)((PUCHAR)pll2 + 0x00u), baseMode | 2u); /* BYPASSNL */
        KeStallExecutionProcessor(5);
        WRITE_REGISTER_ULONG((PULONG)((PUCHAR)pll2 + 0x00u), baseMode | 6u); /* RESET_N */
        for (w = 0u; w < 500u; w++) {
            if ((READ_REGISTER_ULONG((PULONG)((PUCHAR)pll2 + 0x00u)) & 0x80000000u) != 0u) break;
            KeStallExecutionProcessor(1);
        }
        WRITE_REGISTER_ULONG((PULONG)((PUCHAR)pll2 + 0x00u), baseMode | 7u); /* OUTCTRL */
    }
    userCtl = READ_REGISTER_ULONG((PULONG)((PUCHAR)pll2 + 0x0Cu));
    if ((userCtl & 0x0Fu) != 0x0Fu) {
        WRITE_REGISTER_ULONG((PULONG)((PUCHAR)pll2 + 0x0Cu), userCtl | 0x0Fu); /* PLLOUT_MAIN|EVEN|ODD|EARLY */
    }
    UnmapReg(pll2, 0x30);
}

/* Enable/disable SM8350 CSIPHY2..5 clocks (CSIPHY4/5 absent from SC8280XP PEP; CSIPHY2/3 only enabled/upgraded,
 * never disabled here so PEP C1MD F-state refcounts are never disturbed).
 * Strictly guarded by PEP-managed gcc_camera_ahb_clk (0x126004): never force-enable it or touch 0x0AD00000 unless
 * PEP currently holds rail_mmcx + gcc_camera_ahb_clk active ((ahb & 0x80000001u) == 0x00000001u). */
static VOID SetCsiphyExtraClock(ULONG phyIdx, BOOLEAN on)
{
    volatile ULONG *gcc = MapReg(GCC_CAM_BASE, 0x40);
    volatile ULONG *cc = NULL;
    ULONG rcgrOff, tmrOff, phyOff;
    ULONG ahb, gdsc, v, i;
    if (phyIdx == 2u)      { rcgrOff = 0x40E8u; tmrOff = 0x4100u; phyOff = 0x4104u; }
    else if (phyIdx == 3u) { rcgrOff = 0x410Cu; tmrOff = 0x4124u; phyOff = 0x4128u; }
    else if (phyIdx == 4u) { rcgrOff = 0x412Cu; tmrOff = 0x4144u; phyOff = 0x4148u; }
    else if (phyIdx == 5u) { rcgrOff = 0x414Cu; tmrOff = 0x4164u; phyOff = 0x4168u; }
    else { UnmapReg(gcc, 0x40); return; }
    if (!gcc) return;
    ahb = READ_REGISTER_ULONG((PULONG)((PUCHAR)gcc + 0x04));
    UnmapReg(gcc, 0x40);
    if ((ahb & 0x80000001u) != 0x00000001u) return;

    cc = MapReg(0x0AD0A000ULL, 0x5000);
    if (!cc) return;
    gdsc = READ_REGISTER_ULONG((PULONG)((PUCHAR)cc + 0x2120u));
    if ((gdsc & 0x80000000u) == 0) {
        UnmapReg(cc, 0x5000);
        return;
    }
    v = READ_REGISTER_ULONG((PULONG)((PUCHAR)cc + 0x2148u)); /* cam_cc_gdsc_clk */
    if (!(v & 1u)) WRITE_REGISTER_ULONG((PULONG)((PUCHAR)cc + 0x2148u), v | 1u);
    if (on) {
        volatile ULONG *pll0 = MapReg(0x0AD00000ULL, 0x10);
        BOOLEAN pll0Locked = FALSE;
        ULONG curCfg = READ_REGISTER_ULONG((PULONG)((PUCHAR)cc + rcgrOff + 4)) & 0x071Fu;
        if (pll0) {
            pll0Locked = (READ_REGISTER_ULONG((PULONG)pll0) & 0x80000000u) != 0u;
            UnmapReg(pll0, 0x10);
        }
        if (pll0Locked) {
            ULONG cphyCfg = READ_REGISTER_ULONG((PULONG)((PUCHAR)cc + 0x006Cu));
            if ((cphyCfg & 0x071Fu) != 0x0301u) {
                WRITE_REGISTER_ULONG((PULONG)((PUCHAR)cc + 0x006Cu), 0x0301u); /* cam_cc_cphy_rx_clk_src: 400 MHz */
                v = READ_REGISTER_ULONG((PULONG)((PUCHAR)cc + 0x0068u));
                WRITE_REGISTER_ULONG((PULONG)((PUCHAR)cc + 0x0068u), v | 1u);
                for (i = 0; i < 200 && (READ_REGISTER_ULONG((PULONG)((PUCHAR)cc + 0x0068u)) & 1u); i++) KeStallExecutionProcessor(1);
            }
        }
        if (pll0Locked || curCfg != 0x0203u) {
            ULONG targetCfg = pll0Locked ? 0x0203u : 0x0001u;
            if (curCfg != targetCfg) {
                WRITE_REGISTER_ULONG((PULONG)((PUCHAR)cc + rcgrOff + 4), targetCfg);
                v = READ_REGISTER_ULONG((PULONG)((PUCHAR)cc + rcgrOff));
                WRITE_REGISTER_ULONG((PULONG)((PUCHAR)cc + rcgrOff), v | 1u);
                for (i = 0; i < 200 && (READ_REGISTER_ULONG((PULONG)((PUCHAR)cc + rcgrOff)) & 1u); i++) KeStallExecutionProcessor(1);
            }
        }
        v = READ_REGISTER_ULONG((PULONG)((PUCHAR)cc + tmrOff));
        WRITE_REGISTER_ULONG((PULONG)((PUCHAR)cc + tmrOff), v | 1u);
        v = READ_REGISTER_ULONG((PULONG)((PUCHAR)cc + phyOff));
        WRITE_REGISTER_ULONG((PULONG)((PUCHAR)cc + phyOff), v | 1u);
    } else {
        v = READ_REGISTER_ULONG((PULONG)((PUCHAR)cc + phyOff));
        WRITE_REGISTER_ULONG((PULONG)((PUCHAR)cc + phyOff), v & ~1u);
        v = READ_REGISTER_ULONG((PULONG)((PUCHAR)cc + tmrOff));
        WRITE_REGISTER_ULONG((PULONG)((PUCHAR)cc + tmrOff), v & ~1u);
    }
    UnmapReg(cc, 0x5000);
}

/* GCC-only helper (always-on VDD_CX): enable SM8350 gcc_qmip_camera_nrt/rt_ahb_clk (0x126008/0x12600C),
 * which SC8280XP qcpep8350 never manages. Never touches gcc_camera_ahb_clk (0x126004) or cam_cc (0x0AD00000). */
static VOID EnableSm8350GccQmipClocks(VOID)
{
    volatile ULONG *gcc = MapReg(GCC_CAM_BASE, 0x40);
    ULONG v;
    if (!gcc) return;
    v = READ_REGISTER_ULONG((PULONG)((PUCHAR)gcc + 0x08u)); /* gcc_qmip_camera_nrt_ahb_clk */
    if (!(v & 1u)) WRITE_REGISTER_ULONG((PULONG)((PUCHAR)gcc + 0x08u), v | 1u);
    v = READ_REGISTER_ULONG((PULONG)((PUCHAR)gcc + 0x0Cu)); /* gcc_qmip_camera_rt_ahb_clk */
    if (!(v & 1u)) WRITE_REGISTER_ULONG((PULONG)((PUCHAR)gcc + 0x0Cu), v | 1u);
    UnmapReg(gcc, 0x40);
}

/* Enable SM8350 gcc_qmip_camera_nrt/rt_ahb_clk and, ONLY when PEP currently holds rail_mmcx +
 * gcc_camera_ahb_clk active ((0x126004 & 0x80000001u) == 1) and cam_cc_titan_top_gdsc PWR_ON == 1,
 * enable the 8 SM8350 IFE0..2/IFE_LITE AHB/AREG/AXI branch CBCRs + cam_cc_jpeg_clk. */
static VOID EnableSm8350CampAndIspClocks(VOID)
{
    static const ULONG kIspOff[9] = {
        0x0030u, 0x0088u, /* cam_cc_ife_0_areg_clk, cam_cc_ife_0_ahb_clk */
        0x1030u, 0x1068u, /* cam_cc_ife_1_areg_clk, cam_cc_ife_1_ahb_clk */
        0x109Cu, 0x10D0u, /* cam_cc_ife_2_areg_clk, cam_cc_ife_2_ahb_clk */
        0x2040u, 0x2044u, /* cam_cc_ife_lite_ahb_clk, cam_cc_ife_lite_axi_clk */
        0x2060u           /* cam_cc_jpeg_clk (0x0AD0C060) */
    };
    volatile ULONG *gcc = MapReg(GCC_CAM_BASE, 0x40);
    volatile ULONG *cc = NULL;
    ULONG i, v, ahb, gdsc;
    if (!gcc) return;
    v = READ_REGISTER_ULONG((PULONG)((PUCHAR)gcc + 0x08u)); /* gcc_qmip_camera_nrt_ahb_clk */
    if (!(v & 1u)) WRITE_REGISTER_ULONG((PULONG)((PUCHAR)gcc + 0x08u), v | 1u);
    v = READ_REGISTER_ULONG((PULONG)((PUCHAR)gcc + 0x0Cu)); /* gcc_qmip_camera_rt_ahb_clk */
    if (!(v & 1u)) WRITE_REGISTER_ULONG((PULONG)((PUCHAR)gcc + 0x0Cu), v | 1u);
    ahb = READ_REGISTER_ULONG((PULONG)((PUCHAR)gcc + 0x04u)); /* gcc_camera_ahb_clk (read-only check) */
    UnmapReg(gcc, 0x40);
    if ((ahb & 0x80000001u) != 0x00000001u) return;

    cc = MapReg(0x0AD0A000ULL, 0x5000);
    if (!cc) return;
    gdsc = READ_REGISTER_ULONG((PULONG)((PUCHAR)cc + 0x2120u));
    if ((gdsc & 0x80000000u) != 0) {
        volatile ULONG *pll0 = MapReg(0x0AD00000ULL, 0x10);
        BOOLEAN pll0Locked = FALSE;
        v = READ_REGISTER_ULONG((PULONG)((PUCHAR)cc + 0x2148u)); /* cam_cc_gdsc_clk */
        if (!(v & 1u)) WRITE_REGISTER_ULONG((PULONG)((PUCHAR)cc + 0x2148u), v | 1u);
        for (i = 0; i < 9; i++) {
            volatile ULONG *r = (volatile ULONG *)((PUCHAR)cc + kIspOff[i]);
            v = READ_REGISTER_ULONG((PULONG)r);
            if (!(v & 1u)) WRITE_REGISTER_ULONG((PULONG)r, v | 1u);
        }
        if (pll0) {
            pll0Locked = (READ_REGISTER_ULONG((PULONG)pll0) & 0x80000000u) != 0u;
            UnmapReg(pll0, 0x10);
        }
        if (pll0Locked) {
            static const ULONG kPhyRcgr[4] = { 0x40E8u, 0x410Cu, 0x412Cu, 0x414Cu };
            ULONG p, w;
            if ((READ_REGISTER_ULONG((PULONG)((PUCHAR)cc + 0x006Cu)) & 0x071Fu) != 0x0301u) {
                WRITE_REGISTER_ULONG((PULONG)((PUCHAR)cc + 0x006Cu), 0x0301u); /* cam_cc_cphy_rx_clk_src: 400 MHz */
                v = READ_REGISTER_ULONG((PULONG)((PUCHAR)cc + 0x0068u));
                WRITE_REGISTER_ULONG((PULONG)((PUCHAR)cc + 0x0068u), v | 1u);
                for (w = 0; w < 200u && (READ_REGISTER_ULONG((PULONG)((PUCHAR)cc + 0x0068u)) & 1u); w++) KeStallExecutionProcessor(1);
            }
            for (p = 0; p < 4u; p++) {
                ULONG rcgr = kPhyRcgr[p];
                if ((READ_REGISTER_ULONG((PULONG)((PUCHAR)cc + rcgr + 0x18u)) & 1u) != 0u) {
                    if ((READ_REGISTER_ULONG((PULONG)((PUCHAR)cc + rcgr + 0x04u)) & 0x071Fu) != 0x0203u) {
                        WRITE_REGISTER_ULONG((PULONG)((PUCHAR)cc + rcgr + 0x04u), 0x0203u); /* 300 MHz */
                        v = READ_REGISTER_ULONG((PULONG)((PUCHAR)cc + rcgr));
                        WRITE_REGISTER_ULONG((PULONG)((PUCHAR)cc + rcgr), v | 1u);
                        for (w = 0; w < 200u && (READ_REGISTER_ULONG((PULONG)((PUCHAR)cc + rcgr)) & 1u); w++) KeStallExecutionProcessor(1);
                    }
                    v = READ_REGISTER_ULONG((PULONG)((PUCHAR)cc + rcgr + 0x1Cu));
                    if (!(v & 1u)) WRITE_REGISTER_ULONG((PULONG)((PUCHAR)cc + rcgr + 0x1Cu), v | 1u);
                }
            }
        }
        ConfigureSm8350V2CamCcPll2();
    }
    UnmapReg(cc, 0x5000);
}

/* Publish Inner OLED UDC Self-Mask state to Q2qA660Pnp volatile Live key */
static VOID SetUdcMaskSignal(ULONG active)
{
    UNICODE_STRING kp = RTL_CONSTANT_STRING(L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\Q2qA660Pnp\\Live");
    UNICODE_STRING vn = RTL_CONSTANT_STRING(L"UdcMaskActive");
    OBJECT_ATTRIBUTES oa;
    HANDLE h = NULL;
    ULONG disp = 0;
    InterlockedExchange(&g_StatUdcMask, (LONG)active);
    if (KeGetCurrentIrql() > PASSIVE_LEVEL) return;
    InitializeObjectAttributes(&oa, &kp, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    if (NT_SUCCESS(ZwCreateKey(&h, KEY_SET_VALUE, &oa, 0, NULL, REG_OPTION_VOLATILE, &disp))) {
        (VOID)ZwSetValueKey(h, &vn, 0, REG_DWORD, &active, sizeof(active));
        ZwClose(h);
    }
}

static VOID PublishStats(VOID)
{
    UNICODE_STRING kp = RTL_CONSTANT_STRING(L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\q2qcamflt\\Live");
    UNICODE_STRING v1 = RTL_CONSTANT_STRING(L"Calls");
    UNICODE_STRING v2 = RTL_CONSTANT_STRING(L"VirtI2c");
    UNICODE_STRING v3 = RTL_CONSTANT_STRING(L"UdcMask");
    UNICODE_STRING v4 = RTL_CONSTANT_STRING(L"PreStart");
    UNICODE_STRING v5 = RTL_CONSTANT_STRING(L"TableHooked");
    UNICODE_STRING v6 = RTL_CONSTANT_STRING(L"SlotMask");
    UNICODE_STRING v7 = RTL_CONSTANT_STRING(L"LastIoctl");
    UNICODE_STRING v8 = RTL_CONSTANT_STRING(L"InitOk");
    UNICODE_STRING v9 = RTL_CONSTANT_STRING(L"ReadOk");
    OBJECT_ATTRIBUTES oa;
    HANDLE h = NULL;
    ULONG disp = 0, a, b, c, d, e, f, g, io, ro;
    if (KeGetCurrentIrql() > PASSIVE_LEVEL) return;
    a = (ULONG)g_StatCalls; b = (ULONG)g_StatVirtI2c; c = (ULONG)g_StatUdcMask; d = (ULONG)g_StatPreStart;
    e = (ULONG)g_StatTableHooked; f = (ULONG)g_StatSlotMask; g = (ULONG)g_StatLastIoctl;
    io = (ULONG)g_StatInitOk; ro = (ULONG)g_StatReadOk;
    InitializeObjectAttributes(&oa, &kp, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    if (NT_SUCCESS(ZwCreateKey(&h, KEY_SET_VALUE, &oa, 0, NULL, REG_OPTION_VOLATILE, &disp))) {
        (VOID)ZwSetValueKey(h, &v1, 0, REG_DWORD, &a, sizeof(a));
        (VOID)ZwSetValueKey(h, &v2, 0, REG_DWORD, &b, sizeof(b));
        (VOID)ZwSetValueKey(h, &v3, 0, REG_DWORD, &c, sizeof(c));
        (VOID)ZwSetValueKey(h, &v4, 0, REG_DWORD, &d, sizeof(d));
        (VOID)ZwSetValueKey(h, &v5, 0, REG_DWORD, &e, sizeof(e));
        (VOID)ZwSetValueKey(h, &v6, 0, REG_DWORD, &f, sizeof(f));
        (VOID)ZwSetValueKey(h, &v7, 0, REG_DWORD, &g, sizeof(g));
        (VOID)ZwSetValueKey(h, &v8, 0, REG_DWORD, &io, sizeof(io));
        (VOID)ZwSetValueKey(h, &v9, 0, REG_DWORD, &ro, sizeof(ro));
        ZwClose(h);
    }
}

/* Enable/disable sensor MCLK0..3 during PrepareHardware (before PoFxRegisterDevice enables CAM*_RES MCLK).
 * Guarded by PEP-active gcc_camera_ahb_clk (0x126004) and cam_cc_titan_top_gdsc (0x0AD0C120).
 * Never overwrites RCGR when PEP PoFx already enabled CBCR bit 0 (e.g. 24 MHz on MCLK3 during streaming). */
static VOID SetSlotMclk(ULONG idx, SLOT_STATE *st, BOOLEAN on)
{
    ULONG mclkIdx, ahb, gdsc, rcgr, cbcr, v, i;
    volatile ULONG *gcc, *gdscReg, *mclk, *pin;

    if (idx == 0u || idx == 4u) mclkIdx = 0u;
    else if (idx == 2u) mclkIdx = 1u;
    else if (idx == 1u) mclkIdx = 2u;
    else if (idx == 5u) mclkIdx = 3u;
    else return;

    if (!on && !st->SelfEnabledMclk) return;

    gcc = MapReg(GCC_CAM_BASE, 0x40);
    if (!gcc) return;
    ahb = READ_REGISTER_ULONG((PULONG)((PUCHAR)gcc + 0x04u));
    UnmapReg(gcc, 0x40);
    if ((ahb & 0x80000001u) != 0x00000001u) {
        if (!on) {
            st->SelfEnabledMclk = FALSE;
            if (--g_MclkSelfRef[mclkIdx] < 0) g_MclkSelfRef[mclkIdx] = 0;
        }
        return;
    }

    gdscReg = MapReg(0x0AD0C120ULL, 8);
    if (!gdscReg) return;
    gdsc = READ_REGISTER_ULONG((PULONG)gdscReg);
    UnmapReg(gdscReg, 8);
    if ((gdsc & 0x80000000u) == 0u) {
        if (!on) {
            st->SelfEnabledMclk = FALSE;
            if (--g_MclkSelfRef[mclkIdx] < 0) g_MclkSelfRef[mclkIdx] = 0;
        }
        return;
    }

    mclk = MapReg(CAM_CC_PHY_BASE, 0x100);
    if (!mclk) return;
    rcgr = mclkIdx * 0x1Cu;
    cbcr = rcgr + 0x18u;

    if (on) {
        if (mclkIdx == 3u) {
            BOOLEAN origOn;
            ConfigureSm8350V2CamCcPll2();
            origOn = (READ_REGISTER_ULONG((PULONG)((PUCHAR)mclk + cbcr)) & 1u) != 0u;
            /* IMX374 Inner UDC requires exact 24.0 MHz MCLK3 (PLL2_OUT_EARLY 960MHz / 10 * 1/4) */
            if ((READ_REGISTER_ULONG((PULONG)((PUCHAR)mclk + rcgr + 0x04u)) & 0x371Fu) != 0x2513u ||
                (READ_REGISTER_ULONG((PULONG)((PUCHAR)mclk + rcgr + 0x08u)) & 0xFFu) != 0x01u ||
                (READ_REGISTER_ULONG((PULONG)((PUCHAR)mclk + rcgr + 0x0Cu)) & 0xFFu) != 0xFCu) {
                WRITE_REGISTER_ULONG((PULONG)((PUCHAR)mclk + rcgr + 0x04u), 0x2513u);
                WRITE_REGISTER_ULONG((PULONG)((PUCHAR)mclk + rcgr + 0x08u), 0x0001u);
                WRITE_REGISTER_ULONG((PULONG)((PUCHAR)mclk + rcgr + 0x0Cu), 0x00FCu);
                WRITE_REGISTER_ULONG((PULONG)((PUCHAR)mclk + rcgr + 0x10u), 0x00FBu);
                v = READ_REGISTER_ULONG((PULONG)((PUCHAR)mclk + rcgr));
                WRITE_REGISTER_ULONG((PULONG)((PUCHAR)mclk + rcgr), v | 1u);
                for (i = 0; i < 200u; i++) {
                    if ((READ_REGISTER_ULONG((PULONG)((PUCHAR)mclk + rcgr)) & 1u) == 0u) break;
                    KeStallExecutionProcessor(1);
                }
            }
            if (!origOn) {
                v = READ_REGISTER_ULONG((PULONG)((PUCHAR)mclk + cbcr));
                WRITE_REGISTER_ULONG((PULONG)((PUCHAR)mclk + cbcr), v | 1u);
                for (i = 0; i < 200u; i++) {
                    if ((READ_REGISTER_ULONG((PULONG)((PUCHAR)mclk + cbcr)) & 0x80000000u) == 0u) break;
                    KeStallExecutionProcessor(1);
                }
                st->SelfEnabledMclk = TRUE;
                g_MclkSelfRef[mclkIdx]++;
            } else if (g_MclkSelfRef[mclkIdx] > 0) {
                st->SelfEnabledMclk = TRUE;
                g_MclkSelfRef[mclkIdx]++;
            } else {
                st->SelfEnabledMclk = FALSE;
            }
        } else {
            v = READ_REGISTER_ULONG((PULONG)((PUCHAR)mclk + cbcr));
            if ((v & 1u) == 0u) {
                /* BI_TCXO (src=0), pre_div=1 (hid=1) -> 19.2 MHz (verified on IMX555/471/258/HI1337) */
                WRITE_REGISTER_ULONG((PULONG)((PUCHAR)mclk + rcgr + 0x04u), 0x0001u);
                WRITE_REGISTER_ULONG((PULONG)((PUCHAR)mclk + rcgr + 0x08u), 0u);
                WRITE_REGISTER_ULONG((PULONG)((PUCHAR)mclk + rcgr + 0x0Cu), 0u);
                WRITE_REGISTER_ULONG((PULONG)((PUCHAR)mclk + rcgr + 0x10u), 0u);
                v = READ_REGISTER_ULONG((PULONG)((PUCHAR)mclk + rcgr));
                WRITE_REGISTER_ULONG((PULONG)((PUCHAR)mclk + rcgr), v | 1u);
                for (i = 0; i < 200u; i++) {
                    if ((READ_REGISTER_ULONG((PULONG)((PUCHAR)mclk + rcgr)) & 1u) == 0u) break;
                    KeStallExecutionProcessor(1);
                }
                v = READ_REGISTER_ULONG((PULONG)((PUCHAR)mclk + cbcr));
                WRITE_REGISTER_ULONG((PULONG)((PUCHAR)mclk + cbcr), v | 1u);
                for (i = 0; i < 200u; i++) {
                    if ((READ_REGISTER_ULONG((PULONG)((PUCHAR)mclk + cbcr)) & 0x80000000u) == 0u) break;
                    KeStallExecutionProcessor(1);
                }
                st->SelfEnabledMclk = TRUE;
                g_MclkSelfRef[mclkIdx]++;
            } else if (g_MclkSelfRef[mclkIdx] > 0) {
                st->SelfEnabledMclk = TRUE;
                g_MclkSelfRef[mclkIdx]++;
            } else {
                st->SelfEnabledMclk = FALSE;
            }
        }
        pin = MapReg(TLMM_PAGE(100u + mclkIdx), 8);
        if (pin) {
            ULONG cfg = READ_REGISTER_ULONG((PULONG)pin);
            if (CFG_FUNC(cfg) != 1u) {
                WRITE_REGISTER_ULONG((PULONG)pin, (1u << 6) | (1u << 2));
            }
            UnmapReg(pin, 8);
        }
    } else {
        st->SelfEnabledMclk = FALSE;
        if (--g_MclkSelfRef[mclkIdx] <= 0) {
            g_MclkSelfRef[mclkIdx] = 0;
            v = READ_REGISTER_ULONG((PULONG)((PUCHAR)mclk + cbcr));
            WRITE_REGISTER_ULONG((PULONG)((PUCHAR)mclk + cbcr), v & ~1u);
        }
    }
    UnmapReg(mclk, 0x100);
}

/* ---- Power/Reset/Clock slot control ---- */
static VOID PowerSlot(PVOID campCtx, ULONG idx, BOOLEAN on)
{
    SLOT_STATE *st;
    I2C_BUS b = {0};
    ULONG os = 0, oc = 0;
    if (idx >= 6 || idx == 3) return;
    st = &g_Slots[idx];
    if (on) {
        if (st->RefCount++ > 0) return;
        InterlockedOr(&g_StatSlotMask, (1L << idx));
        EnableSm8350GccQmipClocks();
        st->CampPowerHeld = FALSE;
        if (g_OrigFn && campCtx && KeGetCurrentIrql() == PASSIVE_LEVEL) {
            if (g_OrigFn(campCtx, CAMP_POWER_ACQUIRE, NULL, 0, NULL, 0) == 0u) {
                st->CampPowerHeld = TRUE;
            }
        }
        st->PmicSavedCount = 0;
        st->HasWrittenI2c = FALSE;
        st->IsSubPmic = (idx == 5);
        if (idx == 0) st->RstPin = 136;
        else if (idx == 1) st->RstPin = 202;
        else if (idx == 2) st->RstPin = 106;
        else if (idx == 4) { st->ExtraPin = 116; st->RstPin = 93; }
        /* Hold sensor reset LOW before ramping rails for clean POR */
        if (idx == 5) {
            PcaSetPin21(st, FALSE, FALSE);
        } else if (st->RstPin) {
            GpioSetPin(st->RstPin, FALSE, &st->RstOrigCfg, &st->RstOrigIo, &st->RstSaved, FALSE);
        }
        SleepMs((idx == 2u) ? 5u : 2u);
        if (PmicOpen(st->IsSubPmic, &b, &os, &oc)) {
            if (idx == 0) {
                (VOID)PmicSetLdo(&b, 3, 1100000, st);
                (VOID)PmicSetLdo(&b, 1, 1100000, st);
                (VOID)PmicSetBuck(&b, 2, 1300000, st);
                (VOID)PmicSetLdo(&b, 7, 1800000, st);
                (VOID)PmicSetLdo(&b, 14, 2825000, st);
            } else if (idx == 1) {
                /* Exact Samsung eid=6 powerSetting order for IMX471: BUCK2 -> LDO15(VANA) -> LDO9(VIO) -> LDO5(VDIG) */
                (VOID)PmicSetBuck(&b, 2, 1300000, st);
                SleepMs(2);
                (VOID)PmicSetLdo(&b, 15, 2800000, st);
                SleepMs(2);
                (VOID)PmicSetLdo(&b, 9, 1800000, st);
                SleepMs(2);
                (VOID)PmicSetLdo(&b, 5, 1050000, st);
                SetCsiphyExtraClock(5, TRUE);
            } else if (idx == 2) {
                /* Analog-first ramp with 2ms settle for IMX258 / S5K2LA: BUCK2 -> LDO12(VANA) -> LDO6(VIO) -> LDO4(VDIG) */
                (VOID)PmicSetBuck(&b, 2, 1300000, st);
                SleepMs(2);
                (VOID)PmicSetLdo(&b, 12, 2700000, st);
                SleepMs(2);
                (VOID)PmicSetLdo(&b, 6, 1800000, st);
                SleepMs(2);
                (VOID)PmicSetLdo(&b, 4, 1200000, st);
                SetCsiphyExtraClock(4, TRUE);
            } else if (idx == 4) {
                (VOID)PmicSetBuck(&b, 1, 1300000, st);
                (VOID)PmicSetBuck(&b, 2, 1300000, st);
                (VOID)PmicSetLdo(&b, 6, 1800000, st);
                (VOID)PmicSetLdo(&b, 17, 2800000, st);
                SetCsiphyExtraClock(2, TRUE);
            } else if (idx == 5) {
                /* Exact Samsung 11_sony_imx374 powerUp + s2mpb02_sub BUCK2 (1.3V VINL3 supply):
                 * BUCK2(1.3V) -> LDO13(2.8V VANA) -> LDO7(1.8V VIO) -> LDO3(1.05V VDIG) */
                (VOID)PmicSetBuck(&b, 2, 1300000, st);
                SleepMs(2);
                (VOID)PmicSetLdo(&b, 13, 2800000, st);
                SleepMs(2);
                (VOID)PmicSetLdo(&b, 7, 1800000, st);
                SleepMs(2);
                (VOID)PmicSetLdo(&b, 3, 1050000, st);
                SetCsiphyExtraClock(3, TRUE);
                SetUdcMaskSignal(1u);
            }
            PmicClose(&b, os, oc);
        }
        if (st->ExtraPin) GpioSetPin(st->ExtraPin, TRUE, &st->ExtraOrigCfg, &st->ExtraOrigIo, &st->ExtraSaved, FALSE);
        SetSlotMclk(idx, st, TRUE);
        SleepMs(3);
        if (idx == 5) {
            PcaSetPin21(st, TRUE, FALSE);
        } else if (st->RstPin) {
            GpioSetPin(st->RstPin, TRUE, &st->RstOrigCfg, &st->RstOrigIo, &st->RstSaved, FALSE);
        }
        SleepMs((idx == 2u) ? 20u : ((idx == 1u) ? 15u : 12u));
    } else {
        if (st->RefCount <= 0 || --st->RefCount > 0) return;
        st->HasWrittenI2c = FALSE;
        if (idx == 5) {
            PcaSetPin21(st, FALSE, TRUE);
            SetUdcMaskSignal(0u);
        } else if (st->RstPin) {
            GpioSetPin(st->RstPin, FALSE, &st->RstOrigCfg, &st->RstOrigIo, &st->RstSaved, TRUE);
        }
        SetSlotMclk(idx, st, FALSE);
        if (st->ExtraPin) GpioSetPin(st->ExtraPin, FALSE, &st->ExtraOrigCfg, &st->ExtraOrigIo, &st->ExtraSaved, TRUE);
        if (idx == 1) SetCsiphyExtraClock(5, FALSE);
        if (idx == 2) SetCsiphyExtraClock(4, FALSE);
        PmicRestoreSlot(st);
        SleepMs(10);
        if (st->CampPowerHeld) {
            st->CampPowerHeld = FALSE;
            if (g_OrigFn && campCtx && KeGetCurrentIrql() == PASSIVE_LEVEL) {
                (VOID)g_OrigFn(campCtx, CAMP_POWER_RELEASE, NULL, 0, NULL, 0);
            }
        }
    }
}

/* ---- Virtual I2C engine for Master 2 (UW gpio111/112), Master 4 (Tele gpio48/49) & Master 5 (Inner UDC gpio28/29) ---- */
#define IS_VIRT_I2C(m) ((m) == 2u || (m) == 4u || (m) == 5u)

/* Heal SM8350 v2 cam_cc_pll2 + 24.0 MHz MCLK3 + IMX374 XCLR POR if qcpep8350 CAMI_RES_Q2Q DSTATE 0
 * clobbered cam_cc_pll2 after CAMP_I2C_INIT(5) (fast 2-register check when already locked & valid). */
static VOID EnsureImx374ClockAndPor(VOID)
{
    volatile ULONG *gcc, *gdscReg, *pll2, *mclk;
    ULONG ahb, gdsc, mode, userCtl, cfg0, rcgrCfg, cbcr;
    BOOLEAN disturbed;

    gcc = MapReg(GCC_CAM_BASE, 0x40);
    if (!gcc) return;
    ahb = READ_REGISTER_ULONG((PULONG)((PUCHAR)gcc + 0x04u));
    UnmapReg(gcc, 0x40);
    if ((ahb & 0x80000001u) != 0x00000001u) return;

    gdscReg = MapReg(0x0AD0C120ULL, 8);
    if (!gdscReg) return;
    gdsc = READ_REGISTER_ULONG((PULONG)gdscReg);
    UnmapReg(gdscReg, 8);
    if ((gdsc & 0x80000000u) == 0u) return;

    pll2 = MapReg(0x0AD02000ULL, 0x20);
    mclk = MapReg(CAM_CC_PHY_BASE + 0x54u, 0x20);
    if (!pll2 || !mclk) {
        UnmapReg(pll2, 0x20);
        UnmapReg(mclk, 0x20);
        return;
    }
    mode    = READ_REGISTER_ULONG((PULONG)((PUCHAR)pll2 + 0x00u));
    userCtl = READ_REGISTER_ULONG((PULONG)((PUCHAR)pll2 + 0x0Cu));
    cfg0    = READ_REGISTER_ULONG((PULONG)((PUCHAR)pll2 + 0x10u));
    rcgrCfg = READ_REGISTER_ULONG((PULONG)((PUCHAR)mclk + 0x04u));
    cbcr    = READ_REGISTER_ULONG((PULONG)((PUCHAR)mclk + 0x18u));
    UnmapReg(pll2, 0x20);
    UnmapReg(mclk, 0x20);

    disturbed = ((mode & 0x80000007u) != 0x80000007u) ||
                (cfg0 != 0x08200800u) ||
                ((userCtl & 0x0Fu) != 0x0Fu) ||
                ((rcgrCfg & 0x371Fu) != 0x2513u) ||
                ((cbcr & 0x80000001u) != 0x00000001u);

    if (disturbed) {
        SetSlotMclk(5u, &g_Slots[5], TRUE);
        SleepMs(2);
        if (!g_Slots[5].HasWrittenI2c) {
            PcaSetPin21(&g_Slots[5], FALSE, FALSE);
            SleepMs(2);
            PcaSetPin21(&g_Slots[5], TRUE, FALSE);
            SleepMs(12);
        }
    }
}

static BOOLEAN VirtI2cOpen(ULONG master, I2C_BUS *b, ULONG *origSda, ULONG *origScl)
{
    ULONG sdaPin = (master == 2u) ? 111u : ((master == 4u) ? 48u : 28u);
    ULONG sclPin = (master == 2u) ? 112u : ((master == 4u) ? 49u : 29u);
    BOOLEAN idle;
    b->Sda = MapReg(TLMM_PAGE(sdaPin), 8);
    b->Scl = MapReg(TLMM_PAGE(sclPin), 8);
    if (!b->Sda || !b->Scl) { UnmapReg(b->Sda, 8); UnmapReg(b->Scl, 8); b->Sda = b->Scl = NULL; return FALSE; }
    *origSda = READ_REGISTER_ULONG((PULONG)b->Sda);
    *origScl = READ_REGISTER_ULONG((PULONG)b->Scl);
    b->ReleasedSda = (1u << 6) | 3u;
    b->ReleasedScl = (1u << 6) | 3u;
    b->HalfUs = 1u;
    idle = I2cBusIdle(b);
    if (idle) KeStallExecutionProcessor(15);
    return idle;
}

static VOID VirtI2cClose(I2C_BUS *b, ULONG origSda, ULONG origScl)
{
    if (!b->Sda || !b->Scl) return;
    LineSda(b, TRUE); LineScl(b, TRUE);
    WRITE_REGISTER_ULONG((PULONG)b->Sda, origSda);
    WRITE_REGISTER_ULONG((PULONG)b->Scl, origScl);
    UnmapReg(b->Sda, 8); UnmapReg(b->Scl, 8); b->Sda = b->Scl = NULL;
}

static ULONG VirtI2cReadPkt(CAMP_I2C_PKT *pkt)
{
    ULONG attempt, i;
    UCHAR addr7 = (UCHAR)(pkt->SlaveAddr8 >> 1);
    BOOLEAN addr16 = (pkt->Flags & 2u) != 0;
    PUCHAR dst = (PUCHAR)pkt->DataPtr;
    if (!dst || !pkt->DataLen) return (ULONG)STATUS_UNSUCCESSFUL;
    if (pkt->I2cMasterIndex == 5u) EnsureImx374ClockAndPor();
    for (attempt = 0; attempt < 8u; attempt++) {
        I2C_BUS b = {0};
        ULONG os = 0, oc = 0;
        if (attempt) SleepMs(4);
        if (!VirtI2cOpen(pkt->I2cMasterIndex, &b, &os, &oc)) { VirtI2cClose(&b, os, oc); continue; }
        if (attempt >= 5u) b.HalfUs = 6u;
        else if (attempt >= 2u) b.HalfUs = 4u;
        I2cStart(&b);
        if (!I2cWriteByte(&b, (UCHAR)(addr7 << 1))) goto retry_rd;
        if (addr16 && !I2cWriteByte(&b, (UCHAR)(pkt->RegAddr >> 8))) goto retry_rd;
        if (!I2cWriteByte(&b, (UCHAR)(pkt->RegAddr & 0xFF))) goto retry_rd;
        I2cStart(&b);
        if (!I2cWriteByte(&b, (UCHAR)((addr7 << 1) | 1))) goto retry_rd;
        for (i = 0; i < pkt->DataLen; i++) dst[i] = I2cReadByte(&b, (i + 1u) < pkt->DataLen);
        I2cStop(&b);
        VirtI2cClose(&b, os, oc);
        InterlockedIncrement(&g_StatVirtI2c);
        return 0u;
retry_rd:
        I2cStop(&b);
        VirtI2cClose(&b, os, oc);
    }
    return (ULONG)STATUS_UNSUCCESSFUL;
}

static ULONG VirtI2cWritePkt(CAMP_I2C_PKT *pkt)
{
    ULONG attempt, i;
    UCHAR addr7 = (UCHAR)(pkt->SlaveAddr8 >> 1);
    BOOLEAN addr16 = (pkt->Flags & 2u) != 0;

    if (pkt->I2cMasterIndex == 5u) EnsureImx374ClockAndPor();

    /* Multi-register array protocol (qccamplatform8350 0x0f1b0 / qccam*sensor8350 0x0a4d8):
     *   Flags & 0x0800: ExtraPtr -> Count 8-byte CAMP_REG_ARRAY_ENTRY structs (RegAddr, LE RegData, DelayUs).
     *   Flags & 0x1000: coalesce up to 8 data bytes of sequential addresses (nextAddr == prevAddr + DataLen).
     *   On return: pkt->Count holds remaining unwritten count (0 on full success). */
    if ((pkt->Flags & 0x0800u) != 0u) {
        const CAMP_REG_ARRAY_ENTRY *entries = (const CAMP_REG_ARRAY_ENTRY *)pkt->ExtraPtr;
        ULONG total = pkt->Count;
        ULONG dataLen = pkt->DataLen;
        ULONG idx = 0u, openTry;
        I2C_BUS b = {0};
        ULONG os = 0, oc = 0;
        BOOLEAN opened = FALSE;

        if (!entries || total == 0u || (dataLen != 1u && dataLen != 2u)) return (ULONG)STATUS_UNSUCCESSFUL;

        for (openTry = 0u; openTry < 4u; openTry++) {
            if (openTry) SleepMs(2);
            if (VirtI2cOpen(pkt->I2cMasterIndex, &b, &os, &oc)) {
                opened = TRUE;
                break;
            }
            VirtI2cClose(&b, os, oc);
        }
        if (!opened) return (ULONG)STATUS_UNSUCCESSFUL;

        while (idx < total) {
            UCHAR buf[8];
            ULONG burstBytes = 0u;
            ULONG burstEntries = 0u;
            ULONG burstDelayUs = 0u;
            USHORT startAddr = entries[idx].RegAddr;
            USHORT prevAddr = startAddr;
            ULONG tries;
            BOOLEAN ok = FALSE;

            while ((idx + burstEntries) < total) {
                const CAMP_REG_ARRAY_ENTRY *e = &entries[idx + burstEntries];
                if (burstEntries > 0u) {
                    if ((pkt->Flags & 0x1000u) == 0u || pkt->I2cMasterIndex == 5u) break;
                    if (burstDelayUs != 0u) break;
                    if ((USHORT)(e->RegAddr - prevAddr) != (USHORT)dataLen) break;
                    if ((burstBytes + dataLen) > 8u) break;
                }
                if (dataLen == 2u) {
                    buf[burstBytes++] = (UCHAR)(e->RegData >> 8);
                    buf[burstBytes++] = (UCHAR)(e->RegData & 0xFFu);
                } else {
                    buf[burstBytes++] = (UCHAR)(e->RegData & 0xFFu);
                }
                prevAddr = e->RegAddr;
                burstDelayUs = e->DelayUs;
                burstEntries++;
                if (burstDelayUs != 0u) break;
            }

            for (tries = 0u; tries < 6u; tries++) {
                ULONG bi;
                if (tries) {
                    b.HalfUs = (tries >= 2u) ? 4u : 1u;
                    (VOID)I2cBusIdle(&b);
                    KeStallExecutionProcessor(30);
                }
                I2cStart(&b);
                if (!I2cWriteByte(&b, (UCHAR)(addr7 << 1))) { I2cStop(&b); continue; }
                if (addr16 && !I2cWriteByte(&b, (UCHAR)(startAddr >> 8))) { I2cStop(&b); continue; }
                if (!I2cWriteByte(&b, (UCHAR)(startAddr & 0xFFu))) { I2cStop(&b); continue; }
                for (bi = 0u; bi < burstBytes; bi++) {
                    if (!I2cWriteByte(&b, buf[bi])) break;
                }
                I2cStop(&b);
                if (bi == burstBytes) {
                    ok = TRUE;
                    if (tries) b.HalfUs = 1u;
                    break;
                }
            }

            if (!ok) {
                pkt->Count = (USHORT)(total - idx);
                VirtI2cClose(&b, os, oc);
                return (ULONG)STATUS_UNSUCCESSFUL;
            }

            idx += burstEntries;
            if (burstDelayUs) {
                if (burstDelayUs >= 1000u) {
                    SleepMs((burstDelayUs > 500000u ? 500000u : burstDelayUs) / 1000u);
                } else {
                    KeStallExecutionProcessor(burstDelayUs);
                }
            }
        }

        pkt->Count = 0u;
        VirtI2cClose(&b, os, oc);
        if (pkt->I2cMasterIndex == 5u) g_Slots[5].HasWrittenI2c = TRUE;
        InterlockedIncrement(&g_StatVirtI2c);
        return 0u;
    }

    {
        const UCHAR *src = (const UCHAR *)pkt->DataPtr;
        if (!src || !pkt->DataLen) return (ULONG)STATUS_UNSUCCESSFUL;
        for (attempt = 0; attempt < 8u; attempt++) {
            I2C_BUS b = {0};
            ULONG os = 0, oc = 0;
            if (attempt) SleepMs(4);
            if (!VirtI2cOpen(pkt->I2cMasterIndex, &b, &os, &oc)) { VirtI2cClose(&b, os, oc); continue; }
            if (attempt >= 5u) b.HalfUs = 6u;
            else if (attempt >= 2u) b.HalfUs = 4u;
            I2cStart(&b);
            if (!I2cWriteByte(&b, (UCHAR)(addr7 << 1))) goto retry_wr;
            if (addr16 && !I2cWriteByte(&b, (UCHAR)(pkt->RegAddr >> 8))) goto retry_wr;
            if (!I2cWriteByte(&b, (UCHAR)(pkt->RegAddr & 0xFF))) goto retry_wr;
            for (i = 0; i < pkt->DataLen; i++) {
                if (!I2cWriteByte(&b, src[i])) goto retry_wr;
            }
            I2cStop(&b);
            pkt->Count = 0u;
            VirtI2cClose(&b, os, oc);
            if (pkt->I2cMasterIndex == 5u) g_Slots[5].HasWrittenI2c = TRUE;
            InterlockedIncrement(&g_StatVirtI2c);
            return 0u;
retry_wr:
            I2cStop(&b);
            VirtI2cClose(&b, os, oc);
        }
    }
    return (ULONG)STATUS_UNSUCCESSFUL;
}

static ULONG VirtI2cSeqWrite(const CAMP_SEQ_ENTRY *ent, ULONG count)
{
    I2C_BUS b = {0};
    ULONG os = 0, oc = 0, i;
    ULONG master = ent[0].Field8;
    UCHAR addr7 = (UCHAR)((ent[0].FieldA >> 8) >> 1);
    BOOLEAN opened = FALSE;
    if (master == 5u) EnsureImx374ClockAndPor();
    for (i = 0; i < count; i++) {
        ULONG op = ent[i].Op;
        if (op == 1u) {
            ULONG nm = ent[i].Field8;
            UCHAR ns = (UCHAR)((ent[i].FieldA >> 8) >> 1);
            if (ns) addr7 = ns;
            if (opened && nm != master) { VirtI2cClose(&b, os, oc); opened = FALSE; }
            master = nm;
            if (master == 5u) EnsureImx374ClockAndPor();
        } else if (op == 8u) {
            UCHAR ab = ent[i].ByteC, db = ent[i].ByteD;
            USHORT ra = ent[i].Field8, rd = ent[i].FieldA;
            ULONG tries;
            BOOLEAN ok = FALSE;
            if (!opened) {
                if (!VirtI2cOpen(master, &b, &os, &oc)) { VirtI2cClose(&b, os, oc); return (ULONG)STATUS_UNSUCCESSFUL; }
                opened = TRUE;
            }
            for (tries = 0; tries < 4u; tries++) {
                if (tries) {
                    b.HalfUs = (tries >= 2u) ? 4u : 1u;
                    (VOID)I2cBusIdle(&b);
                    KeStallExecutionProcessor(50);
                }
                I2cStart(&b);
                if (!I2cWriteByte(&b, (UCHAR)(addr7 << 1))) { I2cStop(&b); continue; }
                if (ab == 2u && !I2cWriteByte(&b, (UCHAR)(ra >> 8))) { I2cStop(&b); continue; }
                if (!I2cWriteByte(&b, (UCHAR)(ra & 0xFF))) { I2cStop(&b); continue; }
                if (db == 2u && !I2cWriteByte(&b, (UCHAR)(rd >> 8))) { I2cStop(&b); continue; }
                if (!I2cWriteByte(&b, (UCHAR)(rd & 0xFF))) { I2cStop(&b); continue; }
                I2cStop(&b);
                ok = TRUE;
                if (master == 5u) g_Slots[5].HasWrittenI2c = TRUE;
                if (tries) b.HalfUs = 1u;
                break;
            }
            if (!ok) { VirtI2cClose(&b, os, oc); return (ULONG)STATUS_UNSUCCESSFUL; }
        } else if (op == 2u || op == 0x40u) {
            ULONG w = ent[i].FieldE;
            if (w > 500u) w = 500u;
            if (w) SleepMs(w);
        }
    }
    if (opened) VirtI2cClose(&b, os, oc);
    InterlockedIncrement(&g_StatVirtI2c);
    return 0u;
}

/* ---- Wrapped CAMP PrivateControl callback ---- */
static ULONG Q2qCamFltPrivateControl(PVOID Ctx, ULONG IoControlCode, PVOID InBuf, ULONG InLen, PVOID OutBuf, ULONG OutLen)
{
    PFN_CAMP_PRIVATE_CONTROL orig = g_OrigFn;
    ULONG rc = 0;
    LONG callNum;

    callNum = InterlockedIncrement(&g_StatCalls);
    InterlockedExchange(&g_StatLastIoctl, (LONG)IoControlCode);

    if (IoControlCode == CAMP_I2C_INIT && InBuf) {
        ULONG idx = *(PULONG)InBuf;
        KeWaitForSingleObject(&g_Lock, Executive, KernelMode, FALSE, NULL);
        PowerSlot(Ctx, idx, TRUE);
        KeSetEvent(&g_Lock, IO_NO_INCREMENT, FALSE);
        InterlockedIncrement(&g_StatInitOk);
        PublishStats();
        if (IS_VIRT_I2C(idx)) {
            EnableSm8350CampAndIspClocks();
            return 0u;
        }
        rc = orig ? orig(Ctx, IoControlCode, InBuf, InLen, OutBuf, OutLen) : 1u;
        if (rc == 0u) EnableSm8350CampAndIspClocks();
        return rc;
    }
    if (IoControlCode == CAMP_I2C_DEINIT && InBuf) {
        ULONG idx = *(PULONG)InBuf;
        if (!IS_VIRT_I2C(idx) && idx <= 3u && orig) rc = orig(Ctx, IoControlCode, InBuf, InLen, OutBuf, OutLen);
        KeWaitForSingleObject(&g_Lock, Executive, KernelMode, FALSE, NULL);
        PowerSlot(Ctx, idx, FALSE);
        KeSetEvent(&g_Lock, IO_NO_INCREMENT, FALSE);
        PublishStats();
        return rc;
    }
    if (IoControlCode == CAMP_I2C_READ && OutBuf) {
        CAMP_I2C_PKT *pkt = (CAMP_I2C_PKT *)OutBuf;
        if (IS_VIRT_I2C(pkt->I2cMasterIndex)) {
            KeWaitForSingleObject(&g_Lock, Executive, KernelMode, FALSE, NULL);
            rc = VirtI2cReadPkt(pkt);
            KeSetEvent(&g_Lock, IO_NO_INCREMENT, FALSE);
        } else {
            rc = orig ? orig(Ctx, IoControlCode, InBuf, InLen, OutBuf, OutLen) : 1u;
        }
        if (rc == 0u) InterlockedIncrement(&g_StatReadOk);
        if (callNum <= 32) PublishStats();
        return rc;
    }
    if ((IoControlCode == CAMP_I2C_WRITE || IoControlCode == CAMP_I2C_ASYNC_WRITE) && InBuf) {
        CAMP_I2C_PKT *pkt = (CAMP_I2C_PKT *)InBuf;
        if (IS_VIRT_I2C(pkt->I2cMasterIndex)) {
            KeWaitForSingleObject(&g_Lock, Executive, KernelMode, FALSE, NULL);
            rc = VirtI2cWritePkt(pkt);
            KeSetEvent(&g_Lock, IO_NO_INCREMENT, FALSE);
            if (callNum <= 32) PublishStats();
            return rc;
        }
    }
    if (IoControlCode == CAMP_I2C_WAIT_SYNC && InBuf) {
        USHORT master = *(const USHORT *)InBuf;
        if (IS_VIRT_I2C(master)) {
            if (callNum <= 32) PublishStats();
            return 0u;
        }
    }
    if (IoControlCode == CAMP_I2C_WRITE_DELAY && InBuf) {
        ULONG delayUs = *(const ULONG *)InBuf;
        CAMP_I2C_PKT *pkt = (CAMP_I2C_PKT *)((PUCHAR)InBuf + 8);
        if (IS_VIRT_I2C(pkt->I2cMasterIndex)) {
            KeWaitForSingleObject(&g_Lock, Executive, KernelMode, FALSE, NULL);
            rc = VirtI2cWritePkt(pkt);
            KeSetEvent(&g_Lock, IO_NO_INCREMENT, FALSE);
            if (rc == 0 && delayUs) {
                if (delayUs >= 1000u) SleepMs((delayUs > 500000u ? 500000u : delayUs) / 1000u);
                else KeStallExecutionProcessor(delayUs);
            }
            if (callNum <= 32) PublishStats();
            return rc;
        }
    }
    if (IoControlCode == CAMP_I2C_SET_FREQ && InBuf) {
        const CAMP_I2C_PKT *pkt = (const CAMP_I2C_PKT *)InBuf;
        if (IS_VIRT_I2C(pkt->I2cMasterIndex)) {
            if (callNum <= 32) PublishStats();
            return 0u;
        }
    }
    if ((IoControlCode == CAMP_I2C_SEQ_WRITE || IoControlCode == CAMP_I2C_ASYNC_SEQ_WRITE) && InBuf && InLen >= sizeof(CAMP_SEQ_ENTRY)) {
        const CAMP_SEQ_ENTRY *ent = (const CAMP_SEQ_ENTRY *)InBuf;
        if (IS_VIRT_I2C(ent[0].Field8)) {
            KeWaitForSingleObject(&g_Lock, Executive, KernelMode, FALSE, NULL);
            rc = VirtI2cSeqWrite(ent, InLen >> 4);
            KeSetEvent(&g_Lock, IO_NO_INCREMENT, FALSE);
            if (callNum <= 32) PublishStats();
            return rc;
        }
    }

    if (IoControlCode == 0x00232017u || IoControlCode == 0x00232087u || IoControlCode == 0x0023208Bu || IoControlCode == 0x0023208Fu) {
        rc = orig ? orig(Ctx, IoControlCode, InBuf, InLen, OutBuf, OutLen) : 1u;
        if (rc == 0) EnableSm8350CampAndIspClocks();
        if (callNum <= 32) PublishStats();
        return rc;
    }

    rc = orig ? orig(Ctx, IoControlCode, InBuf, InLen, OutBuf, OutLen) : 1u;
    if (callNum <= 32) PublishStats();
    return rc;
}

/* ---- KMDF Upper Filter plumbing ---- */
static VOID EvtGetTableComplete(WDFREQUEST Request, WDFIOTARGET Target, PWDF_REQUEST_COMPLETION_PARAMS Params, WDFCONTEXT Context)
{
    NTSTATUS status = Params->IoStatus.Status;
    UNREFERENCED_PARAMETER(Target);
    UNREFERENCED_PARAMETER(Context);
    if (NT_SUCCESS(status)) {
        PIRP irp = WdfRequestWdmGetIrp(Request);
        PUCHAR outBuf = NULL;
        size_t outLen = 0;
        if (NT_SUCCESS(WdfRequestRetrieveOutputBuffer(Request, 0x40, (PVOID *)&outBuf, &outLen)) && outBuf && outLen >= 0x40) {
            /* Buffered/Direct path */
        } else if (irp && irp->UserBuffer) {
            /* METHOD_NEITHER kernel-mode internal IOCTL path (sensor drivers pass OutputBufferLength == 8 for the 64-byte table) */
            PIO_STACK_LOCATION sp = IoGetCurrentIrpStackLocation(irp);
            if (sp && sp->Parameters.DeviceIoControl.OutputBufferLength >= sizeof(PVOID)) {
                outBuf = (PUCHAR)irp->UserBuffer;
            }
        }
        if (outBuf) {
            PVOID *pCtx = (PVOID *)(outBuf + 0x28);
            PFN_CAMP_PRIVATE_CONTROL *pFn = (PFN_CAMP_PRIVATE_CONTROL *)(outBuf + 0x30);
            if (*pFn && *pFn != Q2qCamFltPrivateControl) {
                InterlockedExchangePointer(&g_OrigCtx, *pCtx);
                InterlockedExchangePointer((PVOID *)&g_OrigFn, (PVOID)(*pFn));
                *pFn = Q2qCamFltPrivateControl;
                InterlockedIncrement(&g_StatTableHooked);
                PublishStats();
            }
        }
    }
    WdfRequestComplete(Request, status);
}

static VOID EvtIoInternalDeviceControl(WDFQUEUE Queue, WDFREQUEST Request, size_t OutputBufferLength, size_t InputBufferLength, ULONG IoControlCode)
{
    WDFDEVICE dev = WdfIoQueueGetDevice(Queue);
    WDFIOTARGET target = WdfDeviceGetIoTarget(dev);
    WDF_REQUEST_SEND_OPTIONS opts;
    BOOLEAN sent;

    UNREFERENCED_PARAMETER(OutputBufferLength);
    UNREFERENCED_PARAMETER(InputBufferLength);

    if (IoControlCode == IOCTL_CAMP_GET_PRIVATE_TABLE) {
        WdfRequestFormatRequestUsingCurrentType(Request);
        WdfRequestSetCompletionRoutine(Request, EvtGetTableComplete, NULL);
        if (!WdfRequestSend(Request, target, WDF_NO_SEND_OPTIONS)) {
            WdfRequestComplete(Request, WdfRequestGetStatus(Request));
        }
        return;
    }

    WdfRequestFormatRequestUsingCurrentType(Request);
    WDF_REQUEST_SEND_OPTIONS_INIT(&opts, WDF_REQUEST_SEND_OPTION_SEND_AND_FORGET);
    sent = WdfRequestSend(Request, target, &opts);
    if (!sent) WdfRequestComplete(Request, WdfRequestGetStatus(Request));
}

static NTSTATUS EvtPreprocessPnpStart(WDFDEVICE Device, PIRP Irp)
{
    InterlockedIncrement(&g_StatPreStart);
    EnableSm8350GccQmipClocks();
    PublishStats();
    IoSkipCurrentIrpStackLocation(Irp);
    return WdfDeviceWdmDispatchPreprocessedIrp(Device, Irp);
}

static NTSTATUS EvtCampD0Entry(WDFDEVICE Device, WDF_POWER_DEVICE_STATE PreviousState)
{
    UNREFERENCED_PARAMETER(Device);
    UNREFERENCED_PARAMETER(PreviousState);
    return STATUS_SUCCESS;
}

static NTSTATUS EvtDeviceAdd(WDFDRIVER Driver, PWDFDEVICE_INIT DeviceInit)
{
    WDFDEVICE dev;
    WDF_IO_QUEUE_CONFIG qc;
    WDF_PNPPOWER_EVENT_CALLBACKS pnp;
    UCHAR mnStart = IRP_MN_START_DEVICE;
    NTSTATUS status;

    UNREFERENCED_PARAMETER(Driver);
    WdfFdoInitSetFilter(DeviceInit);
    status = WdfDeviceInitAssignWdmIrpPreprocessCallback(DeviceInit, EvtPreprocessPnpStart, IRP_MJ_PNP, &mnStart, 1);
    if (!NT_SUCCESS(status)) return status;

    WDF_PNPPOWER_EVENT_CALLBACKS_INIT(&pnp);
    pnp.EvtDeviceD0Entry = EvtCampD0Entry;
    WdfDeviceInitSetPnpPowerEventCallbacks(DeviceInit, &pnp);

    status = WdfDeviceCreate(&DeviceInit, WDF_NO_OBJECT_ATTRIBUTES, &dev);
    if (!NT_SUCCESS(status)) return status;

    WDF_IO_QUEUE_CONFIG_INIT_DEFAULT_QUEUE(&qc, WdfIoQueueDispatchParallel);
    qc.EvtIoInternalDeviceControl = EvtIoInternalDeviceControl;
    qc.EvtIoDeviceControl = EvtIoInternalDeviceControl;
    return WdfIoQueueCreate(dev, &qc, WDF_NO_OBJECT_ATTRIBUTES, WDF_NO_HANDLE);
}

DRIVER_INITIALIZE DriverEntry;

NTSTATUS DriverEntry(PDRIVER_OBJECT DriverObject, PUNICODE_STRING RegistryPath)
{
    WDF_DRIVER_CONFIG cfg;
    if (!g_LockInit) {
        KeInitializeEvent(&g_Lock, SynchronizationEvent, TRUE);
        RtlZeroMemory(g_Slots, sizeof(g_Slots));
        RtlZeroMemory(g_PmicRegRef, sizeof(g_PmicRegRef));
        RtlZeroMemory(g_PmicRegOrig, sizeof(g_PmicRegOrig));
        g_LockInit = TRUE;
    }
    WDF_DRIVER_CONFIG_INIT(&cfg, EvtDeviceAdd);
    return WdfDriverCreate(DriverObject, RegistryPath, WDF_NO_OBJECT_ATTRIBUTES, &cfg, WDF_NO_HANDLE);
}
