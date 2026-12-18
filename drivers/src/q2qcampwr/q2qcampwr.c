/* SPDX-License-Identifier: GPL-2.0-only
 * q2qcampwr (2026-12-17, Stage 3 Fold3 all-5-cameras power/MCLK/reset/I2C probe & rail helper):
 *   - Slot 0: Rear Main IMX555 (cam-sensor0, CSIPHY0, cci0 m0 gpio107/108, MCLK0 gpio100, rst gpio136,
 *             main s2mpb02 LDO3 1.1V, LDO1 1.1V, BUCK2 1.3V, LDO7 1.8V, LDO14 2.825V) -> 0x1A reg 0x0016 == 0x0555
 *   - Slot 1: Cover Front IMX471 (cam-sensor1, CSIPHY5, cci0 m1 gpio109/110, MCLK2 gpio102, rst gpio202,
 *             main s2mpb02 LDO5 1.05V, BUCK2 1.3V, LDO9 1.8V, LDO15 2.8V) -> 0x10 reg 0x0016 == 0x0471
 *   - Slot 2: Rear Ultrawide S5K2LA/IMX258 (cam-sensor2, CSIPHY4, cci1 m0 gpio111/112, MCLK1 gpio101, rst gpio106,
 *             main s2mpb02 LDO4 1.2V, BUCK2 1.3V, LDO6 1.8V, LDO12 2.7V) -> 0x2D:0x0000==0x20CA or 0x1A:0x0016==0x0258
 *   - Slot 3: Rear Tele S5K3M5/HI1337 (cam-sensor3, CSIPHY2, QUP SE11 gpio48/49, MCLK0 gpio100, rst gpio93,
 *             custom1 gpio116, main s2mpb02 BUCK1 1.3V, BUCK2 1.3V, LDO6 1.8V, LDO17 2.8V) -> 0x2D:0x0000==0x30D5 or 0x21
 *   - Slot 4: Inner UDC IMX374 (cam-sensor11, CSIPHY3, QUP SE6 gpio28/29, MCLK3 gpio103,
 *             rst pca953x@22 pin 21 via gpio171/172 + gpio122, sub s2mpb02 LDO3 1.05V, LDO7 1.8V, LDO13 2.8V) -> 0x1A:0x0016==0x0374
 *
 * Optional Parameters (Services\Q2qCamPwr\Parameters):
 *   SensorMask (DWORD, default 0x1F): bitmask of slots 0..4 to probe.
 *   KeepMask   (DWORD, default 0x00): bitmask of slots 0..4 to keep powered/MCLK/reset-high after probe (I2C pads always restored).
 * Output: volatile key Services\Q2qCamPwr\Dump -> Regs (REG_BINARY of {tag, val} ULONG pairs) and Count (REG_DWORD).
 */
#include <ntddk.h>

#define TLMM_PAGE(pin)     (0x0F100000ULL + 0x1000ULL * (ULONGLONG)(pin))
#define GCC_CAM_BASE       0x00126000ULL
#define CAM_CC_GDSC_BASE   0x0AD0C120ULL
#define CAM_CC_MCLK_BASE   0x0AD0E000ULL

#define CFG_OE             0x200u
#define CFG_FUNC(c)        (((c) >> 2) & 0xFu)
#define IO_IN              1u
#define IO_OUT             2u

#define PMIC_ADDR          0x59
#define PMIC_REG_ID        0x00
#define PMIC_REG_BST2      0x1D
#define PMIC_LDO_EN        0x80
#define PMIC_BUCK_EN       0xC0

#define PCA_ADDR           0x22
#define PCA_IN2            0x02
#define PCA_OUT2           0x06
#define PCA_DIR2           0x0E
#define PCA_PIN21_BIT      0x20

#define MAX_PAIRS          256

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

static ULONG Pairs[2 * MAX_PAIRS];
static ULONG PairCount;

static VOID Put(ULONG tag, ULONG val)
{
    if (PairCount < MAX_PAIRS) {
        Pairs[PairCount * 2] = tag;
        Pairs[PairCount * 2 + 1] = val;
        PairCount++;
    }
}

static VOID SleepMs(ULONG ms)
{
    LARGE_INTEGER t;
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
    KeStallExecutionProcessor(b->HalfUs);
    return GetLine(b->Scl);
}

static VOID I2cStart(const I2C_BUS *b)
{
    LineSda(b, TRUE);
    KeStallExecutionProcessor(b->HalfUs);
    SclHigh(b);
    LineSda(b, FALSE);
    KeStallExecutionProcessor(b->HalfUs);
    LineScl(b, FALSE);
    KeStallExecutionProcessor(b->HalfUs);
}

static VOID I2cStop(const I2C_BUS *b)
{
    LineSda(b, FALSE);
    KeStallExecutionProcessor(b->HalfUs);
    SclHigh(b);
    LineSda(b, TRUE);
    KeStallExecutionProcessor(b->HalfUs);
}

static BOOLEAN I2cWriteByte(const I2C_BUS *b, UCHAR v)
{
    LONG bit;
    BOOLEAN ack;
    for (bit = 7; bit >= 0; bit--) {
        LineSda(b, ((v >> bit) & 1) != 0);
        KeStallExecutionProcessor(b->HalfUs);
        SclHigh(b);
        LineScl(b, FALSE);
    }
    LineSda(b, TRUE);
    KeStallExecutionProcessor(b->HalfUs);
    SclHigh(b);
    ack = !GetLine(b->Sda);
    LineScl(b, FALSE);
    KeStallExecutionProcessor(b->HalfUs);
    return ack;
}

static UCHAR I2cReadByte(const I2C_BUS *b, BOOLEAN ack)
{
    LONG bit;
    UCHAR v = 0;
    LineSda(b, TRUE);
    for (bit = 7; bit >= 0; bit--) {
        KeStallExecutionProcessor(b->HalfUs);
        SclHigh(b);
        v = (UCHAR)((v << 1) | (GetLine(b->Sda) ? 1u : 0u));
        LineScl(b, FALSE);
    }
    LineSda(b, !ack);
    KeStallExecutionProcessor(b->HalfUs);
    SclHigh(b);
    LineScl(b, FALSE);
    LineSda(b, TRUE);
    KeStallExecutionProcessor(b->HalfUs);
    return v;
}

static BOOLEAN I2cBusIdle(const I2C_BUS *b)
{
    ULONG k;
    LineSda(b, TRUE);
    LineScl(b, TRUE);
    KeStallExecutionProcessor(b->HalfUs * 4);
    for (k = 0; k < 9 && !GetLine(b->Sda); k++) {
        LineScl(b, FALSE);
        KeStallExecutionProcessor(b->HalfUs);
        SclHigh(b);
    }
    I2cStop(b);
    return GetLine(b->Sda) && GetLine(b->Scl);
}

static BOOLEAN I2cRead8(const I2C_BUS *b, UCHAR addr, UCHAR reg, UCHAR *val)
{
    I2cStart(b);
    if (!I2cWriteByte(b, (UCHAR)(addr << 1)) || !I2cWriteByte(b, reg)) { I2cStop(b); return FALSE; }
    I2cStart(b);
    if (!I2cWriteByte(b, (UCHAR)((addr << 1) | 1))) { I2cStop(b); return FALSE; }
    *val = I2cReadByte(b, FALSE);
    I2cStop(b);
    return TRUE;
}

static BOOLEAN I2cWrite8(const I2C_BUS *b, UCHAR addr, UCHAR reg, UCHAR val)
{
    BOOLEAN ok;
    I2cStart(b);
    ok = I2cWriteByte(b, (UCHAR)(addr << 1)) && I2cWriteByte(b, reg) && I2cWriteByte(b, val);
    I2cStop(b);
    return ok;
}

static BOOLEAN I2cWrite8Checked(const I2C_BUS *b, UCHAR addr, UCHAR reg, UCHAR val)
{
    ULONG tries;
    UCHAR rb = 0;
    for (tries = 0; tries < 4; tries++) {
        if (tries) SleepMs(5);
        if (!I2cBusIdle(b)) continue;
        if (I2cWrite8(b, addr, reg, val) && I2cRead8(b, addr, reg, &rb) && rb == val) return TRUE;
    }
    return FALSE;
}

/* 16-bit reg addr, 2-byte big-endian read; returns 0x80000000|val16 on ACK or 0xDEAD000x on error */
static ULONG I2cReadReg16Val16(const I2C_BUS *b, UCHAR addr, USHORT reg)
{
    UCHAR b0, b1;
    if (!I2cBusIdle(b)) return 0xDEAD0001u;
    I2cStart(b);
    if (!I2cWriteByte(b, (UCHAR)(addr << 1))) { I2cStop(b); return 0xDEAD0002u; }
    if (!I2cWriteByte(b, (UCHAR)(reg >> 8))) { I2cStop(b); return 0xDEAD0003u; }
    if (!I2cWriteByte(b, (UCHAR)(reg & 0xFF))) { I2cStop(b); return 0xDEAD0004u; }
    I2cStart(b);
    if (!I2cWriteByte(b, (UCHAR)((addr << 1) | 1))) { I2cStop(b); return 0xDEAD0005u; }
    b0 = I2cReadByte(b, TRUE);
    b1 = I2cReadByte(b, FALSE);
    I2cStop(b);
    return 0x80000000u | ((ULONG)b0 << 8) | (ULONG)b1;
}

/* ---- s2mpb02 helpers ---- */
static BOOLEAN PmicOpen(ULONG sda_pin, ULONG scl_pin, I2C_BUS *b, ULONG *orig_sda, ULONG *orig_scl, UCHAR *id0, UCHAR *bst2)
{
    ULONG tries;
    b->Sda = MapReg(TLMM_PAGE(sda_pin), 8);
    b->Scl = MapReg(TLMM_PAGE(scl_pin), 8);
    if (!b->Sda || !b->Scl) {
        UnmapReg(b->Sda, 8); UnmapReg(b->Scl, 8);
        b->Sda = NULL; b->Scl = NULL;
        return FALSE;
    }
    *orig_sda = READ_REGISTER_ULONG((PULONG)b->Sda);
    *orig_scl = READ_REGISTER_ULONG((PULONG)b->Scl);
    if (CFG_FUNC(*orig_sda) != 0 || CFG_FUNC(*orig_scl) != 0) {
        UnmapReg(b->Sda, 8); UnmapReg(b->Scl, 8);
        b->Sda = NULL; b->Scl = NULL;
        return FALSE;
    }
    b->ReleasedSda = 0;
    b->ReleasedScl = 0;
    b->HalfUs = 5;
    for (tries = 0; tries < 5; tries++) {
        if (tries) SleepMs(10);
        if (!I2cBusIdle(b)) continue;
        if (I2cRead8(b, PMIC_ADDR, PMIC_REG_BST2, bst2) && *bst2 == 0x90) {
            (VOID)I2cRead8(b, PMIC_ADDR, PMIC_REG_ID, id0);
            return TRUE;
        }
    }
    LineSda(b, TRUE); LineScl(b, TRUE);
    WRITE_REGISTER_ULONG((PULONG)b->Sda, *orig_sda & ~CFG_OE);
    WRITE_REGISTER_ULONG((PULONG)b->Scl, *orig_scl & ~CFG_OE);
    UnmapReg(b->Sda, 8); UnmapReg(b->Scl, 8);
    b->Sda = NULL; b->Scl = NULL;
    return FALSE;
}

static VOID PmicClose(I2C_BUS *b, ULONG orig_sda, ULONG orig_scl)
{
    if (!b->Sda || !b->Scl) return;
    LineSda(b, TRUE); LineScl(b, TRUE);
    WRITE_REGISTER_ULONG((PULONG)b->Sda, orig_sda & ~CFG_OE);
    WRITE_REGISTER_ULONG((PULONG)b->Scl, orig_scl & ~CFG_OE);
    UnmapReg(b->Sda, 8); UnmapReg(b->Scl, 8);
    b->Sda = NULL; b->Scl = NULL;
}

static BOOLEAN PmicSetLdo(const I2C_BUS *b, ULONG ldo, ULONG uv, SAVED_REG *save, ULONG *nsave)
{
    UCHAR reg = (UCHAR)(0x1E + (ldo - 1));
    ULONG step = (ldo <= 5) ? 12500u : 25000u;
    UCHAR vsel = (UCHAR)((uv - 600000u) / step);
    UCHAR orig = 0;
    if (!I2cRead8(b, PMIC_ADDR, reg, &orig)) return FALSE;
    save[*nsave].Reg = reg;
    save[*nsave].Orig = orig;
    save[*nsave].Saved = TRUE;
    (*nsave)++;
    if ((orig & 0x7Fu) != vsel) {
        if (!I2cWrite8Checked(b, PMIC_ADDR, reg, (UCHAR)((orig & PMIC_LDO_EN) | vsel))) return FALSE;
    }
    if (!I2cWrite8Checked(b, PMIC_ADDR, reg, (UCHAR)(PMIC_LDO_EN | vsel))) return FALSE;
    return TRUE;
}

static BOOLEAN PmicSetBuck(const I2C_BUS *b, ULONG buck, ULONG uv, SAVED_REG *save, ULONG *nsave)
{
    UCHAR c1 = (buck == 1) ? 0x0B : 0x0D;
    UCHAR c2 = (UCHAR)(c1 + 1);
    UCHAR vsel = (UCHAR)((uv - 400000u) / 6250u);
    UCHAR orig1 = 0, orig2 = 0;
    if (!I2cRead8(b, PMIC_ADDR, c1, &orig1) || !I2cRead8(b, PMIC_ADDR, c2, &orig2)) return FALSE;
    save[*nsave].Reg = c2; save[*nsave].Orig = orig2; save[*nsave].Saved = TRUE; (*nsave)++;
    save[*nsave].Reg = c1; save[*nsave].Orig = orig1; save[*nsave].Saved = TRUE; (*nsave)++;
    if (orig2 != vsel) {
        if (!I2cWrite8Checked(b, PMIC_ADDR, c2, vsel)) return FALSE;
    }
    if ((orig1 & PMIC_BUCK_EN) != PMIC_BUCK_EN) {
        if (!I2cWrite8Checked(b, PMIC_ADDR, c1, (UCHAR)((orig1 & ~PMIC_BUCK_EN) | PMIC_BUCK_EN))) return FALSE;
    }
    return TRUE;
}

static VOID PmicRestore(const I2C_BUS *b, const SAVED_REG *save, ULONG nsave)
{
    LONG i;
    for (i = (LONG)nsave - 1; i >= 0; i--) {
        if (save[i].Saved) (VOID)I2cWrite8Checked(b, PMIC_ADDR, save[i].Reg, save[i].Orig);
    }
}

/* ---- GCC & cam_cc MCLK helpers ---- */
static BOOLEAN EnableCamGcc(volatile ULONG *gcc)
{
    ULONG ahb, xo, i;
    ahb = READ_REGISTER_ULONG((PULONG)((PUCHAR)gcc + 0x04));
    xo  = READ_REGISTER_ULONG((PULONG)((PUCHAR)gcc + 0x18));
    Put(0x0010, ahb);
    Put(0x0011, xo);
    WRITE_REGISTER_ULONG((PULONG)((PUCHAR)gcc + 0x04), ahb | 1u);
    WRITE_REGISTER_ULONG((PULONG)((PUCHAR)gcc + 0x18), xo | 1u);
    for (i = 0; i < 500; i++) {
        ahb = READ_REGISTER_ULONG((PULONG)((PUCHAR)gcc + 0x04));
        xo  = READ_REGISTER_ULONG((PULONG)((PUCHAR)gcc + 0x18));
        if (((ahb | xo) & 0x80000000u) == 0) break;
        KeStallExecutionProcessor(1);
    }
    Put(0x0012, ahb);
    Put(0x0013, xo);
    return ((ahb | xo) & 0x80000000u) == 0;
}

static BOOLEAN MclkEnable(volatile ULONG *mclk_base, ULONG idx, volatile ULONG **pin_out, ULONG *orig_cfg)
{
    ULONG rcgr = idx * 0x1Cu;
    ULONG cbcr = rcgr + 0x18u;
    ULONG i, v;
    volatile ULONG *pin = MapReg(TLMM_PAGE(100u + idx), 8);
    if (!pin) return FALSE;
    *pin_out = pin;
    *orig_cfg = READ_REGISTER_ULONG((PULONG)pin);
    /* BI_TCXO (src=0), pre_div=1 (hid=1) -> 19.2 MHz */
    WRITE_REGISTER_ULONG((PULONG)((PUCHAR)mclk_base + rcgr + 0x04), 0x0001u);
    WRITE_REGISTER_ULONG((PULONG)((PUCHAR)mclk_base + rcgr + 0x08), 0u);
    WRITE_REGISTER_ULONG((PULONG)((PUCHAR)mclk_base + rcgr + 0x0C), 0u);
    WRITE_REGISTER_ULONG((PULONG)((PUCHAR)mclk_base + rcgr + 0x10), 0u);
    v = READ_REGISTER_ULONG((PULONG)((PUCHAR)mclk_base + rcgr));
    WRITE_REGISTER_ULONG((PULONG)((PUCHAR)mclk_base + rcgr), v | 1u);
    for (i = 0; i < 200; i++) {
        if ((READ_REGISTER_ULONG((PULONG)((PUCHAR)mclk_base + rcgr)) & 1u) == 0) break;
        KeStallExecutionProcessor(1);
    }
    v = READ_REGISTER_ULONG((PULONG)((PUCHAR)mclk_base + cbcr));
    WRITE_REGISTER_ULONG((PULONG)((PUCHAR)mclk_base + cbcr), v | 1u);
    for (i = 0; i < 200; i++) {
        v = READ_REGISTER_ULONG((PULONG)((PUCHAR)mclk_base + cbcr));
        if ((v & 0x80000000u) == 0) break;
        KeStallExecutionProcessor(1);
    }
    /* func=1 (cam_mclk), 4mA (1<<6), no pull */
    WRITE_REGISTER_ULONG((PULONG)pin, (1u << 6) | (1u << 2));
    return (v & 0x80000000u) == 0;
}

static VOID MclkDisable(volatile ULONG *mclk_base, ULONG idx, volatile ULONG *pin, ULONG orig_cfg, BOOLEAN keep)
{
    ULONG cbcr = idx * 0x1Cu + 0x18u;
    if (!keep) {
        ULONG v = READ_REGISTER_ULONG((PULONG)((PUCHAR)mclk_base + cbcr));
        WRITE_REGISTER_ULONG((PULONG)((PUCHAR)mclk_base + cbcr), v & ~1u);
        if (pin) WRITE_REGISTER_ULONG((PULONG)pin, orig_cfg);
    }
    UnmapReg(pin, 8);
}

/* ---- Sensor I2C probe on arbitrary TLMM SDA/SCL pair with configurable speed (always restores pads) ---- */
static VOID ProbeSensorBusEx(ULONG tag_base, ULONG sda_pin, ULONG scl_pin, ULONG half_us,
                             UCHAR addr1, USHORT reg1,
                             UCHAR addr2, USHORT reg2,
                             UCHAR addr3, USHORT reg3)
{
    I2C_BUS b;
    ULONG orig_sda, orig_scl;
    b.Sda = MapReg(TLMM_PAGE(sda_pin), 8);
    b.Scl = MapReg(TLMM_PAGE(scl_pin), 8);
    if (!b.Sda || !b.Scl) {
        Put(tag_base + 0, 0xDEAD00F0u);
        UnmapReg(b.Sda, 8); UnmapReg(b.Scl, 8);
        return;
    }
    orig_sda = READ_REGISTER_ULONG((PULONG)b.Sda);
    orig_scl = READ_REGISTER_ULONG((PULONG)b.Scl);
    Put(tag_base + 0, orig_sda);
    Put(tag_base + 1, orig_scl);
    /* func=0 GPIO, 4mA, pull-up (3) */
    b.ReleasedSda = (1u << 6) | 3u;
    b.ReleasedScl = (1u << 6) | 3u;
    b.HalfUs = half_us;
    if (addr1) Put(tag_base + 2, I2cReadReg16Val16(&b, addr1, reg1));
    if (addr2) Put(tag_base + 3, I2cReadReg16Val16(&b, addr2, reg2));
    if (addr3) Put(tag_base + 4, I2cReadReg16Val16(&b, addr3, reg3));
    LineSda(&b, TRUE);
    LineScl(&b, TRUE);
    WRITE_REGISTER_ULONG((PULONG)b.Sda, orig_sda);
    WRITE_REGISTER_ULONG((PULONG)b.Scl, orig_scl);
    UnmapReg(b.Sda, 8);
    UnmapReg(b.Scl, 8);
}

static VOID ProbeSensorBus(ULONG tag_base, ULONG sda_pin, ULONG scl_pin,
                           UCHAR addr1, USHORT reg1,
                           UCHAR addr2, USHORT reg2,
                           UCHAR addr3, USHORT reg3)
{
    ProbeSensorBusEx(tag_base, sda_pin, scl_pin, 4u, addr1, reg1, addr2, reg2, addr3, reg3);
}

/* Read-only dump of pca953x@22 IN0..2, OUT0..2, DIR0..2 (tags base+0..2) */
static VOID DumpPcaRegs(ULONG tag_base)
{
    I2C_BUS b;
    ULONG orig_sda, orig_scl;
    UCHAR in0 = 0, in1 = 0, in2 = 0, out0 = 0, out1 = 0, out2 = 0, d0 = 0, d1 = 0, d2 = 0;
    b.Sda = MapReg(TLMM_PAGE(171), 8);
    b.Scl = MapReg(TLMM_PAGE(172), 8);
    if (!b.Sda || !b.Scl) { UnmapReg(b.Sda, 8); UnmapReg(b.Scl, 8); return; }
    orig_sda = READ_REGISTER_ULONG((PULONG)b.Sda);
    orig_scl = READ_REGISTER_ULONG((PULONG)b.Scl);
    if (CFG_FUNC(orig_sda) == 0 && CFG_FUNC(orig_scl) == 0) {
        b.ReleasedSda = orig_sda & ~CFG_OE;
        b.ReleasedScl = orig_scl & ~CFG_OE;
        b.HalfUs = 5;
        if (I2cBusIdle(&b)) {
            if (I2cRead8(&b, PCA_ADDR, 0x00, &in0) && I2cRead8(&b, PCA_ADDR, 0x01, &in1) && I2cRead8(&b, PCA_ADDR, 0x02, &in2)) {
                Put(tag_base + 0, 0x80000000u | ((ULONG)in2 << 16) | ((ULONG)in1 << 8) | in0);
            }
            if (I2cRead8(&b, PCA_ADDR, 0x04, &out0) && I2cRead8(&b, PCA_ADDR, 0x05, &out1) && I2cRead8(&b, PCA_ADDR, 0x06, &out2)) {
                Put(tag_base + 1, 0x80000000u | ((ULONG)out2 << 16) | ((ULONG)out1 << 8) | out0);
            }
            if (I2cRead8(&b, PCA_ADDR, 0x0C, &d0) && I2cRead8(&b, PCA_ADDR, 0x0D, &d1) && I2cRead8(&b, PCA_ADDR, 0x0E, &d2)) {
                Put(tag_base + 2, 0x80000000u | ((ULONG)d2 << 16) | ((ULONG)d1 << 8) | d0);
            }
        }
        LineSda(&b, TRUE); LineScl(&b, TRUE);
        WRITE_REGISTER_ULONG((PULONG)b.Sda, orig_sda & ~CFG_OE);
        WRITE_REGISTER_ULONG((PULONG)b.Scl, orig_scl & ~CFG_OE);
    }
    UnmapReg(b.Sda, 8); UnmapReg(b.Scl, 8);
}

/* ---- 7-bit I2C address ACK scan (0x08..0x77, always restores pads) ---- */
static VOID ScanI2cBus7(ULONG tag_base, ULONG sda_pin, ULONG scl_pin)
{
    I2C_BUS b;
    ULONG orig_sda, orig_scl, found = 0;
    UCHAR addr;
    b.Sda = MapReg(TLMM_PAGE(sda_pin), 8);
    b.Scl = MapReg(TLMM_PAGE(scl_pin), 8);
    if (!b.Sda || !b.Scl) {
        UnmapReg(b.Sda, 8); UnmapReg(b.Scl, 8);
        return;
    }
    orig_sda = READ_REGISTER_ULONG((PULONG)b.Sda);
    orig_scl = READ_REGISTER_ULONG((PULONG)b.Scl);
    b.ReleasedSda = (1u << 6) | 3u;
    b.ReleasedScl = (1u << 6) | 3u;
    b.HalfUs = 4;
    if (I2cBusIdle(&b)) {
        for (addr = 0x08u; addr <= 0x77u; addr++) {
            I2cStart(&b);
            if (I2cWriteByte(&b, (UCHAR)(addr << 1))) {
                if (found < 12u) Put(tag_base + found, 0x80000000u | (ULONG)addr);
                found++;
            }
            I2cStop(&b);
            KeStallExecutionProcessor(20);
        }
    }
    Put(tag_base + 0x0Fu, found);
    LineSda(&b, TRUE);
    LineScl(&b, TRUE);
    WRITE_REGISTER_ULONG((PULONG)b.Sda, orig_sda);
    WRITE_REGISTER_ULONG((PULONG)b.Scl, orig_scl);
    UnmapReg(b.Sda, 8);
    UnmapReg(b.Scl, 8);
}

/* ---- TLMM GPIO output pulse helper ---- */
static volatile ULONG *GpioDriveOpen(ULONG pin, ULONG *orig_cfg, ULONG *orig_io, BOOLEAN high)
{
    volatile ULONG *p = MapReg(TLMM_PAGE(pin), 8);
    if (!p) return NULL;
    *orig_cfg = READ_REGISTER_ULONG((PULONG)p);
    *orig_io  = READ_REGISTER_ULONG((PULONG)(p + 1));
    WRITE_REGISTER_ULONG((PULONG)(p + 1), high ? IO_OUT : 0u);
    WRITE_REGISTER_ULONG((PULONG)p, (((*orig_cfg) & 0x0800u) ? 0x1000u : 0u) | CFG_OE | (1u << 6));
    return p;
}

static VOID GpioDriveClose(volatile ULONG *p, ULONG orig_cfg, ULONG orig_io, BOOLEAN keep)
{
    if (!p) return;
    if (!keep) {
        WRITE_REGISTER_ULONG((PULONG)(p + 1), orig_io & IO_OUT);
        WRITE_REGISTER_ULONG((PULONG)p, orig_cfg);
    }
    UnmapReg(p, 8);
}

/* ---- pca953x@22 pin 21 reset helper (Inner UDC IMX374) ---- */
static BOOLEAN PcaSetPin21(BOOLEAN release_high, BOOLEAN restore_orig, UCHAR *saved_out2, UCHAR *saved_dir2, BOOLEAN *have_saved)
{
    I2C_BUS b;
    volatile ULONG *rst = MapReg(TLMM_PAGE(122), 8);
    ULONG orig_sda, orig_scl;
    UCHAR out2 = 0, dir2 = 0, in2 = 0;
    BOOLEAN ok = FALSE;

    if (rst) {
        ULONG rcfg = READ_REGISTER_ULONG((PULONG)rst);
        ULONG rio  = READ_REGISTER_ULONG((PULONG)(rst + 1));
        Put(0x4010, rcfg);
        Put(0x4011, rio);
        if (CFG_FUNC(rcfg) == 0 && (rcfg & CFG_OE) && !(rio & IO_OUT)) {
            WRITE_REGISTER_ULONG((PULONG)(rst + 1), IO_OUT);
            SleepMs(2);
        }
        UnmapReg(rst, 8);
    }

    b.Sda = MapReg(TLMM_PAGE(171), 8);
    b.Scl = MapReg(TLMM_PAGE(172), 8);
    if (!b.Sda || !b.Scl) {
        UnmapReg(b.Sda, 8); UnmapReg(b.Scl, 8);
        return FALSE;
    }
    orig_sda = READ_REGISTER_ULONG((PULONG)b.Sda);
    orig_scl = READ_REGISTER_ULONG((PULONG)b.Scl);
    Put(0x4012, orig_sda);
    Put(0x4013, orig_scl);
    if (CFG_FUNC(orig_sda) != 0 || CFG_FUNC(orig_scl) != 0) {
        UnmapReg(b.Sda, 8); UnmapReg(b.Scl, 8);
        return FALSE;
    }
    b.ReleasedSda = orig_sda & ~CFG_OE;
    b.ReleasedScl = orig_scl & ~CFG_OE;
    b.HalfUs = 5;
    if (I2cBusIdle(&b) && I2cRead8(&b, PCA_ADDR, PCA_OUT2, &out2) && I2cRead8(&b, PCA_ADDR, PCA_DIR2, &dir2)) {
        if (!*have_saved) {
            *saved_out2 = out2;
            *saved_dir2 = dir2;
            *have_saved = TRUE;
            Put(0x4014, ((ULONG)dir2 << 8) | out2);
        }
        if (restore_orig) {
            ok = I2cWrite8Checked(&b, PCA_ADDR, PCA_OUT2, *saved_out2) &&
                 I2cWrite8Checked(&b, PCA_ADDR, PCA_DIR2, *saved_dir2);
        } else {
            UCHAR new_out = release_high ? (UCHAR)(out2 | PCA_PIN21_BIT) : (UCHAR)(out2 & ~PCA_PIN21_BIT);
            UCHAR new_dir = (UCHAR)(dir2 & ~PCA_PIN21_BIT);
            ok = I2cWrite8Checked(&b, PCA_ADDR, PCA_OUT2, new_out) &&
                 I2cWrite8Checked(&b, PCA_ADDR, PCA_DIR2, new_dir);
            (VOID)I2cRead8(&b, PCA_ADDR, PCA_IN2, &in2);
            Put(release_high ? 0x4016 : 0x4015, ((ULONG)in2 << 16) | ((ULONG)new_dir << 8) | new_out);
        }
    }
    LineSda(&b, TRUE); LineScl(&b, TRUE);
    WRITE_REGISTER_ULONG((PULONG)b.Sda, orig_sda & ~CFG_OE);
    WRITE_REGISTER_ULONG((PULONG)b.Scl, orig_scl & ~CFG_OE);
    UnmapReg(b.Sda, 8); UnmapReg(b.Scl, 8);
    return ok;
}

static ULONG ReadParamDword(PCWSTR valName, ULONG defVal)
{
    UNICODE_STRING keyPath = RTL_CONSTANT_STRING(L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\Q2qCamPwr\\Parameters");
    UNICODE_STRING vn;
    OBJECT_ATTRIBUTES oa;
    HANDLE h = NULL;
    UCHAR buf[sizeof(KEY_VALUE_PARTIAL_INFORMATION) + sizeof(ULONG)];
    ULONG len = 0, out = defVal;
    RtlInitUnicodeString(&vn, valName);
    InitializeObjectAttributes(&oa, &keyPath, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    if (NT_SUCCESS(ZwOpenKey(&h, KEY_READ, &oa))) {
        if (NT_SUCCESS(ZwQueryValueKey(h, &vn, KeyValuePartialInformation, buf, sizeof(buf), &len))) {
            PKEY_VALUE_PARTIAL_INFORMATION info = (PKEY_VALUE_PARTIAL_INFORMATION)buf;
            if (info->Type == REG_DWORD && info->DataLength == sizeof(ULONG)) {
                RtlCopyMemory(&out, info->Data, sizeof(ULONG));
            }
        }
        ZwClose(h);
    }
    return out;
}

static VOID RunAll(ULONG sensorMask, ULONG keepMask)
{
    volatile ULONG *gcc = MapReg(GCC_CAM_BASE, 0x100);
    volatile ULONG *gdsc = MapReg(CAM_CC_GDSC_BASE, 8);
    volatile ULONG *mclk = MapReg(CAM_CC_MCLK_BASE, 0x100);
    I2C_BUS pm_main = {0}, pm_sub = {0};
    ULONG m_sda = 0, m_scl = 0, s_sda = 0, s_scl = 0;
    ULONG orig_gdsc = 0, orig_gdsc_clk = 0;
    UCHAR m_id = 0, m_bst = 0, s_id = 0, s_bst = 0;
    BOOLEAN gcc_ok = FALSE, main_ok = FALSE, sub_ok = FALSE;

    Put(0x0001, sensorMask);
    Put(0x0002, keepMask);
    if (!gcc || !mclk) {
        Put(0x0003, 0xDEAD0001u);
        UnmapReg(gcc, 0x100); UnmapReg(gdsc, 8); UnmapReg(mclk, 0x100);
        return;
    }
    gcc_ok = EnableCamGcc(gcc);
    Put(0x0004, gcc_ok ? 1u : 0u);
    if (!gcc_ok) {
        UnmapReg(gcc, 0x100); UnmapReg(gdsc, 8); UnmapReg(mclk, 0x100);
        return;
    }
    if (gdsc) {
        ULONG i, gval;
        orig_gdsc = READ_REGISTER_ULONG((PULONG)gdsc);
        orig_gdsc_clk = READ_REGISTER_ULONG((PULONG)(gdsc + 1));
        WRITE_REGISTER_ULONG((PULONG)(gdsc + 1), orig_gdsc_clk | 1u);
        WRITE_REGISTER_ULONG((PULONG)gdsc, orig_gdsc & ~1u);
        for (i = 0; i < 500; i++) {
            gval = READ_REGISTER_ULONG((PULONG)gdsc);
            if (gval & 0x80000000u) break;
            KeStallExecutionProcessor(1);
        }
        Put(0x0005, READ_REGISTER_ULONG((PULONG)gdsc));
    }

    /* Audit & test-enable the 8 SM8350 IFE0..2/IFE_LITE AHB/AREG/AXI CBCRs (no CPAS_TOP/CAMNOC raw MMIO without rail_mmcx) */
    {
        static const ULONG kCbcrOff[8] = {
            0x0030u, 0x0088u, 0x1030u, 0x1068u, 0x109Cu, 0x10D0u, 0x2040u, 0x2044u
        };
        volatile ULONG *ispCc = MapReg(0x0AD0A000ULL, 0x3000);
        if (ispCc) {
            ULONG origCbcr[8];
            ULONG i, mask = 0;
            for (i = 0; i < 8; i++) {
                volatile ULONG *r = (volatile ULONG *)((PUCHAR)ispCc + kCbcrOff[i]);
                ULONG v = READ_REGISTER_ULONG((PULONG)r);
                origCbcr[i] = v;
                Put(0x0030u + i, v);
                WRITE_REGISTER_ULONG((PULONG)r, v | 1u);
                if (READ_REGISTER_ULONG((PULONG)r) & 1u) mask |= (1u << i);
            }
            Put(0x0038u, mask);
            if (keepMask == 0) {
                for (i = 0; i < 8; i++) {
                    volatile ULONG *r = (volatile ULONG *)((PUCHAR)ispCc + kCbcrOff[i]);
                    WRITE_REGISTER_ULONG((PULONG)r, origCbcr[i]);
                }
            }
            UnmapReg(ispCc, 0x3000);
        }
    }

    main_ok = PmicOpen(78, 79, &pm_main, &m_sda, &m_scl, &m_id, &m_bst);
    Put(0x0020, main_ok ? (((ULONG)m_id << 8) | m_bst | 0x80000000u) : 0xDEAD0001u);
    sub_ok = PmicOpen(76, 77, &pm_sub, &s_sda, &s_scl, &s_id, &s_bst);
    Put(0x0021, sub_ok ? (((ULONG)s_id << 8) | s_bst | 0x80000000u) : 0xDEAD0001u);

    /* ---- Slot 0: Rear Main IMX555 ---- */
    if ((sensorMask & (1u << 0)) && main_ok) {
        SAVED_REG sv[8]; ULONG nsv = 0;
        volatile ULONG *mpin = NULL, *rpin = NULL;
        ULONG mcfg = 0, rcfg = 0, rio = 0;
        BOOLEAN keep = (keepMask & (1u << 0)) != 0;
        BOOLEAN ok = PmicSetLdo(&pm_main, 3, 1100000, sv, &nsv) &&
                     PmicSetLdo(&pm_main, 1, 1100000, sv, &nsv) &&
                     PmicSetBuck(&pm_main, 2, 1300000, sv, &nsv) &&
                     PmicSetLdo(&pm_main, 7, 1800000, sv, &nsv) &&
                     PmicSetLdo(&pm_main, 14, 2825000, sv, &nsv);
        Put(0x1000, ok ? 1u : 0u);
        if (ok) {
            SleepMs(2);
            ok = MclkEnable(mclk, 0, &mpin, &mcfg);
            Put(0x1001, ok ? 1u : 0u);
            SleepMs(1);
            rpin = GpioDriveOpen(136, &rcfg, &rio, FALSE);
            SleepMs(2);
            if (rpin) WRITE_REGISTER_ULONG((PULONG)(rpin + 1), IO_OUT);
            SleepMs(12);
            ProbeSensorBus(0x1010, 107, 108, 0x1A, 0x0016, 0x50, 0x0000, 0x51, 0x0000);
            GpioDriveClose(rpin, rcfg, rio, keep);
            MclkDisable(mclk, 0, mpin, mcfg, keep);
        }
        if (!keep) PmicRestore(&pm_main, sv, nsv);
        SleepMs(2);
    }

    /* ---- Slot 1: Cover Front IMX471 (exact Samsung eid=6 powerSetting order + 15 ms post-reset + I2C scan) ---- */
    if ((sensorMask & (1u << 1)) && main_ok) {
        SAVED_REG sv[8]; ULONG nsv = 0;
        volatile ULONG *mpin = NULL, *rpin = NULL;
        ULONG mcfg = 0, rcfg = 0, rio = 0;
        BOOLEAN keep = (keepMask & (1u << 1)) != 0;
        BOOLEAN ok = FALSE;
        rpin = GpioDriveOpen(202, &rcfg, &rio, FALSE);
        SleepMs(2);
        if (PmicSetBuck(&pm_main, 2, 1300000, sv, &nsv)) {
            SleepMs(2);
            if (PmicSetLdo(&pm_main, 15, 2800000, sv, &nsv)) {
                SleepMs(2);
                if (PmicSetLdo(&pm_main, 9, 1800000, sv, &nsv)) {
                    SleepMs(2);
                    ok = PmicSetLdo(&pm_main, 5, 1050000, sv, &nsv);
                }
            }
        }
        Put(0x2000, ok ? 1u : 0u);
        if (ok) {
            SleepMs(3);
            ok = MclkEnable(mclk, 2, &mpin, &mcfg);
            Put(0x2001, ok ? 1u : 0u);
            SleepMs(2);
            if (rpin) WRITE_REGISTER_ULONG((PULONG)(rpin + 1), IO_OUT);
            SleepMs(15);
            Put(0x2002, rcfg);
            Put(0x2003, rio);
            Put(0x2004, rpin ? READ_REGISTER_ULONG((PULONG)rpin) : 0xDEADu);
            Put(0x2005, rpin ? READ_REGISTER_ULONG((PULONG)(rpin + 1)) : 0xDEADu);
            Put(0x2006, READ_REGISTER_ULONG((PULONG)((PUCHAR)mclk + 0x50u)));
            ProbeSensorBus(0x2010, 109, 110, 0x10, 0x0016, 0x51, 0x0000, 0x50, 0x0000);
            ProbeSensorBus(0x2030, 109, 110, 0x50, 0x0000, 0x50, 0x0002, 0x50, 0x0004);
            ProbeSensorBus(0x2038, 109, 110, 0x50, 0x0020, 0x50, 0x0022, 0x50, 0x0024);
            ScanI2cBus7(0x2020, 109, 110);
            DumpPcaRegs(0x2060);
            /* Retry A: stronger drive (8mA) + pull-up on gpio202, 30ms settle, slower I2C (HalfUs=12) */
            if (rpin) {
                WRITE_REGISTER_ULONG((PULONG)(rpin + 1), IO_OUT);
                WRITE_REGISTER_ULONG((PULONG)rpin, ((rcfg & 0x0800u) ? 0x1000u : 0u) | CFG_OE | (3u << 6) | 3u);
            }
            SleepMs(30);
            Put(0x203E, rpin ? READ_REGISTER_ULONG((PULONG)(rpin + 1)) : 0xDEADu);
            ProbeSensorBusEx(0x2040, 109, 110, 12u, 0x10, 0x0016, 0x1A, 0x0016, 0x34, 0x0016);
            /* Retry B: re-pulse gpio202 LOW 5ms -> HIGH 25ms with MCLK2 already active, slower I2C + full 7-bit scan */
            if (rpin) {
                WRITE_REGISTER_ULONG((PULONG)(rpin + 1), 0u);
                SleepMs(5);
                WRITE_REGISTER_ULONG((PULONG)(rpin + 1), IO_OUT);
                SleepMs(25);
            }
            ProbeSensorBusEx(0x2048, 109, 110, 12u, 0x10, 0x0016, 0x20, 0x0016, 0x18, 0x0016);
            ScanI2cBus7(0x2050, 109, 110);
            MclkDisable(mclk, 2, mpin, mcfg, keep);
        }
        GpioDriveClose(rpin, rcfg, rio, keep);
        if (!keep) PmicRestore(&pm_main, sv, nsv);
        SleepMs(2);
    }

    /* ---- Slot 2: Rear Ultrawide S5K2LA / IMX258 ---- */
    if ((sensorMask & (1u << 2)) && main_ok) {
        SAVED_REG sv[8]; ULONG nsv = 0;
        volatile ULONG *mpin = NULL, *rpin = NULL;
        ULONG mcfg = 0, rcfg = 0, rio = 0;
        BOOLEAN keep = (keepMask & (1u << 2)) != 0;
        BOOLEAN ok = PmicSetLdo(&pm_main, 4, 1200000, sv, &nsv) &&
                     PmicSetBuck(&pm_main, 2, 1300000, sv, &nsv) &&
                     PmicSetLdo(&pm_main, 6, 1800000, sv, &nsv) &&
                     PmicSetLdo(&pm_main, 12, 2700000, sv, &nsv);
        Put(0x3000, ok ? 1u : 0u);
        if (ok) {
            SleepMs(2);
            ok = MclkEnable(mclk, 1, &mpin, &mcfg);
            Put(0x3001, ok ? 1u : 0u);
            SleepMs(1);
            rpin = GpioDriveOpen(106, &rcfg, &rio, FALSE);
            SleepMs(2);
            if (rpin) WRITE_REGISTER_ULONG((PULONG)(rpin + 1), IO_OUT);
            SleepMs(18);
            ProbeSensorBus(0x3010, 111, 112, 0x2D, 0x0000, 0x1A, 0x0016, 0x52, 0x0000);
            GpioDriveClose(rpin, rcfg, rio, keep);
            MclkDisable(mclk, 1, mpin, mcfg, keep);
        }
        if (!keep) PmicRestore(&pm_main, sv, nsv);
        SleepMs(2);
    }

    /* ---- Slot 3: Rear Tele S5K3M5 / HI1337 (QUP SE11 gpio48/49) ---- */
    if ((sensorMask & (1u << 3)) && main_ok) {
        SAVED_REG sv[8]; ULONG nsv = 0;
        volatile ULONG *mpin = NULL, *rpin = NULL, *epin = NULL;
        ULONG mcfg = 0, rcfg = 0, rio = 0, ecfg = 0, eio = 0;
        BOOLEAN keep = (keepMask & (1u << 3)) != 0;
        BOOLEAN ok = PmicSetBuck(&pm_main, 1, 1300000, sv, &nsv) &&
                     PmicSetBuck(&pm_main, 2, 1300000, sv, &nsv) &&
                     PmicSetLdo(&pm_main, 6, 1800000, sv, &nsv) &&
                     PmicSetLdo(&pm_main, 17, 2800000, sv, &nsv);
        Put(0x3800, ok ? 1u : 0u);
        if (ok) {
            epin = GpioDriveOpen(116, &ecfg, &eio, TRUE); /* TELECAM_CORE_LDO_EN */
            SleepMs(2);
            ok = MclkEnable(mclk, 0, &mpin, &mcfg);
            Put(0x3801, ok ? 1u : 0u);
            SleepMs(1);
            rpin = GpioDriveOpen(93, &rcfg, &rio, FALSE);
            SleepMs(2);
            if (rpin) WRITE_REGISTER_ULONG((PULONG)(rpin + 1), IO_OUT);
            SleepMs(12);
            ProbeSensorBus(0x3810, 48, 49, 0x2D, 0x0000, 0x21, 0x0000, 0x21, 0x0716);
            GpioDriveClose(rpin, rcfg, rio, keep);
            MclkDisable(mclk, 0, mpin, mcfg, keep);
            GpioDriveClose(epin, ecfg, eio, keep);
        }
        if (!keep) PmicRestore(&pm_main, sv, nsv);
        SleepMs(2);
    }

    /* ---- Slot 4: Inner UDC IMX374 (QUP SE6 gpio28/29 + s2mpb02_sub + pca953x@22 pin 21) ---- */
    if ((sensorMask & (1u << 4)) && sub_ok) {
        SAVED_REG sv[8]; ULONG nsv = 0;
        volatile ULONG *mpin = NULL;
        ULONG mcfg = 0;
        UCHAR pca_o = 0, pca_d = 0;
        BOOLEAN pca_saved = FALSE;
        BOOLEAN keep = (keepMask & (1u << 4)) != 0;
        BOOLEAN ok = PmicSetLdo(&pm_sub, 3, 1050000, sv, &nsv) &&
                     PmicSetLdo(&pm_sub, 7, 1800000, sv, &nsv) &&
                     PmicSetLdo(&pm_sub, 13, 2800000, sv, &nsv);
        Put(0x4000, ok ? 1u : 0u);
        if (ok) {
            SleepMs(2);
            ok = MclkEnable(mclk, 3, &mpin, &mcfg);
            Put(0x4001, ok ? 1u : 0u);
            SleepMs(1);
            ok = PcaSetPin21(FALSE, FALSE, &pca_o, &pca_d, &pca_saved);
            SleepMs(2);
            ok = ok && PcaSetPin21(TRUE, FALSE, &pca_o, &pca_d, &pca_saved);
            Put(0x4002, ok ? 1u : 0u);
            SleepMs(12);
            ProbeSensorBus(0x4020, 28, 29, 0x1A, 0x0016, 0x11, 0x0016, 0x51, 0x0000);
            if (!keep && pca_saved) (VOID)PcaSetPin21(FALSE, TRUE, &pca_o, &pca_d, &pca_saved);
            MclkDisable(mclk, 3, mpin, mcfg, keep);
        }
        if (!keep) PmicRestore(&pm_sub, sv, nsv);
        SleepMs(2);
    }

    PmicClose(&pm_sub, s_sda, s_scl);
    PmicClose(&pm_main, m_sda, m_scl);
    if (gdsc) {
        if (keepMask == 0) {
            WRITE_REGISTER_ULONG((PULONG)gdsc, orig_gdsc);
            WRITE_REGISTER_ULONG((PULONG)(gdsc + 1), orig_gdsc_clk);
        }
        UnmapReg(gdsc, 8);
    }
    UnmapReg(mclk, 0x100);
    UnmapReg(gcc, 0x100);
    Put(0xFFFF, 0x600D0001u);
}

DRIVER_INITIALIZE DriverEntry;
static DRIVER_UNLOAD Unload;

static VOID Unload(PDRIVER_OBJECT object)
{
    UNREFERENCED_PARAMETER(object);
}

NTSTATUS DriverEntry(PDRIVER_OBJECT object, PUNICODE_STRING path)
{
    UNICODE_STRING name = RTL_CONSTANT_STRING(L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\Q2qCamPwr\\Dump");
    UNICODE_STRING value = RTL_CONSTANT_STRING(L"Regs");
    UNICODE_STRING count_name = RTL_CONSTANT_STRING(L"Count");
    OBJECT_ATTRIBUTES attributes;
    HANDLE key = NULL;
    ULONG disposition = 0;
    ULONG sensorMask, keepMask;
    NTSTATUS status;

    UNREFERENCED_PARAMETER(path);
    object->DriverUnload = Unload;
    PairCount = 0;

    sensorMask = ReadParamDword(L"SensorMask", 0x1Fu);
    keepMask   = ReadParamDword(L"KeepMask", 0u);
    RunAll(sensorMask, keepMask);

    InitializeObjectAttributes(&attributes, &name, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    status = ZwCreateKey(&key, KEY_SET_VALUE, &attributes, 0, NULL, REG_OPTION_VOLATILE, &disposition);
    if (NT_SUCCESS(status)) {
        status = ZwSetValueKey(key, &value, 0, REG_BINARY, Pairs, PairCount * 8);
        ZwSetValueKey(key, &count_name, 0, REG_DWORD, &PairCount, sizeof(PairCount));
        ZwClose(key);
    }
    return status;
}
