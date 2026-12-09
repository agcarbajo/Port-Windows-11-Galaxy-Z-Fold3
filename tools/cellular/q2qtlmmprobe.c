/* SPDX-License-Identifier: GPL-2.0-only
 * q2qtlmmprobe (2026-12-09, eSIM): READ-ONLY snapshot of the TLMM config/IO words of the NXP NFC/eSE/eUICC combo lines,
 * to see under Windows, at run time, the state that the UEFI Q2qL13cVenDxe set (VEN high) and whether anything changed it later.
 * TLMM layout as Q2qCoverTouchPowerDxe / the cover touch driver: CFG = 0x0F100000 + 0x1000 * pin, IO = CFG + 4.
 *   gpio62 = pn547 VEN, gpio63 = clk_req, gpio87 = NFC irq, gpio201 = firm (DT i2c@884000 pn547@2b).
 * Same model as the GPI register probe (MmMapIoSpaceEx read-only uncached, pairs in the VOLATILE key Services\Q2qTlmmProbe\Dump
 * "Regs"). No register is written.
 */
#include <ntddk.h>

typedef struct { ULONG Base, Length; } Q2Q_BLOCK;
static const Q2Q_BLOCK Blocks[] = {
    {0x0f13e000, 0x8},   /* gpio62  VEN:     CFG, IO */
    {0x0f13f000, 0x8},   /* gpio63  clk_req: CFG, IO */
    {0x0f157000, 0x8},   /* gpio87  irq:     CFG, IO */
    {0x0f1c9000, 0x8},   /* gpio201 firm:    CFG, IO */
};

DRIVER_INITIALIZE DriverEntry;
static DRIVER_UNLOAD unload;

static VOID unload(PDRIVER_OBJECT object)
{
    UNREFERENCED_PARAMETER(object);
}

NTSTATUS DriverEntry(PDRIVER_OBJECT object, PUNICODE_STRING path)
{
    UNICODE_STRING name = RTL_CONSTANT_STRING(L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\Q2qTlmmProbe\\Dump");
    UNICODE_STRING value = RTL_CONSTANT_STRING(L"Regs");
    UNICODE_STRING count_name = RTL_CONSTANT_STRING(L"Count");
    OBJECT_ATTRIBUTES attributes;
    HANDLE key = NULL;
    ULONG total = 0, at = 0, i, w, disposition = 0;
    ULONG *pairs;
    NTSTATUS status;
    UNREFERENCED_PARAMETER(path);
    object->DriverUnload = unload;
    for (i = 0; i < ARRAYSIZE(Blocks); i++) total += Blocks[i].Length / 4;
    pairs = (ULONG *)ExAllocatePool2(POOL_FLAG_PAGED, (SIZE_T)total * 8, 'ptQ2');
    if (!pairs) return STATUS_INSUFFICIENT_RESOURCES;
    for (i = 0; i < ARRAYSIZE(Blocks); i++) {
        PHYSICAL_ADDRESS pa;
        volatile ULONG *va;
        pa.QuadPart = Blocks[i].Base;
        va = (volatile ULONG *)MmMapIoSpaceEx(pa, Blocks[i].Length, PAGE_READONLY | PAGE_NOCACHE);
        for (w = 0; w < Blocks[i].Length / 4; w++) {
            pairs[at * 2] = Blocks[i].Base + w * 4;
            pairs[at * 2 + 1] = va ? READ_REGISTER_ULONG((PULONG)(va + w)) : 0xDEADDEADu;
            at++;
        }
        if (va) MmUnmapIoSpace((PVOID)va, Blocks[i].Length);
    }
    InitializeObjectAttributes(&attributes, &name, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    status = ZwCreateKey(&key, KEY_SET_VALUE, &attributes, 0, NULL, REG_OPTION_VOLATILE, &disposition);
    if (NT_SUCCESS(status)) {
        status = ZwSetValueKey(key, &value, 0, REG_BINARY, pairs, at * 8);
        ZwSetValueKey(key, &count_name, 0, REG_DWORD, &at, sizeof(at));
        ZwClose(key);
    }
    ExFreePoolWithTag(pairs, 'ptQ2');
    return status;
}
