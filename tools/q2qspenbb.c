/* SPDX-License-Identifier: GPL-2.0-only
 * q2qspenbb (2026-12-06, S Pen front): one-shot diagnostic (read-only on the digitizer) of the Wacom W90xx digitizer (wacom,w90xx at 0x56 on
 * i2c@a88000 = QUP1 SE2 of the live DT), WITHOUT the GENI SE / GSI: its pads gpio44 SDA / gpio45 SCL driven as open-drain
 * GPIOs with the pad pull-up (the DT pinctrl of qupv3_se10_i2c_active is qup10 + bias-pull-up), as q2qcovbb proved for the
 * cover touch. Protocol facts from the Samsung kernel (drivers/input/wacom/wacom_i2c.c, wacom_dev.h, wacom_reg.h, GPL-2.0):
 * the query is a plain 32-byte read (16 coordinate bytes + 16 query bytes, query header 0x0F; X/Y max, pressure max,
 * FW version, MPU/BL version, tilt and height); the IRQ line is gpio50 (input, no bias, active low), FWE is gpio47.
 *   1. Records CFG/IO of gpio44/45/47/50/76/77.
 *   2. Bus B (v4: gpio78 SDA / gpio79 SCL = i2c-gpio i2c@51 of the DT, the MAIN s2mpb02 at 0x59 whose ldo11 (phandle 0x61c)
 *      is wacom_avdd; v1-v3 used gpio76/77 = i2c@52, the SUB s2mpb02 (cover touch rails), whose LDO11 'sub-l11' has no
 *      consumer: pn2/pn3 toggled that unused rail by mistake, restored each time), external pull-ups: chip id (0x1D == 0x90) and the control
 *      register of LDO11 (0x28, wacom_avdd, DT 3.3 V regulator-boot-on). v2 (pn2, 2026-12-06): pn1 found LDO11 OFF under
 *      Windows (0x58 = disabled, 2.8 V) and no ACK from 0x56. If it is off: vsel 0x6C (600 mV + 108 x 25 mV = 3.3 V, the DT
 *      value; s2mpb02-regulator.c LDO_MIN1/STEP2, VSEL mask 0x7F), then BIT7 enable, readback, 200 ms (the kernel's power-on
 *      delay); at the end the register is written back to its original value (rail off again).
 *      v3 (pn3): pn2 had the rail on (readback 0xEC) and still no ACK. Adds a pad self-test (SDA/SCL driven low read back 0),
 *      ACK polling of 0x56 for up to ~2 s, and ONE address-only scan of 0x08..0x77 (no data byte) to see who answers.
 *   3. Bus S: ACK of 0x56 (up to 10 tries), then ONE plain 32-byte read (the query); if the IRQ line is asserted afterwards,
 *      ONE 17-byte event read as the kernel's resume path does. No command byte is sent; FWE is not touched; no firmware path.
 *   4. Always restores the pad configurations it changed.
 * Result pairs (id, value) in the VOLATILE key Services\Q2qSpenBb\Dump "Regs" (q2qcovbb model). Only a trial hook starts it.
 */
#include <ntddk.h>

#define TLMM_PAGE(pin)   (0x0F100000u + 0x1000u * (pin))
#define CFG_OE           0x200u
#define IO_IN            1u
#define HALF_US          5
#define SUB_PMIC         0x59
#define WACOM            0x56
#define REG_ID           0x1D
#define REG_L11          0x28
#define LDO_EN           0x80
#define L11_3V3          0x6C
#define QUERY_SIZE       32
#define QUERY_POS        16
#define EVENT_SIZE       17
#define NPIN             6

enum { P_SDA, P_SCL, P_FWE, P_IRQ, P_B_SDA, P_B_SCL };
enum { R_OK = 0, R_MAP = 1, R_GATE = 2, R_PMIC_STUCK = 3, R_PMIC_NACK = 4, R_PMIC_CHIP = 5, R_STUCK = 6, R_NOACK = 7,
       R_READ = 8, R_HEADER = 9 };

typedef struct {
    volatile ULONG *Sda, *Scl;
    ULONG Released;
} Q2Q_BUS;

static ULONG Pairs[2 * 96];
static UCHAR query[QUERY_SIZE], event[20];   /* static: no stack buffers (no GS cookie helpers in this link) */
static ULONG PairCount;

static VOID Put(ULONG id, ULONG value)
{
    if (PairCount < 96) {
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

/* Plain read of count bytes (no register byte), as i2c_master_recv. */
static BOOLEAN Recv(const Q2Q_BUS *b, UCHAR addr, UCHAR *data, ULONG count)
{
    ULONG i;
    Start(b);
    if (!WriteByte(b, (UCHAR)((addr << 1) | 1))) { Stop(b); return FALSE; }
    for (i = 0; i < count; i++) data[i] = ReadByte(b, i + 1 < count);
    Stop(b);
    return TRUE;
}

static VOID PutBytes(ULONG id, const UCHAR *data, ULONG count)
{
    ULONG i;
    for (i = 0; i < count; i += 4)
        Put(id + i / 4, (ULONG)data[i] | ((ULONG)data[i + 1] << 8) | ((ULONG)data[i + 2] << 16) | ((ULONG)data[i + 3] << 24));
}

static ULONG Run(volatile ULONG *pin[NPIN])
{
    ULONG cfg[NPIN], i, tries, low = 0, result;
    UCHAR chip = 0, l11 = 0;
    BOOLEAN setL11 = FALSE;
    BOOLEAN acked = FALSE;
    Q2Q_BUS s, b;

    for (i = 0; i < NPIN; i++) {
        cfg[i] = READ_REGISTER_ULONG((PULONG)pin[i]);
        Put(0x10 + i, cfg[i]);
        Put(0x18 + i, READ_REGISTER_ULONG((PULONG)(pin[i] + 1)));
    }
    /* gate: digitizer pads are GPIO or qup10 (function 1) and not driven; IRQ/FWE are not outputs we would fight;
     * PMIC bus pads are plain GPIOs as in q2qcovbb */
    if (((cfg[P_SDA] >> 2) & 0xF) > 1 || ((cfg[P_SCL] >> 2) & 0xF) > 1 || (cfg[P_SDA] & CFG_OE) || (cfg[P_SCL] & CFG_OE) ||
        ((cfg[P_B_SDA] >> 2) & 0xF) != 0 || ((cfg[P_B_SCL] >> 2) & 0xF) != 0)
        return R_GATE;

    s.Sda = pin[P_SDA]; s.Scl = pin[P_SCL]; s.Released = 3;   /* pull-up, function 0, input */
    b.Sda = pin[P_B_SDA]; b.Scl = pin[P_B_SCL]; b.Released = 0;

    /* sub PMIC: read only */
    if (!BusIdle(&b)) { result = R_PMIC_STUCK; goto restore; }
    if (!ReadReg(&b, SUB_PMIC, REG_ID, &chip) || !ReadReg(&b, SUB_PMIC, REG_L11, &l11)) { result = R_PMIC_NACK; goto restore; }
    Put(0x20, chip); Put(0x21, l11);
    if (chip != 0x90) { result = R_PMIC_CHIP; goto restore; }
    if (!(l11 & LDO_EN)) {
        UCHAR v = 0;
        setL11 = TRUE;
        if (!WriteReg(&b, SUB_PMIC, REG_L11, L11_3V3) || !WriteReg(&b, SUB_PMIC, REG_L11, LDO_EN | L11_3V3) ||
            !ReadReg(&b, SUB_PMIC, REG_L11, &v) || v != (LDO_EN | L11_3V3)) { Put(0x25, v); result = R_PMIC_NACK; goto restore; }
        Put(0x25, v);
        SleepMs(200);
    }

    Put(0x22, Get(pin[P_IRQ]));
    /* pad self-test: each line driven low must read 0, released must read 1 */
    Line(&s, pin[P_SDA], FALSE); KeStallExecutionProcessor(20); Put(0x32, Get(pin[P_SDA]));
    Line(&s, pin[P_SDA], TRUE); KeStallExecutionProcessor(20); Put(0x33, Get(pin[P_SDA]));
    Line(&s, pin[P_SCL], FALSE); KeStallExecutionProcessor(20); Put(0x34, Get(pin[P_SCL]));
    Line(&s, pin[P_SCL], TRUE); KeStallExecutionProcessor(20); Put(0x35, Get(pin[P_SCL]));
    if (!BusIdle(&s)) { result = R_STUCK; goto restore; }
    for (tries = 0; tries < 100 && !acked; tries++) {
        Start(&s);
        acked = WriteByte(&s, (UCHAR)(WACOM << 1));
        Stop(&s);
        if (!acked) SleepMs(20);
    }
    Put(0x30, tries); Put(0x31, acked);
    {   /* one address-only scan: bit n of 0x36..0x39 = address 32*k + n answered */
        ULONG a, map[4] = {0, 0, 0, 0};
        for (a = 0x08; a < 0x78; a++) {
            BOOLEAN ok;
            Start(&s); ok = WriteByte(&s, (UCHAR)(a << 1)); Stop(&s);
            if (ok) map[a / 32] |= 1u << (a % 32);
        }
        for (a = 0; a < 4; a++) Put(0x36 + a, map[a]);
    }
    if (!acked) { result = R_NOACK; goto restore; }
    if (!Recv(&s, WACOM, query, QUERY_SIZE)) { result = R_READ; goto restore; }
    PutBytes(0x40, query, QUERY_SIZE);
    result = query[QUERY_POS] == 0x0F ? R_OK : R_HEADER;
    if (result == R_OK) {
        Put(0x50, ((ULONG)query[QUERY_POS + 1] << 8) | query[QUERY_POS + 2]);     /* max x */
        Put(0x51, ((ULONG)query[QUERY_POS + 3] << 8) | query[QUERY_POS + 4]);     /* max y */
        Put(0x52, ((ULONG)query[QUERY_POS + 5] << 8) | query[QUERY_POS + 6]);     /* max pressure */
        Put(0x53, ((ULONG)query[QUERY_POS + 9] << 24) | ((ULONG)query[QUERY_POS + 13] << 16) |
                  ((ULONG)query[QUERY_POS + 7] << 8) | query[QUERY_POS + 8]);      /* mpu, height, fw1, fw2 */
        Put(0x54, ((ULONG)query[QUERY_POS + 10] << 16) | ((ULONG)query[QUERY_POS + 11] << 8) | query[QUERY_POS + 12]);
    }
    Put(0x23, Get(pin[P_IRQ]));
    if (!Get(pin[P_IRQ])) {
        if (Recv(&s, WACOM, event, EVENT_SIZE)) PutBytes(0x60, event, 20);
        else Put(0x5F, 1);
    }
    /* IRQ line over 2 s, 10 ms steps, without any bus traffic */
    for (i = 0; i < 200; i++) {
        if (!Get(pin[P_IRQ])) low++;
        SleepMs(10);
    }
    Put(0x24, low);

restore:
    if (setL11) { UCHAR v = 0; Put(0x26, WriteReg(&b, SUB_PMIC, REG_L11, l11)); if (ReadReg(&b, SUB_PMIC, REG_L11, &v)) Put(0x27, v); }
    Line(&s, pin[P_SDA], TRUE);
    Line(&s, pin[P_SCL], TRUE);
    WRITE_REGISTER_ULONG((PULONG)pin[P_SDA], cfg[P_SDA]);
    WRITE_REGISTER_ULONG((PULONG)pin[P_SCL], cfg[P_SCL]);
    Line(&b, b.Sda, TRUE);
    Line(&b, b.Scl, TRUE);
    WRITE_REGISTER_ULONG((PULONG)pin[P_B_SDA], cfg[P_B_SDA] & ~CFG_OE);
    WRITE_REGISTER_ULONG((PULONG)pin[P_B_SCL], cfg[P_B_SCL] & ~CFG_OE);
    for (i = 0; i < NPIN; i++) Put(0x70 + i, READ_REGISTER_ULONG((PULONG)pin[i]));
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
    static const ULONG Pins[NPIN] = { 44, 45, 47, 50, 78, 79 };
    UNICODE_STRING name = RTL_CONSTANT_STRING(L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\Q2qSpenBb\\Dump");
    UNICODE_STRING value = RTL_CONSTANT_STRING(L"Regs");
    UNICODE_STRING count_name = RTL_CONSTANT_STRING(L"Count");
    OBJECT_ATTRIBUTES attributes;
    volatile ULONG *pin[NPIN] = {NULL, NULL, NULL, NULL, NULL, NULL};
    HANDLE key = NULL;
    ULONG i, result = R_MAP, disposition = 0;
    NTSTATUS status;

    UNREFERENCED_PARAMETER(path);
    object->DriverUnload = Unload;
    PairCount = 0;
    for (i = 0; i < NPIN; i++) {
        PHYSICAL_ADDRESS pa;
        pa.QuadPart = TLMM_PAGE(Pins[i]);
        pin[i] = (volatile ULONG *)MmMapIoSpaceEx(pa, 8, PAGE_READWRITE | PAGE_NOCACHE);
        if (!pin[i]) break;
    }
    if (i == NPIN) result = Run(pin);
    for (i = 0; i < NPIN; i++) {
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
