#include "vhidmini.h"

#ifdef Q2Q_STM_PANEL_GATE
/* q2q 2026-11-22: ignore input while this panel is off (fold / case state of the display miniport), see q2q_stm_gate.h.
 * One device per driver image. Every failure path leaves the gate open. */
#include "q2q_stm_gate.h"
static PCALLBACK_OBJECT Q2qGateObject;
static PVOID Q2qGateRegistration;
static volatile LONG64 Q2qGateWord;
static BOOLEAN Q2qGateDisabled, Q2qGateApplied;
static volatile LONG Q2qGateNotifies;
static ULONG Q2qGateChanges;
static CALLBACK_FUNCTION Q2qGateCallback;

static VOID Q2qGateCallback(PVOID context, PVOID argument1, PVOID argument2)
{
    UNREFERENCED_PARAMETER(context);
    UNREFERENCED_PARAMETER(argument2);
    InterlockedExchange64(&Q2qGateWord, (LONG64)Q2qGatePack(KeQueryInterruptTime(), (unsigned int)(ULONG_PTR)argument1));
    InterlockedIncrement(&Q2qGateNotifies);
}

static VOID Q2qGateOpen(VOID)
{
    UNICODE_STRING name = RTL_CONSTANT_STRING(L"\\Callback\\Q2qTouchGate");
    OBJECT_ATTRIBUTES attributes;
    if (Q2qGateRegistration || Q2qGateDisabled)
        return;
    InterlockedExchange64(&Q2qGateWord, 0);
    InitializeObjectAttributes(&attributes, &name, OBJ_CASE_INSENSITIVE | OBJ_PERMANENT, NULL, NULL);
    if (!NT_SUCCESS(ExCreateCallback(&Q2qGateObject, &attributes, TRUE, TRUE))) {
        Q2qGateObject = NULL;
        return;
    }
    Q2qGateRegistration = ExRegisterCallback(Q2qGateObject, Q2qGateCallback, NULL);
    if (!Q2qGateRegistration) {
        ObDereferenceObject(Q2qGateObject);
        Q2qGateObject = NULL;
    }
}

static VOID Q2qGateClose(VOID)
{
    if (Q2qGateRegistration) {
        ExUnregisterCallback(Q2qGateRegistration);
        Q2qGateRegistration = NULL;
    }
    if (Q2qGateObject) {
        ObDereferenceObject(Q2qGateObject);
        Q2qGateObject = NULL;
    }
    InterlockedExchange64(&Q2qGateWord, 0);
    Q2qGateApplied = FALSE;
}

/* poll thread, PASSIVE: on the transition to muted the contacts in progress are released, so no finger stays down */
static BOOLEAN Q2qGateUpdate(PDEVICE_CONTEXT device)
{
    BOOLEAN muted = !Q2qGateDisabled && Q2qGateIsMuted((unsigned long long)InterlockedCompareExchange64(&Q2qGateWord, 0, 0),
                                                        KeQueryInterruptTime(), Q2Q_STM_GATE_BIT);
    if (muted != Q2qGateApplied) {
        Q2qGateApplied = muted;
        ++Q2qGateChanges;
        if (muted) {
            WdfWaitLockAcquire(device->StateLock, NULL);
            Q2qStmCancelContacts(&device->TouchState, &device->InputReports);
            WdfWaitLockRelease(device->StateLock);
            Q2qSpiDeliver(device);
        }
    }
    return muted;
}
#endif

void Q2qSpiRecordStatus(PDEVICE_CONTEXT device, NTSTATUS status)
{
    WDFKEY key;
    UNICODE_STRING name;
    if (device->ConnectionType != Q2Q_STM_BUS_TYPE)
        return;
    if (!NT_SUCCESS(WdfDeviceOpenRegistryKey(device->Device, PLUGPLAY_REGKEY_DEVICE, KEY_SET_VALUE, WDF_NO_OBJECT_ATTRIBUTES, &key)))
        return;
    RtlInitUnicodeString(&name, L"Q2qSpiLastStatus");
    WdfRegistryAssignULong(key, &name, (ULONG)status);
    RtlInitUnicodeString(&name, L"Q2qSpiFrames");
    WdfRegistryAssignULong(key, &name, device->SpiFrames);
    RtlInitUnicodeString(&name, L"Q2qSpiScanRestoreNeeded");
    WdfRegistryAssignULong(key, &name, device->SpiScanRestoreNeeded);
    RtlInitUnicodeString(&name, L"Q2qSpiPolling");
    WdfRegistryAssignULong(key, &name, (ULONG)InterlockedCompareExchange(&device->SpiPolling, 0, 0));
    RtlInitUnicodeString(&name, L"Q2qSpiPolls");
    WdfRegistryAssignULong(key, &name, device->SpiPolls);
    RtlInitUnicodeString(&name, L"Q2qSpiReportOverruns");
    WdfRegistryAssignULong(key, &name, device->InputReports.overruns);
    RtlInitUnicodeString(&name, L"Q2qSpiInvertY");
    WdfRegistryAssignULong(key, &name, device->InvertY);
    RtlInitUnicodeString(&name, L"Q2qSpiInvertX");
    WdfRegistryAssignULong(key, &name, device->InvertX);
    RtlInitUnicodeString(&name, L"Q2qSpiExchangeXY");
    WdfRegistryAssignULong(key, &name, device->ExchangeXY);
#ifdef Q2Q_STM_PANEL_GATE
    RtlInitUnicodeString(&name, L"Q2qGateMuted");
    WdfRegistryAssignULong(key, &name, Q2qGateApplied);
    RtlInitUnicodeString(&name, L"Q2qGateChanges");
    WdfRegistryAssignULong(key, &name, Q2qGateChanges);
    RtlInitUnicodeString(&name, L"Q2qGateNotifies");
    WdfRegistryAssignULong(key, &name, (ULONG)Q2qGateNotifies);
    RtlInitUnicodeString(&name, L"Q2qGateLastBits");
    WdfRegistryAssignULong(key, &name, (ULONG)(InterlockedCompareExchange64(&Q2qGateWord, 0, 0) & 3));
#endif
#ifdef Q2Q_STM_FOLD_BB
    {
        static const PCWSTR names[16] = {L"Q2qBbOpenStep", L"Q2qBbAttnTicks", L"Q2qBbSafetyReads", L"Q2qBbErrors",
            L"Q2qBbRailsSet", L"Q2qBbAttnAtOpen", L"Q2qBbGpio76Cfg", L"Q2qBbGpio34Cfg", L"Q2qBbReadyEvents", L"Q2qBbLastFail",
            L"Q2qBbF0a", L"Q2qBbF0b", L"Q2qBbF1a", L"Q2qBbF1b", L"Q2qBbF2a", L"Q2qBbF2b"};
        ULONG i;
        for (i = 0; i < 16; i++) { RtlInitUnicodeString(&name, names[i]); WdfRegistryAssignULong(key, &name, Q2qBbVals[i]); }
        {   /* 0.4.2.0: raw coordinates of the last touch-downs */
            static const PCWSTR taps[8] = {L"Q2qBbTap0", L"Q2qBbTap1", L"Q2qBbTap2", L"Q2qBbTap3", L"Q2qBbTap4", L"Q2qBbTap5", L"Q2qBbTap6", L"Q2qBbTap7"};
            RtlInitUnicodeString(&name, L"Q2qBbTapCount");
            WdfRegistryAssignULong(key, &name, Q2qBbTapCount);
            for (i = 0; i < 8; i++) { RtlInitUnicodeString(&name, taps[i]); WdfRegistryAssignULong(key, &name, Q2qBbTaps[i]); }
        }
    }
#elif defined(Q2Q_STM_FOLD_I2C)
    {
        extern ULONG Q2qSe17ValsExport[4];
        extern LONG Q2qSe17CallsExport(VOID);
        RtlInitUnicodeString(&name, L"Q2qSe17CbcrBefore"); WdfRegistryAssignULong(key, &name, Q2qSe17ValsExport[0]);
        RtlInitUnicodeString(&name, L"Q2qSe17CbcrAfter"); WdfRegistryAssignULong(key, &name, Q2qSe17ValsExport[1]);
        RtlInitUnicodeString(&name, L"Q2qSe17VoteBefore"); WdfRegistryAssignULong(key, &name, Q2qSe17ValsExport[2]);
        RtlInitUnicodeString(&name, L"Q2qSe17VoteAfter"); WdfRegistryAssignULong(key, &name, Q2qSe17ValsExport[3]);
        RtlInitUnicodeString(&name, L"Q2qSe17Calls"); WdfRegistryAssignULong(key, &name, (ULONG)Q2qSe17CallsExport());
        {   /* 0.3.4.0: SE17 GENI status + TLMM pads sampled 120 ms into the first transfer (read only), Q2qSe17Sx<offset> */
            extern ULONG Q2qSe17GsiVals[16];
            static const PCWSTR names[16] = {L"Q2qSe17S040Status", L"Q2qSe17S908Ios", L"Q2qSe17S600MCmd0", L"Q2qSe17S610MIrq",
                L"Q2qSe17S640SIrq", L"Q2qSe17S068FwRev", L"Q2qSe17S064IfDis", L"Q2qSe17S048MClkCfg", L"Q2qSe17S07cClkSel",
                L"Q2qSe17S024OutCtrl", L"Q2qSe17S028Cgc", L"Q2qSe17Sc40DmaTxIrq", L"Q2qSe17Se30DmaCfg", L"Q2qSe17S910GpLen",
                L"Q2qSe17Gpio72Cfg", L"Q2qSe17Gpio73Cfg"};
            ULONG i;
            for (i = 0; i < 16; i++) { RtlInitUnicodeString(&name, names[i]); WdfRegistryAssignULong(key, &name, Q2qSe17GsiVals[i]); }
        }
    }
#endif
    WdfRegistryClose(key);
}

#ifdef Q2Q_STM_FOLD_I2C
#ifdef Q2Q_STM_FOLD_BB
/* q2q fold 0.4.0.0: the same stm_fold commands over the GPIO transport (q2q_stm_gpio.c) */
static NTSTATUS Q2qSpiReadFifo(PDEVICE_CONTEXT device, UCHAR *buffer, size_t count)
{
    UCHAR command = count == 1 ? 0x60 : 0x61;
    UNREFERENCED_PARAMETER(device);
    if (!buffer || !count || count > Q2Q_STM_MAX_FIFO_EVENTS)
        return STATUS_INVALID_PARAMETER;
    return Q2qBbWriteRead(&command, 1, buffer, (ULONG)(count * Q2Q_STM_EVENT_SIZE));
}

static NTSTATUS Q2qSpiCheckIdentity(PDEVICE_CONTEXT device)
{
    UCHAR command = 0x22, id[5] = {0};
    NTSTATUS status = Q2qBbWriteRead(&command, 1, id, sizeof(id));
    UNREFERENCED_PARAMETER(device);
    return NT_SUCCESS(status) && !(id[2] == 0x39 && id[3] == 0x36 && id[4] == 0x03) ? STATUS_DEVICE_CONFIGURATION_ERROR : status;
}

static NTSTATUS Q2qSpiSetScan(PDEVICE_CONTEXT device, UCHAR mode)
{
    UCHAR command = mode ? 0x10 : 0x11;
    NTSTATUS status;
    UNREFERENCED_PARAMETER(device);
    if (mode > 1)
        return STATUS_INVALID_PARAMETER;
    status = Q2qBbWriteRead(&command, 1, NULL, 0);
    if (NT_SUCCESS(status))
        msleep(20);
    return status;
}
#else
/* q2q fold: the cover panel's STM fts9cu59 (DT touchscreen@49 on i2c@88c000, kernel drivers/input/sec_input/stm_fold).
 * I2C framing of stm_fold: a register write then a repeated-start read (stm_ts_i2c_read); events are the same 16-byte
 * STM events as on the SPI chip (struct stm_ts_event_coordinate is identical), so q2q_stm_protocol decodes them.
 *   read one event   0x60 -> 16 bytes (data[0] == 0: empty; data[7] & 0x1f: events left)   stm_ts_get_event
 *   read all events  0x61 -> 16 * left bytes
 *   chip id          0x22 -> 5 bytes, bytes 2..4 = 39 36 03 (fts9cu59_q2)               stm_ts_read_chip_id
 *   sense on / off   0x10 / 0x11 (no echo event is waited for)                             stm_ts_start_device
 * Only these operational commands; no reset, calibration, firmware or NVM access. */
static NTSTATUS Q2qI2cWriteRead(PDEVICE_CONTEXT device, UCHAR *tx, ULONG tx_length, UCHAR *rx, ULONG rx_length)
{
    SPB_TRANSFER_LIST_AND_ENTRIES(2) sequence;
    WDF_MEMORY_DESCRIPTOR descriptor;
    WDF_REQUEST_SEND_OPTIONS options;
    ULONG_PTR transferred = 0;
    NTSTATUS status;
    if (!device->SpbController || !tx || !rx || !tx_length || !rx_length || rx_length > Q2Q_STM_MAX_FIFO_TRANSFER)
        return STATUS_INVALID_PARAMETER;
    SPB_TRANSFER_LIST_INIT(&sequence.List, 2);
    sequence.List.Transfers[0] = SPB_TRANSFER_LIST_ENTRY_INIT_SIMPLE(SpbTransferDirectionToDevice, 0, tx, tx_length);
    sequence.List.Transfers[1] = SPB_TRANSFER_LIST_ENTRY_INIT_SIMPLE(SpbTransferDirectionFromDevice, 0, rx, rx_length);
    WDF_MEMORY_DESCRIPTOR_INIT_BUFFER(&descriptor, &sequence, sizeof(sequence));
    WDF_REQUEST_SEND_OPTIONS_INIT(&options, WDF_REQUEST_SEND_OPTION_TIMEOUT);
    options.Timeout = WDF_REL_TIMEOUT_IN_MS(250);
    status = WdfIoTargetSendIoctlSynchronously(device->SpbController, NULL, IOCTL_SPB_EXECUTE_SEQUENCE, &descriptor, NULL, &options, &transferred);
    return NT_SUCCESS(status) && transferred != (ULONG_PTR)tx_length + rx_length ? STATUS_DEVICE_DATA_ERROR : status;
}

static NTSTATUS Q2qSpiReadFifo(PDEVICE_CONTEXT device, UCHAR *buffer, size_t count)
{
    UCHAR command = count == 1 ? 0x60 : 0x61;
    if (!buffer || !count || count > Q2Q_STM_MAX_FIFO_EVENTS)
        return STATUS_INVALID_PARAMETER;
    return Q2qI2cWriteRead(device, &command, 1, buffer, (ULONG)(count * Q2Q_STM_EVENT_SIZE));
}

/* q2q 2026-11-18 (ct20/ct21): under Windows the PEP never turns on the serial clock of this I2C engine (QUPv3 wrap2
 * SE3 = SE17): gcc_qupv3_wrap2_s3_clk CBCR 0x11E39C read 0x80004220 (CLK_OFF), its RCG unconfigured, APCS vote
 * 0x152010 without BIT(7), while the Bluetooth UART on SE4 of the same wrap runs. Before the first transfer of each
 * start: RCG CFG -> XO 19.2 MHz (source 0, no divider, no M/N; HW_CLK_CONTROL kept) + UPDATE, then the APCS branch
 * vote BIT(7) (read-modify-write), wait up to 1 ms for CLK_OFF to clear (src/q2qse17clk did the same from a hook in
 * ct21 without fault). Only these two GCC registers; the SE registers themselves are never touched (ct22: reading them
 * from HLOS aborts). */
/* 0.3.2.0: also called from SpbDeviceOpen before the SPB target is opened (ct24/ct25: with 0.3.1.0 the vote never
 * appeared, so the start did not reach the first transfer); the before/after CBCR and vote values go to the device key
 * (Q2qSe17Cbcr = before << 32 | after as two DWORDs Q2qSe17CbcrBefore/After, Q2qSe17VoteBefore/After, Q2qSe17Calls). */
static volatile LONG Q2qSe17Calls;
static ULONG Q2qSe17Vals[4];
VOID Q2qFoldSe17Clock(VOID)
{
    PHYSICAL_ADDRESS pa;
    volatile UCHAR *gcc, *apcs;
    ULONG i;
    pa.QuadPart = 0x0011e000;
    gcc = (volatile UCHAR *)MmMapIoSpaceEx(pa, 0x1000, PAGE_READWRITE | PAGE_NOCACHE);
    pa.QuadPart = 0x00152000;
    apcs = (volatile UCHAR *)MmMapIoSpaceEx(pa, 0x1000, PAGE_READWRITE | PAGE_NOCACHE);
    if (gcc && apcs) {
        volatile ULONG *cbcr = (volatile ULONG *)(gcc + 0x39c), *cmd = (volatile ULONG *)(gcc + 0x3a0);
        volatile ULONG *cfg = (volatile ULONG *)(gcc + 0x3a4), *vote = (volatile ULONG *)(apcs + 0x10);
        Q2qSe17Vals[0] = READ_REGISTER_ULONG((PULONG)cbcr);
        Q2qSe17Vals[2] = READ_REGISTER_ULONG((PULONG)vote);
        if (READ_REGISTER_ULONG((PULONG)cbcr) & 0x80000000u) {
            WRITE_REGISTER_ULONG((PULONG)cfg, READ_REGISTER_ULONG((PULONG)cfg) & ~0x00003F1Fu);
            WRITE_REGISTER_ULONG((PULONG)cmd, READ_REGISTER_ULONG((PULONG)cmd) | 1u);
            for (i = 0; i < 500 && (READ_REGISTER_ULONG((PULONG)cmd) & 1u); i++) KeStallExecutionProcessor(1);
            WRITE_REGISTER_ULONG((PULONG)vote, READ_REGISTER_ULONG((PULONG)vote) | (1u << 7));
            for (i = 0; i < 1000 && (READ_REGISTER_ULONG((PULONG)cbcr) & 0x80000000u); i++) KeStallExecutionProcessor(1);
        }
        Q2qSe17Vals[1] = READ_REGISTER_ULONG((PULONG)cbcr);
        Q2qSe17Vals[3] = READ_REGISTER_ULONG((PULONG)vote);
    } else {
        Q2qSe17Vals[0] = 0xDEAD0000u | (gcc ? 0 : 1) | (apcs ? 0 : 2);
    }
    InterlockedIncrement(&Q2qSe17Calls);
    if (gcc) MmUnmapIoSpace((PVOID)gcc, 0x1000);
    if (apcs) MmUnmapIoSpace((PVOID)apcs, 0x1000);
}

ULONG Q2qSe17ValsExport[4];
LONG Q2qSe17CallsExport(VOID)
{
    Q2qSe17ValsExport[0] = Q2qSe17Vals[0]; Q2qSe17ValsExport[1] = Q2qSe17Vals[1];
    Q2qSe17ValsExport[2] = Q2qSe17Vals[2]; Q2qSe17ValsExport[3] = Q2qSe17Vals[3];
    return Q2qSe17Calls;
}

/* 0.3.4.0 (ct32): the DPC below only READS (GENI status/IOS/M_CMD0/IRQ, FW rev, DMA status, TLMM gpio72/73 CFG); the
 * 0.3.3.0 writes are gone because ct31 read the GSI mode already set (DMA_MODE_EN 1, GSI_EVENT_EN 0xF, IRQ_EN 0).
 * 0.3.3.0 (ct31): the SE17 GENI side of GSI mode. qci2c8350 takes its GPI path (0x9e50) because the boot firmware set
 * FIFO_IF_DISABLE, but that path never writes the SE (only the FIFO init 0x9228 writes SE_IRQ_EN/DMA_MODE_EN/
 * GSI_EVENT_EN, to FIFO values); Linux geni_se_select_gpi_mode() does: SE_IRQ_EN = 0, GENI_M_IRQ_EN &= ~(CMD_DONE |
 * TX/RX watermark | RX last), GENI_S_IRQ_EN &= ~CMD_DONE, SE_GENI_DMA_MODE_EN = 1, SE_GSI_EVENT_EN |= DMA_RX | DMA_TX |
 * GENI_M | GENI_S. ct30 (q2qgpiprobe): the GPII 3 TX channel stays in CHSTATE 5 with RP at the ring base and 6 TREs
 * posted = the GSI never gets the SE's go. The SE registers are written from a DPC 100 ms into the first transfer, when
 * qci2c has CT17 in D0 (clocks and bus votes on; ct22: touching the SE while CT17 idles in D3 resets the phone); then
 * the chip id read is retried once. Before/after values go to the device key (Q2qSe17Gsi0..9). Only the five GSI-mode
 * registers; the IRQ clears of geni_se_irq_clear are not written. */
static volatile UCHAR *Q2qSe17Base;
static KTIMER Q2qSe17Timer;
static KDPC Q2qSe17Dpc;
static volatile UCHAR *Q2qTlmm72;
static volatile LONG Q2qSe17GsiState;   /* 0 idle, 1 armed, 2 sampled */
ULONG Q2qSe17GsiVals[16];

static VOID Q2qSe17GsiDpcRoutine(PKDPC dpc, PVOID context, PVOID a1, PVOID a2)
{
    volatile UCHAR *se = Q2qSe17Base;
    UNREFERENCED_PARAMETER(dpc); UNREFERENCED_PARAMETER(context); UNREFERENCED_PARAMETER(a1); UNREFERENCED_PARAMETER(a2);
    if (!se || InterlockedCompareExchange(&Q2qSe17GsiState, 2, 1) != 1)
        return;
    {   /* 0.3.4.0: read only (ct31: the GSI mode was already set by the boot firmware: DMA_MODE_EN 1, GSI_EVENT_EN 0xF) */
        static const USHORT offs[14] = {0x40, 0x908, 0x600, 0x610, 0x640, 0x68, 0x64, 0x48, 0x7c, 0x24, 0x28, 0xc40, 0xe30, 0x910};
        ULONG i;
        for (i = 0; i < 14; i++) Q2qSe17GsiVals[i] = READ_REGISTER_ULONG((PULONG)(se + offs[i]));
        if (Q2qTlmm72) {
            Q2qSe17GsiVals[14] = READ_REGISTER_ULONG((PULONG)Q2qTlmm72);
            Q2qSe17GsiVals[15] = READ_REGISTER_ULONG((PULONG)(Q2qTlmm72 + 0x1000));
        }
    }
}

static NTSTATUS Q2qSpiCheckIdentity(PDEVICE_CONTEXT device)
{
    UCHAR command = 0x22, id[5] = {0};
    NTSTATUS status;
    BOOLEAN armed = FALSE;
    Q2qFoldSe17Clock();
    if (Q2qSe17GsiState == 0) {
        PHYSICAL_ADDRESS pa;
        LARGE_INTEGER due;
        pa.QuadPart = 0x0088c000;
        if (!Q2qSe17Base)
            Q2qSe17Base = (volatile UCHAR *)MmMapIoSpaceEx(pa, 0x1000, PAGE_READONLY | PAGE_NOCACHE);
        pa.QuadPart = 0x0f148000;   /* TLMM gpio72 CFG; gpio73 at +0x1000 */
        if (!Q2qTlmm72)
            Q2qTlmm72 = (volatile UCHAR *)MmMapIoSpaceEx(pa, 0x2000, PAGE_READONLY | PAGE_NOCACHE);
        if (Q2qSe17Base) {
            KeInitializeDpc(&Q2qSe17Dpc, Q2qSe17GsiDpcRoutine, NULL);
            KeInitializeTimer(&Q2qSe17Timer);
            InterlockedExchange(&Q2qSe17GsiState, 1);
            due.QuadPart = -120LL * 10000LL;   /* 120 ms into the transfer (WDF timeout 250 ms) */
            KeSetTimer(&Q2qSe17Timer, due, &Q2qSe17Dpc);
            armed = TRUE;
        }
    }
    status = Q2qI2cWriteRead(device, &command, 1, id, sizeof(id));
    if (armed) {
        if (KeCancelTimer(&Q2qSe17Timer))
            InterlockedCompareExchange(&Q2qSe17GsiState, 0, 1);   /* transfer ended before the DPC: not written */
        KeFlushQueuedDpcs();
        /* 0.3.4.0: no retry (nothing is changed by the sample) */
    }
    return NT_SUCCESS(status) && !(id[2] == 0x39 && id[3] == 0x36 && id[4] == 0x03) ? STATUS_DEVICE_CONFIGURATION_ERROR : status;
}

static NTSTATUS Q2qSpiSetScan(PDEVICE_CONTEXT device, UCHAR mode)
{
    UCHAR command = mode ? 0x10 : 0x11;
    WDF_MEMORY_DESCRIPTOR descriptor;
    WDF_REQUEST_SEND_OPTIONS options;
    ULONG_PTR written = 0;
    NTSTATUS status;
    if (mode > 1 || !device->SpbController)
        return STATUS_INVALID_PARAMETER;
    WDF_MEMORY_DESCRIPTOR_INIT_BUFFER(&descriptor, &command, sizeof(command));
    WDF_REQUEST_SEND_OPTIONS_INIT(&options, WDF_REQUEST_SEND_OPTION_TIMEOUT);
    options.Timeout = WDF_REL_TIMEOUT_IN_MS(250);
    status = WdfIoTargetSendWriteSynchronously(device->SpbController, NULL, &descriptor, NULL, &options, &written);
    if (NT_SUCCESS(status) && written != sizeof(command))
        status = STATUS_DEVICE_DATA_ERROR;
    if (NT_SUCCESS(status))
        msleep(20);
    return status;
}
#endif /* Q2Q_STM_FOLD_BB */
#else
static NTSTATUS Q2qSpiExchange(PDEVICE_CONTEXT device, UCHAR *tx, UCHAR *rx, size_t length)
{
    SPB_TRANSFER_LIST_AND_ENTRIES(2) sequence;
    WDF_MEMORY_DESCRIPTOR descriptor;
    WDF_REQUEST_SEND_OPTIONS options;
    ULONG_PTR transferred = 0;
    NTSTATUS status;
    if (!device->SpbController || !tx || !rx || !length || length > Q2Q_STM_MAX_FIFO_TRANSFER)
        return STATUS_INVALID_PARAMETER;
    SPB_TRANSFER_LIST_INIT(&sequence.List, 2);
    sequence.List.Transfers[0] = SPB_TRANSFER_LIST_ENTRY_INIT_SIMPLE(SpbTransferDirectionToDevice, 0, tx, (ULONG)length);
    sequence.List.Transfers[1] = SPB_TRANSFER_LIST_ENTRY_INIT_SIMPLE(SpbTransferDirectionFromDevice, 0, rx, (ULONG)length);
    WDF_MEMORY_DESCRIPTOR_INIT_BUFFER(&descriptor, &sequence, sizeof(sequence));
    WDF_REQUEST_SEND_OPTIONS_INIT(&options, WDF_REQUEST_SEND_OPTION_TIMEOUT);
    options.Timeout = WDF_REL_TIMEOUT_IN_MS(250);
    status = WdfIoTargetSendIoctlSynchronously(device->SpbController, NULL, IOCTL_SPB_FULL_DUPLEX, &descriptor, NULL, &options, &transferred);
    return NT_SUCCESS(status) && transferred != length * 2 ? STATUS_DEVICE_DATA_ERROR : status;
}

static NTSTATUS Q2qSpiReadFifo(PDEVICE_CONTEXT device, UCHAR *buffer, size_t count)
{
    UCHAR tx[Q2Q_STM_MAX_FIFO_TRANSFER], rx[Q2Q_STM_MAX_FIFO_TRANSFER] = {0};
    const uint8_t *events;
    size_t length = Q2qStmBuildFifoRead(tx, sizeof(tx), count);
    NTSTATUS status;
    if (!length || !buffer)
        return STATUS_INVALID_PARAMETER;
    status = Q2qSpiExchange(device, tx, rx, length);
    if (!NT_SUCCESS(status))
        return status;
    if (!Q2qStmGetFifoEvents(rx, length, count, &events))
        return STATUS_DEVICE_DATA_ERROR;
    RtlCopyMemory(buffer, events, count * Q2Q_STM_EVENT_SIZE);
    return STATUS_SUCCESS;
}

static NTSTATUS Q2qSpiCheckIdentity(PDEVICE_CONTEXT device)
{
    UCHAR tx[14] = {0xfb, 0x20}, rx[14] = {0};
    NTSTATUS status = Q2qSpiExchange(device, tx, rx, sizeof(tx));
    return NT_SUCCESS(status) && !Q2qStmHardwareIdentity(rx, sizeof(rx)) ? STATUS_DEVICE_CONFIGURATION_ERROR : status;
}

static NTSTATUS Q2qSpiSetScan(PDEVICE_CONTEXT device, UCHAR mode)
{
    UCHAR command[3], event[Q2Q_STM_EVENT_SIZE];
    ULONGLONG deadline;
    if (Q2qStmBuildScanCommand(command, sizeof(command), mode) != sizeof(command))
        return STATUS_INVALID_PARAMETER;
    WDF_MEMORY_DESCRIPTOR descriptor;
    WDF_REQUEST_SEND_OPTIONS options;
    ULONG_PTR written = 0;
    NTSTATUS status;
    WDF_MEMORY_DESCRIPTOR_INIT_BUFFER(&descriptor, command, sizeof(command));
    WDF_REQUEST_SEND_OPTIONS_INIT(&options, WDF_REQUEST_SEND_OPTION_TIMEOUT);
    options.Timeout = WDF_REL_TIMEOUT_IN_MS(250);
    status = WdfIoTargetSendWriteSynchronously(device->SpbController, NULL, &descriptor, NULL, &options, &written);
    if (!NT_SUCCESS(status))
        return status;
    if (written != sizeof(command))
        return STATUS_DEVICE_DATA_ERROR;
    deadline = KeQueryInterruptTime() + 20000000ULL;
    for (size_t attempt = 0; attempt < 64 && KeQueryInterruptTime() < deadline; ++attempt) {
        msleep(20);
        status = Q2qSpiReadFifo(device, event, 1);
        if (!NT_SUCCESS(status))
            return status;
        if (Q2qStmScanEcho(event, sizeof(event), mode))
            return STATUS_SUCCESS;
    }
    return STATUS_IO_TIMEOUT;
}
#endif /* Q2Q_STM_FOLD_I2C */

void Q2qSpiDeliver(PDEVICE_CONTEXT device)
{
    UCHAR report[Q2Q_STM_HID_REPORT_SIZE];
    WDFREQUEST request = NULL;
    NTSTATUS status = STATUS_SUCCESS;
    for (size_t delivered = 0; delivered < Q2Q_STM_REPORT_QUEUE_CAPACITY; ++delivered) {
        request = NULL;
        WdfWaitLockAcquire(device->StateLock, NULL);
        if (Q2qStmPeekReport(&device->InputReports, report, sizeof(report)) && NT_SUCCESS(WdfIoQueueRetrieveNextRequest(device->ManualQueue, &request))) {
            status = Q2qStmOrientReport(report, sizeof(report), device->InvertX, device->InvertY, device->ExchangeXY) ? RequestCopyFromBuffer(request, report, sizeof(report)) : STATUS_DEVICE_DATA_ERROR;
            if (NT_SUCCESS(status))
                Q2qStmConsumeReport(&device->InputReports);
        }
        WdfWaitLockRelease(device->StateLock);
        if (!request)
            break;
        WdfRequestComplete(request, status);
    }
}

static VOID Q2qSpiPollTimer(WDFTIMER timer)
{
    PDEVICE_CONTEXT device = GetDeviceContext((WDFDEVICE)WdfTimerGetParentObject(timer));
    if (!InterlockedCompareExchange(&device->SpiPolling, 0, 0))
        return;
    ++device->SpiPolls;
    if (Q2qSpiInterrupt(device))
        device->SpiPollFailures = 0;
    else if (++device->SpiPollFailures >= 3 || !InterlockedCompareExchange(&device->SpiPolling, 0, 0)) {
        InterlockedExchange(&device->SpiPolling, 0);
        WdfDeviceSetFailed(device->Device, WdfDeviceFailedNoRestart);
    }
    if ((device->SpiPolls & 63u) == 0)
        Q2qSpiRecordStatus(device, device->SpiLastStatus);
    if (InterlockedCompareExchange(&device->SpiPolling, 0, 0))
        WdfTimerStart(device->SpiTimer, WDF_REL_TIMEOUT_IN_MS(8));
}

NTSTATUS Q2qSpiInitialize(PDEVICE_CONTEXT device)
{
    WDF_TIMER_CONFIG config;
    WDF_OBJECT_ATTRIBUTES attributes;
    WDFKEY key;
    ULONG invert_y = 0, invert_x = 0, exchange_xy = 0;
    NTSTATUS status = WdfDeviceOpenRegistryKey(device->Device, PLUGPLAY_REGKEY_DEVICE, KEY_READ, WDF_NO_OBJECT_ATTRIBUTES, &key);
    if (!NT_SUCCESS(status))
        return status;
    UNICODE_STRING name;
    RtlInitUnicodeString(&name, L"YRevert");
    status = WdfRegistryQueryULong(key, &name, &invert_y);
    if (NT_SUCCESS(status)) {
        RtlInitUnicodeString(&name, L"XRevert");
        status = WdfRegistryQueryULong(key, &name, &invert_x);
    }
    if (NT_SUCCESS(status)) {
        RtlInitUnicodeString(&name, L"XYExchange");
        status = WdfRegistryQueryULong(key, &name, &exchange_xy);
    }
#ifdef Q2Q_STM_PANEL_GATE
    {   /* optional: Device Parameters\Q2qGateDisable = 1 turns the gate off without reinstalling anything */
        ULONG gate_off = 0;
        UNICODE_STRING gate_name = RTL_CONSTANT_STRING(L"Q2qGateDisable");
        if (NT_SUCCESS(WdfRegistryQueryULong(key, &gate_name, &gate_off)))
            Q2qGateDisabled = gate_off != 0;
    }
#endif
    WdfRegistryClose(key);
    if (!NT_SUCCESS(status))
        return status;
    if (invert_y > 1 || invert_x > 1 || exchange_xy > 1)
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    device->InvertY = (BOOLEAN)invert_y;
    device->InvertX = (BOOLEAN)invert_x;
    device->ExchangeXY = (BOOLEAN)exchange_xy;
    Q2qStmResetState(&device->TouchState);
    Q2qStmResetQueue(&device->InputReports);
    device->SpiLastStatus = STATUS_DEVICE_NOT_READY;
    WDF_TIMER_CONFIG_INIT(&config, Q2qSpiPollTimer);
    config.AutomaticSerialization = FALSE;
    WDF_OBJECT_ATTRIBUTES_INIT(&attributes);
    attributes.ParentObject = device->Device;
    attributes.ExecutionLevel = WdfExecutionLevelPassive;
    return WdfTimerCreate(&config, &attributes, &device->SpiTimer);
}

NTSTATUS Q2qSpiStop(PDEVICE_CONTEXT device)
{
    NTSTATUS status;
    InterlockedExchange(&device->SpiPolling, 0);
    if (device->SpiTimer)
        WdfTimerStop(device->SpiTimer, TRUE);
#ifdef Q2Q_STM_PANEL_GATE
    Q2qGateClose();
#endif
    WdfWaitLockAcquire(device->StateLock, NULL);
    Q2qStmCancelContacts(&device->TouchState, &device->InputReports);
    WdfWaitLockRelease(device->StateLock);
    Q2qSpiDeliver(device);
    if (!device->SpiScanRestoreNeeded)
        return STATUS_SUCCESS;
    status = Q2qSpiSetScan(device, 0);
    if (NT_SUCCESS(status))
        device->SpiScanRestoreNeeded = FALSE;
    return status;
}

NTSTATUS Q2qSpiStart(PDEVICE_CONTEXT device)
{
    NTSTATUS status;
    WdfWaitLockAcquire(device->StateLock, NULL);
    Q2qStmCancelContacts(&device->TouchState, &device->InputReports);
    WdfWaitLockRelease(device->StateLock);
    device->SpiFrames = 0;
    device->SpiPolls = 0;
    device->SpiPollFailures = 0;
    device->DiagnosticRecorded = FALSE;
    if (!device->SpiTimer)
        return STATUS_INVALID_DEVICE_STATE;
    status = Q2qSpiCheckIdentity(device);
    if (!NT_SUCCESS(status))
        return status;
    device->SpiScanRestoreNeeded = TRUE;
    status = Q2qSpiSetScan(device, 1);
    if (!NT_SUCCESS(status)) {
        Q2qSpiRecordStatus(device, Q2qSpiStop(device));
        return status;
    }
    device->SpiLastStatus = STATUS_SUCCESS;
#ifdef Q2Q_STM_PANEL_GATE
    Q2qGateOpen();
#endif
    InterlockedExchange(&device->SpiPolling, 1);
    WdfTimerStart(device->SpiTimer, WDF_REL_TIMEOUT_IN_MS(8));
    return STATUS_SUCCESS;
}

BOOLEAN Q2qSpiInterrupt(PDEVICE_CONTEXT device)
{
    UCHAR frames[Q2Q_STM_EVENT_SIZE * (Q2Q_STM_MAX_FIFO_EVENTS + 1)];
    size_t count;
    NTSTATUS status;
#ifdef Q2Q_STM_PANEL_GATE
    BOOLEAN gate_muted = Q2qGateUpdate(device);
#endif
#ifdef Q2Q_STM_FOLD_BB
    BOOLEAN rescan = FALSE;
    if (!Q2qBbShouldRead())   /* attn line idle: no bus transfer on this tick */
        return TRUE;
#endif
    status = Q2qSpiReadFifo(device, frames, 1);
    if (!NT_SUCCESS(status))
        goto Failed;
    if (!Q2qStmFifoDrainCount(frames, Q2Q_STM_EVENT_SIZE, sizeof(frames) / Q2Q_STM_EVENT_SIZE, &count)) {
        status = STATUS_DEVICE_DATA_ERROR;
        goto Failed;
    }
    if (count) {
        status = Q2qSpiReadFifo(device, frames + Q2Q_STM_EVENT_SIZE, count);
        if (!NT_SUCCESS(status))
            goto Failed;
    }
    ++count;
    WdfWaitLockAcquire(device->StateLock, NULL);
    for (size_t index = 0; index < count; ++index) {
        const UCHAR *event = frames + index * Q2Q_STM_EVENT_SIZE;
#ifdef Q2Q_STM_PANEL_GATE
        if (gate_muted && (event[0] & 3u) == 0)   /* coordinate event of a panel that is off: read and dropped */
            continue;
#endif
#ifdef Q2Q_STM_FOLD_BB
        {   /* 0.4.1.0: first frames after open, for the record */
            ULONG seen = device->SpiFrames + (ULONG)index;
            if (seen < 3) {
                Q2qBbVals[10 + seen * 2] = (ULONG)event[0] | (ULONG)event[1] << 8 | (ULONG)event[2] << 16 | (ULONG)event[3] << 24;
                Q2qBbVals[11 + seen * 2] = (ULONG)event[4] | (ULONG)event[5] << 8 | (ULONG)event[6] << 16 | (ULONG)event[7] << 24;
            }
        }
        /* covbb2: the first read after power-on holds the controller-ready status event (stype 2, id 0). Here it
         * means "scan state lost": contacts are cancelled by the decoder below and sense on is sent again after the loop. */
        if ((event[0] & 3u) == 1u && ((event[0] >> 2) & 15u) == 2u && event[1] == 0)
            rescan = TRUE;
        if ((event[0] & 3u) == 0 && (event[0] >> 6) == 1u)   /* coordinate event, action = press */
            Q2qBbTaps[Q2qBbTapCount++ % 8] = ((ULONG)event[1] << 4 | event[3] >> 4) << 16 | ((ULONG)event[2] << 4 | (event[3] & 15u));
#else
        if ((event[0] & 3u) == 1u && ((event[0] >> 2) & 15u) == 2u && event[1] == 0) {
            InterlockedExchange(&device->SpiPolling, 0);
            status = STATUS_DEVICE_NOT_READY;
            break;
        }
#endif
        if (Q2qStmQueueEvent(&device->TouchState, &device->InputReports, event, Q2Q_STM_EVENT_SIZE) == Q2Q_STM_INVALID) {
            status = STATUS_DEVICE_DATA_ERROR;
            break;
        }
    }
    device->SpiFrames += (ULONG)count;
    WdfWaitLockRelease(device->StateLock);
#ifdef Q2Q_STM_FOLD_BB
    if (NT_SUCCESS(status) && rescan) {
        Q2qBbVals[8]++;
        status = Q2qSpiSetScan(device, 1);
    }
#endif
    if (!NT_SUCCESS(status))
        goto Failed;
    if (!device->DiagnosticRecorded || !NT_SUCCESS(device->SpiLastStatus)) {
        Q2qSpiRecordStatus(device, STATUS_SUCCESS);
        device->DiagnosticRecorded = TRUE;
    }
    device->SpiLastStatus = STATUS_SUCCESS;
    Q2qSpiDeliver(device);
    return TRUE;
Failed:
#ifdef Q2Q_STM_FOLD_BB
    Q2qBbVals[9] = (ULONG)status;
#endif
    device->SpiLastStatus = status;
    WdfWaitLockAcquire(device->StateLock, NULL);
    Q2qStmCancelContacts(&device->TouchState, &device->InputReports);
    WdfWaitLockRelease(device->StateLock);
    Q2qSpiDeliver(device);
    Q2qSpiRecordStatus(device, status);
    return FALSE;
}
