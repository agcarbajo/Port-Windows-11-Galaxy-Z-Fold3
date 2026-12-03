/* SPDX-License-Identifier: GPL-2.0-only
 * q2qsubl9 (2026-11-26, sensors sns14): one-shot driver that turns on the SSC "subsensor_vdd" rail = LDO9 of the s2mpb02 sub PMIC.
 * Evidence: DT firmware/dt/q2q-bitj-merged.dts qcom,ssc@5c00000: qcom,active-reg-names "subsensor_vdd" + "sensor_vdd",
 * subsensor_vdd-supply = <0x63a> = s2mpb02_pmic@59 (mfd-cell s2mpb02-sub-reg, under i2c@52 = i2c-gpio gpio76 SDA / gpio77 SCL)
 * regulator s2mpb02-ldo9 "s2mpb02_sub-l9", 1.8 V min = max, not always-on: Android's PIL turns it on with the SLPI. Windows has
 * no s2mpb02 driver. sns13: with the other active reg (pm8350c L2) voted on by the PEP the SLPI still dies (SNS_SEE_P_0 exceeded
 * processing time).
 * Code: the bus-B primitives of src/q2qcovbb (bit-banged gpio76/77 with the external pull-ups, the same pads, checks and register
 * map as Q2qCoverTouchPowerDxe / q2q_stm_fold: chip 0x1D == 0x90; LDOn CTRL = 0x1E + n - 1, bit 7 = enable, low bits = voltage,
 * 0x30 = 1.8 V). Writes exactly one register: L9 CTRL 0x26 = (value | 0x80), only if the value read is exactly 0x30; reads it back.
 * The rail is LEFT ON (that is the point); the pad configurations of gpio76/77 are restored. Result pairs (id, value) in the
 * VOLATILE key Services\Q2qSubL9\Dump "Regs". The driver only runs when a trial hook starts it.
 */
#include <ntddk.h>

#define TLMM_PAGE(pin)   (0x0F100000u + 0x1000u * (pin))
#define CFG_OE           0x200u
#define IO_IN            1u
#define PIN_B_SDA        76
#define PIN_B_SCL        77
#define HALF_US          5
#define SUB_PMIC         0x59
#define REG_ID           0x1D
#define REG_L9           0x26
#define LDO_EN           0x80

enum { R_OK = 0, R_MAP = 1, R_GATE = 2, R_PMIC_STUCK = 3, R_PMIC_NACK = 4, R_PMIC_CHIP = 5, R_PMIC_VOLT = 6, R_PMIC_READBACK = 7,
       R_ALREADY_ON = 8 };

typedef struct {
    volatile ULONG *Sda, *Scl;   /* CFG register of each pad; IO register is the next word */
    ULONG Released;              /* CFG while released (input); OE added to drive low */
} Q2Q_BUS;

static ULONG Pairs[2 * 64];
static ULONG PairCount;

static VOID Put(ULONG id, ULONG value)
{
    if (PairCount < 64) {
        Pairs[PairCount * 2] = id;
        Pairs[PairCount * 2 + 1] = value;
        PairCount++;
    }
}

static VOID SleepMs(ULONG ms)
{
    LARGE_INTEGER t;
    t.QuadPart = -(LONGLONG)ms * 10000;
    KeDelayExecutionThread(KernelMode, FALSE, &t);
}

static VOID Line(const Q2Q_BUS *b, volatile ULONG *cfg, BOOLEAN high)
{
    if (high) {
        WRITE_REGISTER_ULONG((PULONG)cfg, b->Released);
    } else {
        WRITE_REGISTER_ULONG((PULONG)(cfg + 1), 0);
        WRITE_REGISTER_ULONG((PULONG)cfg, b->Released | CFG_OE);
    }
}

static BOOLEAN Get(volatile ULONG *cfg)
{
    return (READ_REGISTER_ULONG((PULONG)(cfg + 1)) & IO_IN) != 0;
}

static BOOLEAN SclHigh(const Q2Q_BUS *b)
{
    ULONG wait;
    Line(b, b->Scl, TRUE);
    for (wait = 0; wait < 1000 && !Get(b->Scl); wait++) KeStallExecutionProcessor(1);
    KeStallExecutionProcessor(HALF_US);
    return Get(b->Scl);
}

static VOID Start(const Q2Q_BUS *b)
{
    Line(b, b->Sda, TRUE);
    KeStallExecutionProcessor(HALF_US);
    SclHigh(b);
    Line(b, b->Sda, FALSE);
    KeStallExecutionProcessor(HALF_US);
    Line(b, b->Scl, FALSE);
    KeStallExecutionProcessor(HALF_US);
}

static VOID Stop(const Q2Q_BUS *b)
{
    Line(b, b->Sda, FALSE);
    KeStallExecutionProcessor(HALF_US);
    SclHigh(b);
    Line(b, b->Sda, TRUE);
    KeStallExecutionProcessor(HALF_US);
}

static BOOLEAN WriteByte(const Q2Q_BUS *b, UCHAR value)
{
    LONG bit;
    BOOLEAN ack;
    for (bit = 7; bit >= 0; bit--) {
        Line(b, b->Sda, ((value >> bit) & 1) != 0);
        KeStallExecutionProcessor(HALF_US);
        SclHigh(b);
        Line(b, b->Scl, FALSE);
    }
    Line(b, b->Sda, TRUE);
    KeStallExecutionProcessor(HALF_US);
    SclHigh(b);
    ack = !Get(b->Sda);
    Line(b, b->Scl, FALSE);
    KeStallExecutionProcessor(HALF_US);
    return ack;
}

static UCHAR ReadByte(const Q2Q_BUS *b, BOOLEAN ack)
{
    LONG bit;
    UCHAR value = 0;
    Line(b, b->Sda, TRUE);
    for (bit = 7; bit >= 0; bit--) {
        KeStallExecutionProcessor(HALF_US);
        SclHigh(b);
        value = (UCHAR)((value << 1) | (Get(b->Sda) ? 1 : 0));
        Line(b, b->Scl, FALSE);
    }
    Line(b, b->Sda, !ack);
    KeStallExecutionProcessor(HALF_US);
    SclHigh(b);
    Line(b, b->Scl, FALSE);
    Line(b, b->Sda, TRUE);
    KeStallExecutionProcessor(HALF_US);
    return value;
}

static BOOLEAN BusIdle(const Q2Q_BUS *b)
{
    ULONG clock;
    Line(b, b->Sda, TRUE);
    Line(b, b->Scl, TRUE);
    KeStallExecutionProcessor(HALF_US * 4);
    for (clock = 0; clock < 9 && !Get(b->Sda); clock++) {
        Line(b, b->Scl, FALSE);
        KeStallExecutionProcessor(HALF_US);
        SclHigh(b);
    }
    Stop(b);
    return Get(b->Sda) && Get(b->Scl);
}

static BOOLEAN ReadReg(const Q2Q_BUS *b, UCHAR addr, UCHAR reg, UCHAR *value)
{
    Start(b);
    if (!WriteByte(b, (UCHAR)(addr << 1)) || !WriteByte(b, reg)) { Stop(b); return FALSE; }
    Start(b);
    if (!WriteByte(b, (UCHAR)((addr << 1) | 1))) { Stop(b); return FALSE; }
    *value = ReadByte(b, FALSE);
    Stop(b);
    return TRUE;
}

static BOOLEAN WriteReg(const Q2Q_BUS *b, UCHAR addr, UCHAR reg, UCHAR value)
{
    BOOLEAN ok;
    Start(b);
    ok = WriteByte(b, (UCHAR)(addr << 1)) && WriteByte(b, reg) && WriteByte(b, value);
    Stop(b);
    return ok;
}


static ULONG Run(volatile ULONG *pin[2])
{
    ULONG cfg[2], i, result;
    UCHAR chip = 0, l9 = 0, v = 0;
    Q2Q_BUS b;

    for (i = 0; i < 2; i++) {
        cfg[i] = READ_REGISTER_ULONG((PULONG)pin[i]);
        Put(0x10 + i, cfg[i]);
    }
    /* gate: the PMIC bus pads are plain GPIOs (function 0) */
    if (((cfg[0] >> 2) & 0xF) != 0 || ((cfg[1] >> 2) & 0xF) != 0) return R_GATE;
    b.Sda = pin[0]; b.Scl = pin[1]; b.Released = 0;   /* as Q2qCoverTouchPowerDxe: external pull-ups */

    if (!BusIdle(&b)) { result = R_PMIC_STUCK; goto restore; }
    if (!ReadReg(&b, SUB_PMIC, REG_ID, &chip) || !ReadReg(&b, SUB_PMIC, REG_L9, &l9)) { result = R_PMIC_NACK; goto restore; }
    Put(0x20, chip); Put(0x21, l9);
    if (chip != 0x90) { result = R_PMIC_CHIP; goto restore; }
    if (l9 == (0x30 | LDO_EN)) { result = R_ALREADY_ON; goto restore; }
    if (l9 != 0x30) { result = R_PMIC_VOLT; goto restore; }
    if (!WriteReg(&b, SUB_PMIC, REG_L9, (UCHAR)(l9 | LDO_EN))) { result = R_PMIC_NACK; goto restore; }
    SleepMs(2);
    if (!ReadReg(&b, SUB_PMIC, REG_L9, &v)) { result = R_PMIC_NACK; goto restore; }
    Put(0x22, v);
    result = (v == (l9 | LDO_EN)) ? R_OK : R_PMIC_READBACK;

restore:
    Line(&b, b.Sda, TRUE);
    Line(&b, b.Scl, TRUE);
    WRITE_REGISTER_ULONG((PULONG)pin[0], cfg[0] & ~CFG_OE);
    WRITE_REGISTER_ULONG((PULONG)pin[1], cfg[1] & ~CFG_OE);
    for (i = 0; i < 2; i++) Put(0x50 + i, READ_REGISTER_ULONG((PULONG)pin[i]));
    return result;
}

DRIVER_INITIALIZE DriverEntry;
static DRIVER_UNLOAD Unload;

static VOID Unload(PDRIVER_OBJECT object)
{
    UNREFERENCED_PARAMETER(object);
}

NTSTATUS DriverEntry(PDRIVER_OBJECT object, PUNICODE_STRING path)
{
    static const ULONG Pins[2] = { PIN_B_SDA, PIN_B_SCL };
    UNICODE_STRING name = RTL_CONSTANT_STRING(L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\Q2qSubL9\\Dump");
    UNICODE_STRING value = RTL_CONSTANT_STRING(L"Regs");
    UNICODE_STRING count_name = RTL_CONSTANT_STRING(L"Count");
    OBJECT_ATTRIBUTES attributes;
    volatile ULONG *pin[2] = {NULL, NULL};
    HANDLE key = NULL;
    ULONG i, result = R_MAP, disposition = 0;
    NTSTATUS status;

    UNREFERENCED_PARAMETER(path);
    object->DriverUnload = Unload;
    PairCount = 0;
    for (i = 0; i < 2; i++) {
        PHYSICAL_ADDRESS pa;
        pa.QuadPart = TLMM_PAGE(Pins[i]);
        pin[i] = (volatile ULONG *)MmMapIoSpaceEx(pa, 8, PAGE_READWRITE | PAGE_NOCACHE);
        if (!pin[i]) break;
    }
    if (i == 2) result = Run(pin);
    for (i = 0; i < 2; i++) {
        if (pin[i]) MmUnmapIoSpace((PVOID)pin[i], 8);
    }
    Put(0x01, result);
    InitializeObjectAttributes(&attributes, &name, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    status = ZwCreateKey(&key, KEY_SET_VALUE, &attributes, 0, NULL, REG_OPTION_VOLATILE, &disposition);
    if (NT_SUCCESS(status)) {
        status = ZwSetValueKey(key, &value, 0, REG_BINARY, Pairs, PairCount * 8);
        ZwSetValueKey(key, &count_name, 0, REG_DWORD, &PairCount, sizeof(PairCount));
        ZwClose(key);
    }
    return status;
}
