/* SPDX-License-Identifier: GPL-2.0-only
 * q2qfppwr (2026-12-07, fingerprint path B): one-shot power switch of the Goodix GW36T1 side fingerprint sensor, for the
 * TrustZone path (the TA securefp owns the SPI bus and its pads; fp1 showed that the SE12 pad pages of the TLMM are
 * protected from the normal world, so this driver never touches gpio52-55). Same rail and reset as the Samsung kernel
 * driver (drivers/fingerprint/gw3x_common.c, GPL-2.0): VDD_BTP_3P3 = main s2mpb02 (i2c-gpio gpio78 SDA / gpio79 SCL, 0x59)
 * LDO16 at 3.3 V (0x6C), reset gpio39 (output), IRQ gpio38 (input, pull-down).
 * Services\Q2qFpPwr\Parameters\Mode: 1 = on (rail on, 11 ms, reset high, 5 ms, reset pulse 3 ms, 50 ms), 0 = off (reset low,
 * 11 ms, rail off). Result pairs (id, value) in the VOLATILE key Services\Q2qFpPwr\Dump "Regs".
 */
#include <ntddk.h>

#define TLMM_PAGE(pin)   (0x0F100000u + 0x1000u * (pin))
#define CFG_OE           0x200u
#define CFG_FUNC(c)      (((c) >> 2) & 0xFu)
#define IO_IN            1u
#define IO_OUT           2u
#define PULL_DOWN        1u
#define SUB_PMIC         0x59
#define REG_ID           0x1D
#define REG_L16          0x2D
#define LDO_EN           0x80
#define L16_3V3          0x6C

enum { P_IRQ, P_RST, P_SDA, P_SCL, NPIN };
static const ULONG Pins[NPIN] = { 38, 39, 78, 79 };
enum { R_OK = 0, R_MAP = 1, R_GATE = 2, R_PMIC_STUCK = 3, R_PMIC_NACK = 4, R_PMIC_CHIP = 5, R_PMIC_WRITE = 6 };

typedef struct {
    volatile ULONG *Sda, *Scl;
    ULONG Released;
} Q2Q_BUS;

static ULONG Pairs[2 * 32];
static ULONG PairCount;
static volatile ULONG *Pin[NPIN];

static VOID Put(ULONG id, ULONG value)
{
    if (PairCount < 32) { Pairs[PairCount * 2] = id; Pairs[PairCount * 2 + 1] = value; PairCount++; }
}

static VOID SleepMs(ULONG ms)
{
    LARGE_INTEGER t;
    t.QuadPart = -(LONGLONG)ms * 10000;
    KeDelayExecutionThread(KernelMode, FALSE, &t);
}

static ULONG Cfg(ULONG p) { return READ_REGISTER_ULONG((PULONG)Pin[p]); }
static ULONG Io(ULONG p) { return READ_REGISTER_ULONG((PULONG)(Pin[p] + 1)); }
static VOID SetCfg(ULONG p, ULONG v) { WRITE_REGISTER_ULONG((PULONG)Pin[p], v); }
static VOID Out(ULONG p, BOOLEAN high) { WRITE_REGISTER_ULONG((PULONG)(Pin[p] + 1), high ? IO_OUT : 0); }
static BOOLEAN In(ULONG p) { return (Io(p) & IO_IN) != 0; }

/* ---- I2C bit-bang on the main s2mpb02 bus (same code as q2qcovbb / q2qspen) ---- */
static VOID Line(const Q2Q_BUS *b, volatile ULONG *cfg, BOOLEAN high)
{
    if (high) {
        WRITE_REGISTER_ULONG((PULONG)cfg, b->Released);
    } else {
        WRITE_REGISTER_ULONG((PULONG)(cfg + 1), 0);
        WRITE_REGISTER_ULONG((PULONG)cfg, b->Released | CFG_OE);
    }
}

static BOOLEAN Get(volatile ULONG *cfg) { return (READ_REGISTER_ULONG((PULONG)(cfg + 1)) & IO_IN) != 0; }

static BOOLEAN SclHigh(const Q2Q_BUS *b)
{
    ULONG wait;
    Line(b, b->Scl, TRUE);
    for (wait = 0; wait < 1000 && !Get(b->Scl); wait++) KeStallExecutionProcessor(1);
    KeStallExecutionProcessor(5);
    return Get(b->Scl);
}

static VOID Start(const Q2Q_BUS *b)
{
    Line(b, b->Sda, TRUE); KeStallExecutionProcessor(5);
    SclHigh(b);
    Line(b, b->Sda, FALSE); KeStallExecutionProcessor(5);
    Line(b, b->Scl, FALSE); KeStallExecutionProcessor(5);
}

static VOID Stop(const Q2Q_BUS *b)
{
    Line(b, b->Sda, FALSE); KeStallExecutionProcessor(5);
    SclHigh(b);
    Line(b, b->Sda, TRUE); KeStallExecutionProcessor(5);
}

static BOOLEAN WriteByte(const Q2Q_BUS *b, UCHAR value)
{
    LONG bit;
    BOOLEAN ack;
    for (bit = 7; bit >= 0; bit--) {
        Line(b, b->Sda, ((value >> bit) & 1) != 0);
        KeStallExecutionProcessor(5);
        SclHigh(b);
        Line(b, b->Scl, FALSE);
    }
    Line(b, b->Sda, TRUE); KeStallExecutionProcessor(5);
    SclHigh(b);
    ack = !Get(b->Sda);
    Line(b, b->Scl, FALSE); KeStallExecutionProcessor(5);
    return ack;
}

static UCHAR ReadByte(const Q2Q_BUS *b, BOOLEAN ack)
{
    LONG bit;
    UCHAR value = 0;
    Line(b, b->Sda, TRUE);
    for (bit = 7; bit >= 0; bit--) {
        KeStallExecutionProcessor(5);
        SclHigh(b);
        value = (UCHAR)((value << 1) | (Get(b->Sda) ? 1 : 0));
        Line(b, b->Scl, FALSE);
    }
    Line(b, b->Sda, !ack); KeStallExecutionProcessor(5);
    SclHigh(b);
    Line(b, b->Scl, FALSE);
    Line(b, b->Sda, TRUE); KeStallExecutionProcessor(5);
    return value;
}

static BOOLEAN BusIdle(const Q2Q_BUS *b)
{
    ULONG clock;
    Line(b, b->Sda, TRUE);
    Line(b, b->Scl, TRUE);
    KeStallExecutionProcessor(20);
    for (clock = 0; clock < 9 && !Get(b->Sda); clock++) {
        Line(b, b->Scl, FALSE); KeStallExecutionProcessor(5);
        SclHigh(b);
    }
    Stop(b);
    return Get(b->Sda) && Get(b->Scl);
}

static BOOLEAN ReadReg(const Q2Q_BUS *b, UCHAR reg, UCHAR *value)
{
    Start(b);
    if (!WriteByte(b, (UCHAR)(SUB_PMIC << 1)) || !WriteByte(b, reg)) { Stop(b); return FALSE; }
    Start(b);
    if (!WriteByte(b, (UCHAR)((SUB_PMIC << 1) | 1))) { Stop(b); return FALSE; }
    *value = ReadByte(b, FALSE);
    Stop(b);
    return TRUE;
}

static BOOLEAN WriteReg(const Q2Q_BUS *b, UCHAR reg, UCHAR value)
{
    BOOLEAN ok;
    UCHAR v = 0;
    Start(b);
    ok = WriteByte(b, (UCHAR)(SUB_PMIC << 1)) && WriteByte(b, reg) && WriteByte(b, value);
    Stop(b);
    return ok && ReadReg(b, reg, &v) && v == value;
}

static ULONG Run(ULONG mode)
{
    UCHAR chip = 0, l16 = 0, v = 0;
    ULONG result = R_OK;
    Q2Q_BUS b;

    Put(0x10, Cfg(P_IRQ)); Put(0x11, Io(P_IRQ)); Put(0x12, Cfg(P_RST)); Put(0x13, Io(P_RST));
    Put(0x14, Cfg(P_SDA)); Put(0x15, Cfg(P_SCL));
    if (CFG_FUNC(Cfg(P_SDA)) != 0 || CFG_FUNC(Cfg(P_SCL)) != 0 || CFG_FUNC(Cfg(P_RST)) != 0 || CFG_FUNC(Cfg(P_IRQ)) != 0) return R_GATE;
    b.Sda = Pin[P_SDA]; b.Scl = Pin[P_SCL]; b.Released = 0;
    if (!BusIdle(&b)) return R_PMIC_STUCK;
    if (!ReadReg(&b, REG_ID, &chip) || !ReadReg(&b, REG_L16, &l16)) { result = R_PMIC_NACK; goto out; }
    Put(0x20, chip); Put(0x21, l16);
    if (chip != 0x90) { result = R_PMIC_CHIP; goto out; }
    if (mode) {
        Out(P_RST, FALSE); SetCfg(P_RST, CFG_OE);
        SetCfg(P_IRQ, (2u << 6) | PULL_DOWN);
        if ((l16 & ~LDO_EN) != L16_3V3 && !WriteReg(&b, REG_L16, L16_3V3)) { result = R_PMIC_WRITE; goto out; }
        if (!WriteReg(&b, REG_L16, LDO_EN | L16_3V3)) { result = R_PMIC_WRITE; goto out; }
        Line(&b, b.Sda, TRUE); Line(&b, b.Scl, TRUE);
        SleepMs(11);
        Out(P_RST, TRUE);
        SleepMs(5);
        Out(P_RST, FALSE); SleepMs(3); Out(P_RST, TRUE);
        SleepMs(50);
    } else {
        Out(P_RST, FALSE); SetCfg(P_RST, CFG_OE);
        SleepMs(11);
        if (l16 & LDO_EN) {
            if (!WriteReg(&b, REG_L16, (UCHAR)(l16 & ~LDO_EN))) { result = R_PMIC_WRITE; goto out; }
        }
    }
    if (ReadReg(&b, REG_L16, &v)) Put(0x22, v);
out:
    Line(&b, b.Sda, TRUE); Line(&b, b.Scl, TRUE);
    SetCfg(P_SDA, Cfg(P_SDA) & ~CFG_OE);
    SetCfg(P_SCL, Cfg(P_SCL) & ~CFG_OE);
    Put(0x30, Cfg(P_RST)); Put(0x31, Io(P_RST)); Put(0x32, Cfg(P_IRQ)); Put(0x33, Io(P_IRQ));
    return result;
}

DRIVER_INITIALIZE DriverEntry;
static DRIVER_UNLOAD Unload;

static VOID Unload(PDRIVER_OBJECT object)
{
    UNREFERENCED_PARAMETER(object);
}

static ULONG ReadMode(VOID)
{
    UNICODE_STRING name = RTL_CONSTANT_STRING(L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\Q2qFpPwr\\Parameters");
    UNICODE_STRING value = RTL_CONSTANT_STRING(L"Mode");
    OBJECT_ATTRIBUTES attributes;
    HANDLE key = NULL;
    ULONG mode = 0, got = 0;
    static UCHAR buf[sizeof(KEY_VALUE_PARTIAL_INFORMATION) + 8];
    InitializeObjectAttributes(&attributes, &name, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    if (NT_SUCCESS(ZwOpenKey(&key, KEY_QUERY_VALUE, &attributes))) {
        if (NT_SUCCESS(ZwQueryValueKey(key, &value, KeyValuePartialInformation, buf, sizeof(buf), &got))) {
            PKEY_VALUE_PARTIAL_INFORMATION p = (PKEY_VALUE_PARTIAL_INFORMATION)buf;
            if (p->Type == REG_DWORD && p->DataLength == 4) mode = *(ULONG *)p->Data;
        }
        ZwClose(key);
    }
    return mode;
}

NTSTATUS DriverEntry(PDRIVER_OBJECT object, PUNICODE_STRING path)
{
    UNICODE_STRING name = RTL_CONSTANT_STRING(L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\Q2qFpPwr\\Dump");
    UNICODE_STRING value = RTL_CONSTANT_STRING(L"Regs");
    OBJECT_ATTRIBUTES attributes;
    HANDLE key = NULL;
    ULONG i, result = R_MAP, disposition = 0, mode;
    NTSTATUS status;

    UNREFERENCED_PARAMETER(path);
    object->DriverUnload = Unload;
    PairCount = 0;
    mode = ReadMode();
    Put(0x02, mode);
    for (i = 0; i < NPIN; i++) {
        PHYSICAL_ADDRESS pa;
        pa.QuadPart = TLMM_PAGE(Pins[i]);
        Pin[i] = (volatile ULONG *)MmMapIoSpaceEx(pa, 8, PAGE_READWRITE | PAGE_NOCACHE);
        if (!Pin[i]) break;
    }
    if (i == NPIN) result = Run(mode);
    for (i = 0; i < NPIN; i++) {
        if (Pin[i]) MmUnmapIoSpace((PVOID)Pin[i], 8);
        Pin[i] = NULL;
    }
    Put(0x01, result);
    InitializeObjectAttributes(&attributes, &name, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    status = ZwCreateKey(&key, KEY_SET_VALUE, &attributes, 0, NULL, REG_OPTION_VOLATILE, &disposition);
    if (NT_SUCCESS(status)) {
        status = ZwSetValueKey(key, &value, 0, REG_BINARY, Pairs, PairCount * 8);
        ZwClose(key);
    }
    return status;
}
