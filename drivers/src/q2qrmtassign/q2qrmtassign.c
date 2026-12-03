/*
 * q2qrmtassign: gives the modem access to the rmtfs shared window, for the file-backed EFS trials (2026-11-24, test driver).
 *
 * Android's qcom,sharedmem-uio client 1 (rmtfs) is expected to share this memory with MSS through the SCM memory assign call; nothing in
 * qcremotefs does it. This driver makes that one call: source {HLOS}, destination {HLOS RW, MSS_MSA RW}, for exactly the window declared
 * in Q2QMRFS. It does nothing else, touches no partition and does not read the window. The assignment lasts until the next reset.
 *
 * Refuses to call if any part of the window is Windows RAM. Result in Services\Q2qRmtAssign\Parameters (volatile):
 *   Stage 1 = entered, 2 = refused (RAM overlap), 3 = no buffer, 4 = call returned; Ret0, Ret1 = SMC result; Busy = EBUSY retries.
 */
#include <ntddk.h>

#define WINDOW_BASE 0x89480000ULL
#define WINDOW_SIZE 0x00280000ULL
#define SCM_MEM_ASSIGN 0x42000C16ULL  /* SIP, SMC64, service 0x0C (MP), command 0x16 */
#define SCM_ARGINFO 0x1117ULL         /* 7 args: RO, VAL, RO, VAL, RO, VAL, VAL */
#define VMID_HLOS 3UL
#define VMID_MSS_MSA 15UL
#define PERM_RW 6UL
#define SCM_EBUSY ((UINT64)(INT64)-12)
#define MAX_BUSY 50
#define POOL_PAGE 0x1000

extern void Q2qSmc(UINT64 *regs);

DRIVER_INITIALIZE DriverEntry;
DRIVER_UNLOAD Q2qUnload;

static UINT64 regs[8];   /* static: DriverEntry runs once, and a local array would need the /GS cookie helpers */

/* 24 bytes: vmid, perm, 64-bit ctx, ctx_size, padding. A 16-byte version was rejected with -2 (invalid argument) in mdm4. */
typedef struct _VM_PERM { UINT32 Vmid, Perm; UINT64 Ctx; UINT32 CtxSize, Unused; } VM_PERM;
C_ASSERT(sizeof(VM_PERM) == 24);
typedef struct _MEM_INFO { UINT64 Base, Size; } MEM_INFO;

static void Publish(HANDLE key, PCWSTR name, UINT64 value)
{
    UNICODE_STRING text;
    if (!key) {
        return;
    }
    RtlInitUnicodeString(&text, name);
    (void)ZwSetValueKey(key, &text, 0, REG_QWORD, &value, sizeof(value));
}

static HANDLE OpenParameters(PUNICODE_STRING registry)
{
    OBJECT_ATTRIBUTES attributes;
    UNICODE_STRING name;
    HANDLE service = NULL, key = NULL;
    InitializeObjectAttributes(&attributes, registry, OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, NULL, NULL);
    if (!NT_SUCCESS(ZwOpenKey(&service, KEY_CREATE_SUB_KEY, &attributes))) {
        return NULL;
    }
    RtlInitUnicodeString(&name, L"Parameters");
    InitializeObjectAttributes(&attributes, &name, OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, service, NULL);
    if (!NT_SUCCESS(ZwCreateKey(&key, KEY_SET_VALUE, &attributes, 0, NULL, REG_OPTION_VOLATILE, NULL))) {
        key = NULL;
    }
    ZwClose(service);
    return key;
}

static BOOLEAN WindowIsRam(void)
{
    PPHYSICAL_MEMORY_RANGE ranges = MmGetPhysicalMemoryRanges();
    BOOLEAN overlap = TRUE;   /* an unreadable map counts as an overlap */
    ULONG i;
    if (!ranges) {
        return TRUE;
    }
    overlap = FALSE;
    for (i = 0; ranges[i].BaseAddress.QuadPart || ranges[i].NumberOfBytes.QuadPart; i++) {
        UINT64 start = (UINT64)ranges[i].BaseAddress.QuadPart;
        UINT64 end = start + (UINT64)ranges[i].NumberOfBytes.QuadPart;
        if (start < WINDOW_BASE + WINDOW_SIZE && end > WINDOW_BASE) {
            overlap = TRUE;
        }
    }
    ExFreePool(ranges);
    return overlap;
}

void Q2qUnload(PDRIVER_OBJECT driver)
{
    UNREFERENCED_PARAMETER(driver);
}

NTSTATUS DriverEntry(PDRIVER_OBJECT driver, PUNICODE_STRING registry)
{
    PHYSICAL_ADDRESS low, high, boundary, physical;
    LARGE_INTEGER delay;
    KAFFINITY previous;
    HANDLE key = OpenParameters(registry);
    UINT64 *extra;
    UINT8 *page;
    UINT32 *source;
    VM_PERM *dest;
    MEM_INFO *info;
    ULONG busy = 0;

    driver->DriverUnload = Q2qUnload;
    Publish(key, L"Stage", 1);
    if (WindowIsRam()) {
        Publish(key, L"Stage", 2);
        goto done;
    }
    low.QuadPart = 0;
    high.QuadPart = 0xFFFFFFFFLL;
    boundary.QuadPart = 0;
    page = (UINT8 *)MmAllocateContiguousMemorySpecifyCache(POOL_PAGE, low, high, boundary, MmNonCached);
    if (!page) {
        Publish(key, L"Stage", 3);
        goto done;
    }
    RtlZeroMemory(page, POOL_PAGE);
    physical = MmGetPhysicalAddress(page);
    source = (UINT32 *)page;
    dest = (VM_PERM *)(page + 0x40);
    info = (MEM_INFO *)(page + 0x80);
    extra = (UINT64 *)(page + 0xC0);
    source[0] = VMID_HLOS;
    dest[0].Vmid = VMID_HLOS;
    dest[0].Perm = PERM_RW;
    dest[1].Vmid = VMID_MSS_MSA;
    dest[1].Perm = PERM_RW;
    info->Base = WINDOW_BASE;
    info->Size = WINDOW_SIZE;
    extra[0] = sizeof(UINT32);
    extra[1] = (UINT64)physical.QuadPart + 0x40;
    extra[2] = 2 * sizeof(VM_PERM);
    extra[3] = 0;
    KeMemoryBarrier();

    previous = KeSetSystemAffinityThreadEx((KAFFINITY)1);
    for (;;) {
        RtlZeroMemory(regs, sizeof(regs));
        regs[0] = SCM_MEM_ASSIGN;
        regs[1] = SCM_ARGINFO;
        regs[2] = (UINT64)physical.QuadPart + 0x80;
        regs[3] = sizeof(MEM_INFO);
        regs[4] = (UINT64)physical.QuadPart;
        regs[5] = (UINT64)physical.QuadPart + 0xC0;
        Q2qSmc(regs);
        if (regs[0] != SCM_EBUSY || busy >= MAX_BUSY) {
            break;
        }
        busy++;
        delay.QuadPart = -10LL * 1000 * 20;
        (void)KeDelayExecutionThread(KernelMode, FALSE, &delay);
    }
    KeRevertToUserAffinityThreadEx(previous);
    Publish(key, L"Ret0", regs[0]);
    Publish(key, L"Ret1", regs[1]);
    Publish(key, L"Busy", busy);
    Publish(key, L"Stage", 4);
    MmFreeContiguousMemorySpecifyCache(page, POOL_PAGE, MmNonCached);
done:
    if (key) {
        ZwClose(key);
    }
    return STATUS_SUCCESS;
}
