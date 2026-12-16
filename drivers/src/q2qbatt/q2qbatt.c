/*
 * q2qbatt.c - own KMDF battery miniclass for the Samsung SM-F926B (q2q), 2026-11-17.
 *
 * One Windows battery backed by the MAX77705 fuel gauge (I2C 0x36), which models the combined main+sub pack (no
 * per-pack SOC exists in hardware or in the vendor code, so two Windows batteries would need invented data).
 * Charger status from MAX77705 0x69; per-pack voltage/current from the two S2ASL01 limiters (0x38 main, 0x39 sub)
 * published read-only in a VOLATILE registry key  Enum\<instance>\Device Parameters\Q2qLive  (one value per field).
 * STRICTLY READ-ONLY on the buses: the only SPB transfers are "write 1-byte register address, read N bytes" for the
 * whitelisted registers; the charger and limiter configuration are never written (charging stays as the firmware /
 * Linux left it). Register formulas: build/q2q-battery-candidate-20261117T114228615844Z/{fg,limiter}-registers.json,
 * runtime-checked by the bat1 probe (backups/trial-hook-battery-1-20261117T151819838005Z).
 *
 * _CRS connection order (SSDT Q2QBATD): [0] FG 0x36 (I2C8), [1] CHG 0x69 (I2C8), [2] LIM main 0x38 (I2C2),
 * [3] LIM sub 0x39 (IC10). Missing limiter connections only drop the diagnostics; the FG is mandatory.
 *
 * 0.2.0.0 (2026-11-18): second role "VBUS" for ACPI\Q2QC0B02 (SSDT Q2QVBUS, device VBS0; INF value Q2qRole = 1):
 * USB VBUS 5 V for unpowered USB devices, the logic of Samsung's q2q kernel (max77705_cc.c / max77705_charger.c
 * max77705_set_otg): when the MAX77705 USB-C block (0x25) reports CC_STATUS0 (0x0A) CCStat = 2 (cc_SOURCE: a device /
 * OTG adapter is attached and we must source VBUS), CHGIN is not valid (CHG_INT_OK 0xB2 bit 6: no external power) and
 * the gauge SOC >= 15 %, the charger (0x69) goes to OTG boost: CHGPROT unlock (CNFG_06 0xBD bits 3:2 = 11), OTG current
 * limit 900 mA (CNFG_02 0xB9 bits 7:6 = 01) and CNFG_00 (0xB7) mode bits 3:0 | 0xA (0x5 -> 0xF, 0x4 -> 0xE, 0x0 -> 0xA;
 * only from these modes). Off (back to the saved mode) as soon as CCStat != 2, CHGIN becomes valid or SOC < 10 %, and
 * always on D0 exit / cleanup. Polled every 500 ms. Only these register bits are ever written, nothing in the battery
 * role. VBS0 _CRS: [0] USB-C 0x25, [1] charger 0x69, [2] gauge 0x36 (all \_SB.I2C8, shared). Device Parameters value
 * Q2qVbusObserve = 1 -> never write (log only). State in the volatile key Device Parameters\Q2qLive.
 *
 * 0.3.0.0 (2026-11-18): vb3 showed BAT0 failing to start (CM_PROB_FAILED_START, STATUS_DEVICE_BUSY) after VBS0 had opened
 * 0x69 / 0x36 first: BAT0's SSDT Q2QBATD declares them Exclusive. Now VBS0 (SSDT Q2QVBUS v2) has ONE connection, the
 * USB-C block 0x25, and the charger / gauge accesses of the VBUS logic go through BAT0's own connections: both device
 * instances live in this one driver image, BAT0 registers its context in g_Bat (FAST_MUTEX g_BatMx) while it is in D0
 * with its targets open, and VBS0's 500 ms poll uses it under BAT0's bus lock. Without BAT0 the VBUS logic does nothing
 * (the boost cannot be switched on). The boost state is global (g_OtgOn / g_SavedMode): BAT0 leaving D0 or being removed
 * also switches it off first. Same registers, bits and conditions as 0.2 (scripts/derive/q2qbatt_vbus_03.py). *
 * 0.3.1.0 (2026-11-18): vb2c's `pnputil /install` hung the query-remove of BAT0 for 5 min (setupapi "Detected driver hang")
 * and the next shutdown ended in BugCheck 0x9F: the IOCTLs reached battc as the IRP of a WDFREQUEST taken from the default
 * queue, battc completed that IRP itself (IoCompleteRequest) and KMDF kept the request in flight forever. Now, like the
 * WDK simbatt sample, IRP_MJ_DEVICE_CONTROL is preprocessed (WdfDeviceInitAssignWdmIrpPreprocessCallback): battc gets the
 * raw IRP before KMDF owns it; only IOCTLs battc does not support (or no class handle: VBS0) go on to the WDF queue, which
 * completes them with STATUS_NOT_SUPPORTED. No register, bit or role change.
 *
 * 0.3.2.0 (2026-11-23): OTG test 2 (backups/usbotg2-session-20261123): with the unpowered adapter CC_STATUS0 read 0x88 and
 * 0x48 in the two orientations = CCPinStat CC2 / CC1 + CCVcnStat 1 (VCONN on) with CCStat still 0, for tens of seconds, so
 * "CCStat == 2" never held and the boost was never tried. A charger/PC reads 0x71 (CCStat 1, sink) and is not affected.
 * Attach is now CCStat 2 OR (CCStat 0 + VCONN on + CC pin 1/2), held for 2 polls. Same writes and bits; still only with
 * CHGIN not valid, SOC >= 15 %, mode 0/4/5. Off when the attach ends, SOC < 10 % or CHGIN is valid. Whether CHGIN_OK reads 1
 * from our own boost is unknown, so the first time it does the boost goes off and the next poll decides: CHGIN gone = it
 * was our own VBUS (ignored until the detach, CC still guards), CHGIN still valid = external power, stays off. At most 3
 * switch-ons per attach (reset after 2 s without attach). New read-only telemetry: CC_STATUS1, SYSMsg, BC_STATUS.
 *
 * 0.3.3.0 (2026-11-23): OTG test 3 (backups/usbotg3-session-20261123) answered that question: CHGIN_OK reads 1 from our own boost, at both
 * attaches. The check therefore cut VBUS ~500 ms after the first switch-on, just as the stick was starting (on-off-on). CHGIN no longer
 * switches a running boost off; it still blocks every switch-on. While on, the boost ends when the attach ends (a source shows as CCStat 1) or
 * SOC < 10 %. Limit: a powered device that keeps presenting Rd and starts feeding VBUS after the switch-on cannot be told from our own boost.
 *
 * 0.3.5.0 (2026-11-23): usbotg-5 (backups/usbotg5-session-20261123): with the boost on (CNFG_00 0xF) CHG_INT_OK reads 0x5F, CHGIN_OK = 1 from our own
 * VBUS, so Windows showed "charging" while the phone was feeding the USB device. CHGIN_OK no longer counts as external power in a sample whose
 * CNFG_00 has the boost bits (0x0A). WCIN_OK still counts. No register write changes. 0.3.4 was a separate candidate (com_to_usb_ap), not included.
 *
 * 0.3.6.0 (2026-11-23): usbotg-6 (backups/usbotg6-session-20261123): removing the external supply of a powered adapter took CC from sink (0x69) back to
 * attach (0x48) and the boost came back, but the xHCI port stayed empty for 23 s until the adapter was replugged, and Windows kept "charging" for 12 s
 * (BAT0 polls every 15 s). Now (a) any change of the external inputs seen by the 500 ms VBUS poll re-arms BAT0's refresh at once; (b) only after a
 * source -> attach transition, if no USB device interface exists 6 s after the boost, VBUS is cycled (3 s off), at most twice per attach. The check uses
 * the PnP interface list, no MMIO. A plain adapter attach never enters (b). No new registers or write values.
 */
#include <ntddk.h>
#include <wdf.h>
#include <batclass.h>
#include <spb.h>
#define RESHUB_USE_HELPER_ROUTINES
#include <reshub.h>
#include <ntstrsafe.h>

#define Q2Q_TAG 'tBqQ'
#define Q2Q_POLL_MS 15000
enum { CONN_FG = 0, CONN_CHG, CONN_LIM_MAIN, CONN_LIM_SUB, CONN_COUNT };

typedef struct _Q2Q_PACK { ULONG VbatMv; ULONG IchgMa; ULONG IdischgMa; BOOLEAN Valid; } Q2Q_PACK;

typedef struct _Q2Q_SAMPLE {
    LONG  Soc0p1;        /* RepSOC 0x06, 0.1 % */
    ULONG VcellMv;       /* 0x09 */
    LONG  CurrentMa;     /* 0x0A, + = into battery */
    LONG  AvgCurrentMa;  /* 0x0B */
    ULONG FullCapRepMah; /* 0x35 */
    ULONG DesignCapMah;  /* 0x18 */
    ULONG Cycles;        /* 0x17 */
    UCHAR ChgIntOk;      /* 0x69:0xB2 */
    UCHAR ChgDtls01;     /* 0x69:0xB4 */
    UCHAR ChgCnfg00;     /* 0x69:0xB7 */
    BOOLEAN ChgValid;
    Q2Q_PACK Pack[2];    /* 0 = main (0x38), 1 = sub (0x39) */
    BOOLEAN Valid;
} Q2Q_SAMPLE;

typedef struct _Q2Q_CTX {
    WDFDEVICE Device;
    WDFIOTARGET Target[CONN_COUNT];
    LARGE_INTEGER ConnId[CONN_COUNT];
    ULONG ConnCount;
    PVOID ClassHandle;
    ULONG Tag;
    ULONG NextTag;
    WDFWAITLOCK Lock;       /* bus + sample */
    WDFWAITLOCK ClassLock;  /* ClassHandle */
    WDFTIMER Timer;
    Q2Q_SAMPLE Last;
    ULONG LastPowerState;
    ULONG LastPercent;
    ULONG NominalMv;
    ULONG Failures;
    BATTERY_NOTIFY Notify;
    BOOLEAN NotifySet;
    /* 0.2: VBUS role (ACPI\Q2QC0B02) */
    ULONG Role;             /* 0 battery, 1 vbus */
    BOOLEAN Observe;
    BOOLEAN BatLinked;      /* 0.3: VBS0 saw BAT0 linked at its last poll */
    ULONG VbusOn, VbusOff, VbusErrors;
    LONG LastCc, LastChgin, LastSoc;
    UCHAR LastCc0, LastIntOk, LastCnfg00;
    /* 0.3.2 */
    ULONG LastUsbc1, LastPd0, LastPd1, PdMsgMask, PdMsgHist, PdEnterSeen;   /* 0.3.7 pdstat candidate */
    /* 0.3.9 pdinit candidate (0.3.8 altmode fields + PD init telemetry) */
    ULONG AltMode, AltState, AltErr, AltPin, AltCaps, AltStatus, AltHpd, AltHpdIrq, AltTx, AltRxBad, AltSvid, AltTries;
    ULONG AltResp0, AltResp1, AltResp2, AltStable, AltGatePolls;
    ULONG Ini, IniErr, MaskPre, MaskNow, OpR54, OpR55, OpR06, ComUsbTx, IntNow, IntLast, IntAcc, IntCount, IntBad;
    ULONG IdHdr, IdProd, AltSvids, AltPins, PsrdySeen;
    UCHAR AltPendOp, AltPendId, AltFlip, ComUsbSent, IdDone, AltWant, AltKeep;
    ULONG AltCcPrev;
    ULONG LastCc1, LastSys, LastBc;     /* read-only telemetry; Q2Q_REG_FAILED = the read failed */
    ULONG LastCnfg09, LastCnfg02, IlimSet, IlimOff, IlimPolls; UCHAR IlimDone;   /* 0.3.12 ilim1 */
    ULONG SinkPolls, SinkDfp, SinkDrOn, SinkDrTx, SinkDrTries, SinkDrBad, SinkOff, OpR37;   /* 0.3.13 sinkalt1 */
    ULONG SinkIdTx, SinkIdN, HrCount, HrHold, PrevPd0;   /* 0.3.15 sinkalt3 */
    volatile ULONG *HallVa; ULONG CaseClosed, HallMapTried;   /* 0.3.15: cover-case hall, read only */
    ULONG IlimSettle, IlimOurs, IlimSaved, IlimHub, IlimRestore, OtgHi, OtgHiCount, OtgHiOff;   /* 0.3.16 hubilim */
    ULONG ChgInt, ChgIntAcc, ChgIntN, BypIN, ChginIN, AiclIN, Dtls00, Dtls02, BypDtlsPolls;   /* 0.3.17 chglog, read only */
    ULONG CcOurs, CcSaved, CcSet, CcRestore, CcOff;   /* 0.3.18 chgcc */
    ULONG PubLast[160], PubN, PubSince;   /* 0.3.19 pubchg: last VBS0 Q2qLive set written */
    HANDLE Spmi; LONG TempMain, TempSub; ULONG TempOk, TempErr;   /* 0.3.20 btemp (BAT0 only) */
    ULONG AttachPolls, NoAttachPolls, OnTries, OffReason;
    /* 0.3.6 */
    BOOLEAN FromSource;     /* an external source was attached and no real detach has happened since */
    UCHAR LastInputs;       /* external inputs at the last VBUS poll */
    ULONG IdlePolls, RecoverPolls, RecoverHold, RecoverTries, RecoverCount;
    ULONG LiteStable, LiteTicks, LiteOff, LiteWhy;   /* 0.3.22 lite: quiet full polls in a row, light ticks since the last full poll, opt-out, why not quiet */
    ULONG PdoState, PdoErr, PdoCaps, PdoCur, PdoPos, PdoMv, PdoMa, PdoIlim, PdoOurs, PdoIlimSaved, PdoSet, PdoDrop, PdoLost;   /* 0.3.23 pd9v */
    ULONG PdoReqTx, PdoRes, PdoReads, PdoReqN, PdoOk, PdoHot, PdoOff, PdoHr, PdoPd0, PdoWait, PdoHold, PdoCheck, Pdo[4];
    ULONG AltFastOff, FastTicks, AltCcMs, AltDfpMs, AltIdMs, AltCfgMs, AltHpdMs;   /* 0.3.24 hp */
    BOOLEAN FastTick, AltFastNext;
    LONGLONG FullDueIt;
} Q2Q_CTX, *PQ2Q_CTX;

enum { VCONN_USBC = 0 };   /* 0.3: VBS0 _CRS = [0] USB-C 0x25 only */
static FAST_MUTEX g_BatMx;          /* 0.3: guards g_Bat */
static PQ2Q_CTX g_Bat;              /* BAT0 context while its targets are open and it is in D0 */
static BOOLEAN g_OtgOn;             /* boost state (changed under g_BatMx + the BAT0 bus lock) */
static UCHAR g_SavedMode;           /* CNFG_00 bits 3:0 before the boost */
#define Q2Q_VBUS_POLL_MS 500
#define Q2Q_LITE_STABLE 4           /* 0.3.22: quiet full polls before light ticks start */
#define Q2Q_LITE_FULL_EVERY 8       /* 0.3.22: a full poll at least every 8th tick (4 s) */
#define Q2Q_REG_FAILED 0xFFFFFFFFUL
#define Q2Q_ATTACH_POLLS 2          /* 0.3.2: attach must hold this many polls before the boost */
#define Q2Q_DETACH_POLLS 4          /* 0.3.2: polls without attach that end the attach (tries and CHGIN result reset) */
#define Q2Q_MAX_ON_TRIES 3          /* 0.3.2: switch-ons per attach */
#define Q2Q_RECOVER_WAIT_POLLS 12   /* 0.3.6: 6 s of boost without a USB device after source -> attach */
#define Q2Q_RECOVER_HOLD_POLLS 6    /* 0.3.6: VBUS stays off 3 s */
#define Q2Q_RECOVER_TRIES 2         /* 0.3.6: VBUS cycles per attach */
enum { Q2Q_OFF_NONE = 0, Q2Q_OFF_DETACH = 1, Q2Q_OFF_SOC = 3, Q2Q_OFF_RECOVER = 4 };   /* 2 was CHGIN (0.3.2 only) */
static const GUID g_UsbDeviceInterface = { 0xA5DCBF10, 0x6530, 0x11D2, { 0x90, 0x1F, 0x00, 0xC0, 0x4F, 0xB9, 0x51, 0xED } };
WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(Q2Q_CTX, Q2qGetCtx)

DRIVER_INITIALIZE DriverEntry;
static EVT_WDF_DRIVER_DEVICE_ADD Q2qDeviceAdd;
static EVT_WDF_DEVICE_PREPARE_HARDWARE Q2qPrepareHardware;
static EVT_WDF_DEVICE_RELEASE_HARDWARE Q2qReleaseHardware;
static EVT_WDF_DEVICE_SELF_MANAGED_IO_INIT Q2qSelfManagedIoInit;
static EVT_WDF_DEVICE_SELF_MANAGED_IO_CLEANUP Q2qSelfManagedIoCleanup;
static EVT_WDF_IO_QUEUE_IO_DEVICE_CONTROL Q2qIoDeviceControl;
static EVT_WDF_TIMER Q2qTimer;
static EVT_WDFDEVICE_WDM_IRP_PREPROCESS Q2qPreprocessDeviceControl;

/* Read-only whitelist (register addresses). Anything else is refused before reaching the bus. */
static const UCHAR g_FgRegs[]  = { 0x00,0x05,0x06,0x09,0x0A,0x0B,0x0E,0x10,0x16,0x17,0x18,0x19,0x23,0x35,0xB2,0xFF };
static const UCHAR g_ChgRegs[] = { 0xB2,0xB3,0xB4,0xB7 };
static const UCHAR g_LimRegs[] = { 0x06,0x07,0x08,0x09,0x0A,0x0B,0x0C,0x0D,0x0E,0x1B,0x29 };

/* VBUS role read whitelists (by VBS0 connection) */
static const UCHAR g_VUsbcRegs[] = { 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x0A, 0x0B, 0x0C, 0x0D, 0x0E, 0x0F, 0x10, 0x11 };   /* 0.3.9: 0x02-0x05 (clear-on-read) and 0x0E-0x11 are read only with the alt gate on */   /* 0.3.2: + USBC_STATUS2, BC_STATUS (status, not clear-on-read) */
static const UCHAR g_VChgRegs[]  = { 0xB0, 0xB2, 0xB3, 0xB4, 0xB5, 0xB7, 0xB9, 0xBD, 0xC0 };   /* 0.3.12: + CNFG_09 (CHGIN_ILIM) */   /* 0.3.17: + CHG_INT (latched, clear-on-read), CHG_DETAILS_02 (BYP_DTLS), read only */
static const UCHAR g_VFgRegs[]   = { 0x06 };

/* 0.3: kind 0 = VBS0 USB-C target, 1 = BAT0 charger target used by the VBUS logic, 2 = BAT0 gauge target */
static BOOLEAN Q2qAllowedRole(ULONG role, ULONG conn, UCHAR reg)
{
    const UCHAR *list; ULONG n, i;
    if (role != 1) return FALSE;
    if (conn == 0) { list = g_VUsbcRegs; n = sizeof(g_VUsbcRegs); }
    else if (conn == 1) { list = g_VChgRegs; n = sizeof(g_VChgRegs); }
    else if (conn == 2) { list = g_VFgRegs; n = sizeof(g_VFgRegs); }
    else return FALSE;
    for (i = 0; i < n; i++) if (list[i] == reg) return TRUE;
    return FALSE;
}

static BOOLEAN Q2qAllowed(ULONG conn, UCHAR reg)
{
    const UCHAR *list; ULONG n, i;
    if (conn == CONN_FG) { list = g_FgRegs; n = sizeof(g_FgRegs); }
    else if (conn == CONN_CHG) { list = g_ChgRegs; n = sizeof(g_ChgRegs); }
    else { list = g_LimRegs; n = sizeof(g_LimRegs); }
    for (i = 0; i < n; i++) if (list[i] == reg) return TRUE;
    return FALSE;
}

/* SPB sequence: [write 1 byte = register address][read len bytes]. No other write is ever issued. */
static NTSTATUS Q2qTargetRead(WDFIOTARGET target, UCHAR reg, PUCHAR out, ULONG len)
{
    SPB_TRANSFER_LIST_AND_ENTRIES(2) seq;
    WDF_MEMORY_DESCRIPTOR in;
    WDF_REQUEST_SEND_OPTIONS opt;
    ULONG_PTR done = 0;
    UCHAR address = reg;
    NTSTATUS st;
    if (!target || len == 0 || len > 2) return STATUS_INVALID_PARAMETER;
    SPB_TRANSFER_LIST_INIT(&(seq.List), 2);
    seq.List.Transfers[0] = SPB_TRANSFER_LIST_ENTRY_INIT_SIMPLE(SpbTransferDirectionToDevice, 0, &address, 1);
    seq.List.Transfers[1] = SPB_TRANSFER_LIST_ENTRY_INIT_SIMPLE(SpbTransferDirectionFromDevice, 0, out, len);
    WDF_MEMORY_DESCRIPTOR_INIT_BUFFER(&in, &seq, sizeof(seq));
    WDF_REQUEST_SEND_OPTIONS_INIT(&opt, WDF_REQUEST_SEND_OPTION_TIMEOUT);
    WDF_REQUEST_SEND_OPTIONS_SET_TIMEOUT(&opt, WDF_REL_TIMEOUT_IN_MS(500));
    st = WdfIoTargetSendIoctlSynchronously(target, NULL, IOCTL_SPB_EXECUTE_SEQUENCE, &in, NULL, &opt, &done);
    if (NT_SUCCESS(st) && done != 1 + len) st = STATUS_DEVICE_PROTOCOL_ERROR;
    return st;
}

/* 0.3 VBUS reads: kind 0 = own USB-C target (VBS0), 1 = BAT0 charger, 2 = BAT0 gauge; whitelisted per kind. */
static NTSTATUS Q2qVRead(PQ2Q_CTX v, PQ2Q_CTX bat, ULONG kind, UCHAR reg, PUCHAR out, ULONG len)
{
    WDFIOTARGET t;
    if (!Q2qAllowedRole(1, kind, reg)) return STATUS_ACCESS_DENIED;
    if (kind == 0) t = (v && v->ConnCount > VCONN_USBC) ? v->Target[VCONN_USBC] : NULL;
    else if (!bat) return STATUS_DEVICE_NOT_READY;
    else if (kind == 1) t = bat->ConnCount > CONN_CHG ? bat->Target[CONN_CHG] : NULL;
    else t = bat->Target[CONN_FG];
    return t ? Q2qTargetRead(t, reg, out, len) : STATUS_DEVICE_NOT_READY;
}

static NTSTATUS Q2qReadRegs(PQ2Q_CTX c, ULONG conn, UCHAR reg, PUCHAR out, ULONG len)
{
    SPB_TRANSFER_LIST_AND_ENTRIES(2) seq;
    WDF_MEMORY_DESCRIPTOR in;
    WDF_REQUEST_SEND_OPTIONS opt;
    ULONG_PTR done = 0;
    UCHAR address = reg;
    NTSTATUS st;
    if (c->Role != 0 || conn >= c->ConnCount || !c->Target[conn] || len == 0 || len > 2 || !Q2qAllowed(conn, reg))
        return STATUS_ACCESS_DENIED;
    SPB_TRANSFER_LIST_INIT(&(seq.List), 2);
    seq.List.Transfers[0] = SPB_TRANSFER_LIST_ENTRY_INIT_SIMPLE(SpbTransferDirectionToDevice, 0, &address, 1);
    seq.List.Transfers[1] = SPB_TRANSFER_LIST_ENTRY_INIT_SIMPLE(SpbTransferDirectionFromDevice, 0, out, len);
    WDF_MEMORY_DESCRIPTOR_INIT_BUFFER(&in, &seq, sizeof(seq));
    WDF_REQUEST_SEND_OPTIONS_INIT(&opt, WDF_REQUEST_SEND_OPTION_TIMEOUT);
    WDF_REQUEST_SEND_OPTIONS_SET_TIMEOUT(&opt, WDF_REL_TIMEOUT_IN_MS(500));
    st = WdfIoTargetSendIoctlSynchronously(c->Target[conn], NULL, IOCTL_SPB_EXECUTE_SEQUENCE, &in, NULL, &opt, &done);
    if (NT_SUCCESS(st) && done != 1 + len) st = STATUS_DEVICE_PROTOCOL_ERROR;
    return st;
}

static NTSTATUS Q2qRead16(PQ2Q_CTX c, UCHAR reg, PUSHORT v)
{
    UCHAR b[2]; NTSTATUS st = Q2qReadRegs(c, CONN_FG, reg, b, 2);
    if (NT_SUCCESS(st)) *v = (USHORT)((b[1] << 8) | b[0]);   /* little endian, as max77705_bulk_read users */
    return st;
}

/* ---- 0.2 VBUS role ---- */
static NTSTATUS Q2qRead8(PQ2Q_CTX v, PQ2Q_CTX bat, ULONG kind, UCHAR reg, PUCHAR out) { return Q2qVRead(v, bat, kind, reg, out, 1); }

/* The ONLY bus write of the driver: VBUS role, charger connection, 2-byte [reg][value], and only the bits of
 * CNFG_06 3:2 (CHGPROT), CNFG_02 7:6 (OTG_ILIM), CNFG_00 3:0 (mode) may differ from the current value. */
static NTSTATUS Q2qChgWrite(PQ2Q_CTX c, PQ2Q_CTX bat, UCHAR reg, UCHAR value)
{
    SPB_TRANSFER_LIST seq;   /* one transfer: the list itself holds Transfers[1] */
    WDF_MEMORY_DESCRIPTOR in;
    WDF_REQUEST_SEND_OPTIONS opt;
    ULONG_PTR done = 0;
    UCHAR buf[2], cur, mask;
    NTSTATUS st;
    if (!bat || bat->ConnCount <= CONN_CHG || !bat->Target[CONN_CHG] || (c && (c->Role != 1 || c->Observe)))
        return STATUS_ACCESS_DENIED;   /* c == NULL: BAT0 switching the boost off on its own way out of D0 */
    if (reg == 0xBD) mask = 0x0C; else if (reg == 0xB9) mask = 0xFF; else if (reg == 0xB7) mask = 0x0F;   /* 0.3.18: B9 = OTG 7:6 + CHG_CC 5:0 */
    else if (reg == 0xC0) mask = 0x7F;   /* 0.3.12 ilim1: CHGIN_ILIM 6:0 only */
    else return STATUS_ACCESS_DENIED;
    if (!NT_SUCCESS(st = Q2qRead8(c, bat, 1, reg, &cur))) return st;
    if ((UCHAR)((cur ^ value) & ~mask)) return STATUS_ACCESS_DENIED;
    if (cur == value) return STATUS_SUCCESS;
    buf[0] = reg; buf[1] = value;
    SPB_TRANSFER_LIST_INIT(&seq, 1);
    seq.Transfers[0] = SPB_TRANSFER_LIST_ENTRY_INIT_SIMPLE(SpbTransferDirectionToDevice, 0, buf, 2);
    WDF_MEMORY_DESCRIPTOR_INIT_BUFFER(&in, &seq, sizeof(seq));
    WDF_REQUEST_SEND_OPTIONS_INIT(&opt, WDF_REQUEST_SEND_OPTION_TIMEOUT);
    WDF_REQUEST_SEND_OPTIONS_SET_TIMEOUT(&opt, WDF_REL_TIMEOUT_IN_MS(500));
    st = WdfIoTargetSendIoctlSynchronously(bat->Target[CONN_CHG], NULL, IOCTL_SPB_EXECUTE_SEQUENCE, &in, NULL, &opt, &done);
    if (NT_SUCCESS(st) && done != 2) st = STATUS_DEVICE_PROTOCOL_ERROR;
    return st;
}

static VOID Q2qVbusPublish(PQ2Q_CTX c)
{
    WDFKEY parent = NULL, live = NULL;
    DECLARE_CONST_UNICODE_STRING(name, L"Q2qLive");
    struct { PCWSTR n; ULONG v; } vals[] = {
        { L"CcStatus0", c->LastCc0 }, { L"CcStat", (ULONG)c->LastCc }, { L"ChgIntOk", c->LastIntOk },
        { L"Chgin", (ULONG)c->LastChgin }, { L"Cnfg00", c->LastCnfg00 }, { L"Soc_pct", (ULONG)c->LastSoc },
        { L"OtgOn", g_OtgOn }, { L"SavedMode", g_SavedMode }, { L"BatLinked", c->BatLinked }, { L"VbusOnCount", c->VbusOn },
        { L"VbusOffCount", c->VbusOff }, { L"Errors", c->VbusErrors }, { L"Observe", c->Observe },
        { L"CcStatus1", c->LastCc1 }, { L"SysMsg", c->LastSys }, { L"BcStatus", c->LastBc }, { L"OnTries", c->OnTries },
        { L"OffReason", c->OffReason }, { L"UsbcStatus1", c->LastUsbc1 }, { L"PdStatus0", c->LastPd0 }, { L"PdStatus1", c->LastPd1 },
        { L"SinkPolls", c->SinkPolls }, { L"SinkDfp", c->SinkDfp }, { L"SinkDrOn", c->SinkDrOn }, { L"SinkDrTx", c->SinkDrTx },
        { L"SinkDrTries", c->SinkDrTries }, { L"SinkDrBad", c->SinkDrBad }, { L"SinkOff", c->SinkOff }, { L"OpR37", c->OpR37 },
        { L"SinkIdTx", c->SinkIdTx }, { L"SinkIdN", c->SinkIdN }, { L"HrCount", c->HrCount }, { L"HrHold", c->HrHold },
        { L"CaseClosed", c->CaseClosed },
        { L"IlimOurs", c->IlimOurs }, { L"IlimSaved", c->IlimSaved }, { L"IlimHub", c->IlimHub }, { L"IlimRestore", c->IlimRestore },
        { L"OtgHi", c->OtgHi }, { L"OtgHiCount", c->OtgHiCount }, { L"OtgHiOff", c->OtgHiOff },
        { L"ChgInt", c->ChgInt }, { L"ChgIntAcc", c->ChgIntAcc }, { L"ChgIntN", c->ChgIntN }, { L"BypIN", c->BypIN },
        { L"ChginIN", c->ChginIN }, { L"AiclIN", c->AiclIN }, { L"Dtls00", c->Dtls00 }, { L"Dtls02", c->Dtls02 },
        { L"BypDtlsPolls", c->BypDtlsPolls },
        { L"CcOurs", c->CcOurs }, { L"CcSaved", c->CcSaved }, { L"CcSet", c->CcSet }, { L"CcRestore", c->CcRestore }, { L"CcOff", c->CcOff },
        { L"Cnfg09", c->LastCnfg09 }, { L"Cnfg02", c->LastCnfg02 }, { L"IlimSet", c->IlimSet }, { L"IlimOff", c->IlimOff },
        { L"PdMsgMask", c->PdMsgMask }, { L"PdMsgHist", c->PdMsgHist }, { L"PdEnterSeen", c->PdEnterSeen },
        { L"AltMode", c->AltMode }, { L"AltState", c->AltState }, { L"AltErr", c->AltErr }, { L"AltPin", c->AltPin },
        { L"AltCaps", c->AltCaps }, { L"AltStatus", c->AltStatus }, { L"AltHpd", c->AltHpd }, { L"AltHpdIrq", c->AltHpdIrq },
        { L"AltTx", c->AltTx }, { L"AltRxBad", c->AltRxBad }, { L"AltSvid", c->AltSvid }, { L"AltTries", c->AltTries },
        { L"AltResp0", c->AltResp0 }, { L"AltResp1", c->AltResp1 }, { L"AltResp2", c->AltResp2 },
        { L"Ini", c->Ini }, { L"IniErr", c->IniErr }, { L"MaskPre", c->MaskPre }, { L"MaskNow", c->MaskNow }, { L"OpR54", c->OpR54 },
        { L"OpR55", c->OpR55 }, { L"OpR06", c->OpR06 }, { L"ComUsbTx", c->ComUsbTx }, { L"IntNow", c->IntNow }, { L"IntLast", c->IntLast },
        { L"IntAcc", c->IntAcc }, { L"IntCount", c->IntCount }, { L"IntBad", c->IntBad }, { L"IdHdr", c->IdHdr }, { L"IdProd", c->IdProd },
        { L"AltSvids", c->AltSvids }, { L"AltPins", c->AltPins }, { L"PsrdySeen", c->PsrdySeen }, { L"AltKeep", c->AltKeep }, { L"FromSource", c->FromSource }, { L"RecoverCount", c->RecoverCount },
        { L"Lite", (ULONG)(c->LiteStable >= Q2Q_LITE_STABLE) }, { L"LiteOff", c->LiteOff }, { L"LiteWhy", c->LiteWhy },
        { L"PdoState", c->PdoState }, { L"PdoErr", c->PdoErr }, { L"PdoCaps", c->PdoCaps }, { L"PdoCur", c->PdoCur }, { L"PdoPos", c->PdoPos },
        { L"PdoMv", c->PdoMv }, { L"PdoMa", c->PdoMa }, { L"PdoIlim", c->PdoIlim }, { L"PdoOurs", c->PdoOurs }, { L"PdoIlimSaved", c->PdoIlimSaved },
        { L"PdoSet", c->PdoSet }, { L"PdoDrop", c->PdoDrop }, { L"PdoLost", c->PdoLost }, { L"PdoReqTx", c->PdoReqTx }, { L"PdoRes", c->PdoRes },
        { L"PdoReads", c->PdoReads }, { L"PdoOk", c->PdoOk }, { L"PdoHot", c->PdoHot }, { L"PdoOff", c->PdoOff },
        { L"Pdo1", c->Pdo[0] }, { L"Pdo2", c->Pdo[1] }, { L"Pdo3", c->Pdo[2] }, { L"Pdo4", c->Pdo[3] },
        { L"AltFastOff", c->AltFastOff }, { L"AltFastTicks", c->FastTicks }, { L"AltCcMs", c->AltCcMs }, { L"AltDfpMs", c->AltDfpMs },
        { L"AltIdMs", c->AltIdMs }, { L"AltCfgMs", c->AltCfgMs }, { L"AltHpdMs", c->AltHpdMs },
    };
    ULONG i;
    C_ASSERT(ARRAYSIZE(vals) <= ARRAYSIZE(((PQ2Q_CTX)0)->PubLast));
    /* 0.3.19 pubchg: no registry work when this poll changed nothing (rewritten once every 120 polls anyway) */
    if (c->PubN == ARRAYSIZE(vals) && c->PubSince < 120) {
        for (i = 0; i < ARRAYSIZE(vals) && c->PubLast[i] == vals[i].v; i++) { }
        if (i == ARRAYSIZE(vals)) { c->PubSince++; return; }
    }
    c->PubSince = 0;
    for (i = 0; i < ARRAYSIZE(vals); i++) c->PubLast[i] = vals[i].v;
    c->PubN = ARRAYSIZE(vals);
    if (!NT_SUCCESS(WdfDeviceOpenRegistryKey(c->Device, PLUGPLAY_REGKEY_DEVICE, KEY_CREATE_SUB_KEY,
                                              WDF_NO_OBJECT_ATTRIBUTES, &parent))) return;
    if (NT_SUCCESS(WdfRegistryCreateKey(parent, &name, KEY_SET_VALUE, REG_OPTION_VOLATILE, NULL,
                                        WDF_NO_OBJECT_ATTRIBUTES, &live))) {
        for (i = 0; i < ARRAYSIZE(vals); i++) {
            UNICODE_STRING vn;
            RtlInitUnicodeString(&vn, vals[i].n);
            WdfRegistryAssignULong(live, &vn, vals[i].v);
        }
        WdfRegistryClose(live);
    }
    WdfRegistryClose(parent);
}

/* Back to the saved mode (always safe to call; only acts while the boost is on). Caller holds g_BatMx and bat->Lock.
 * v = VBS0 context (counters) or NULL when BAT0 itself switches the boost off on its way out of D0. */
static VOID Q2qVbusOff(PQ2Q_CTX v, PQ2Q_CTX bat)
{
    UCHAR m;
    if (!g_OtgOn || !bat) return;
    if (NT_SUCCESS(Q2qRead8(v, bat, 1, 0xB7, &m)) &&
        NT_SUCCESS(Q2qChgWrite(NULL, bat, 0xB7, (UCHAR)((m & 0xF0) | g_SavedMode)))) {
        g_OtgOn = FALSE;
        if (v) v->VbusOff++;
    } else if (v) {
        v->VbusErrors++;
    }
}

/* 0.3.5/0.3.6: CHGIN_OK | WCIN_OK without the CHGIN_OK that our own boost produces */
static UCHAR Q2qExternalInputs(UCHAR intok, UCHAR cnfg00)
{
    UCHAR inputs = (UCHAR)(intok & 0x60);
    if ((cnfg00 & 0x0A) == 0x0A) inputs &= (UCHAR)~0x40;
    return inputs;
}

/* 0.3.6: is any USB device other than a root hub present? PASSIVE_LEVEL, no locks held. A failed query decides nothing. */
static NTSTATUS Q2qUsbDevicePresent(PBOOLEAN present)
{
    PWSTR list = NULL, p;
    NTSTATUS st = IoGetDeviceInterfaces(&g_UsbDeviceInterface, NULL, 0, &list);
    if (!NT_SUCCESS(st)) return st;
    *present = FALSE;
    for (p = list; p && *p; p += wcslen(p) + 1) {
        if (!wcsstr(p, L"ROOT_HUB") && !wcsstr(p, L"root_hub")) { *present = TRUE; break; }
    }
    if (list) ExFreePool(list);
    return STATUS_SUCCESS;
}

/* ---- 0.3.9 pdinit candidate: AP-side MAX77705 USB-C/PD init as Linux + DP alt-mode entry. OFF unless the gate is on. ---- */
#define Q2Q_ALT_STOPPED 15
#define Q2Q_ALT_RETRIES (c->AltFastOff ? 20u : 60u)   /* polls per step: 20 = 10 s at 500 ms (0.3.23); 0.3.24 hp: 60 with the 150 ms alt ticks */
static ULONG Q2qMs(VOID) { return (ULONG)(KeQueryInterruptTime() / 10000ULL); }   /* 0.3.24 hp */
#define Q2Q_INI_READY 4
#define Q2Q_INI_FAILED 5
/* 0.3.10 pdinit2: HPD follows the PD_INT Attention / DP Status bits once configured */
/* 0.3.11 pdinit3: gate on by default (Q2qAltOff), alt state kept across a power role swap to sink (AltKeep) */
static const UCHAR g_AltEnter[6] = { 0x48, 0x09, 0x04, 0x81, 0x01, 0xFF };
/* 0.3.15 sinkalt3: SET_VDM_REQ Discover Identity (DP_DISCOVER_IDENTITY, max77705_vdm_process_set_identity_req), DFP sink only */
static const UCHAR g_DiscId[6] = { 0x48, 0x09, 0x01, 0x80, 0x00, 0xFF };
static const UCHAR g_MaskReg[4] = { 0x0E, 0x0F, 0x10, 0x11 };    /* REG_UIC/CC/PD/VDM_INT_M, max77705.h:82-85 */
static const UCHAR g_MaskInit[4] = { 0x04, 0x20, 0x00, 0xF0 };   /* REG_*_INT_M_INIT, max77705.h:96-99 */

static BOOLEAN Q2qAltAllowed(const UCHAR *m, ULONG len)
{
    if (len == 2 && m[0] == 0x55 && m[1] == 0x03) return TRUE;   /* MAXIM_ENABLE_ALTERNATE_SRC_VDM */
    if (len == 2 && m[0] == 0x54 && m[1] == 0x00) return TRUE;   /* SAMSUNG_FACTORY_TEST 0 = disable auto VBUS */
    if (len == 2 && m[0] == 0x06 && m[1] == 0x09) return TRUE;   /* COMMAND_CONTROL1 = COM_USB (com_to_usb_ap) */
    if (len == 2 && m[0] == 0x37 && m[1] == 0x01) return TRUE;   /* 0.3.13: swap request, DR_Swap (opt-in, see Q2qAltStep) */
    if (len == 2 && m[0] == 0x4B && (m[1] == 0x01 || m[1] == 0x02 || m[1] == 0x03 || m[1] == 0x04 || m[1] == 0x06 || m[1] == 0x10 || m[1] == 0x11)) return TRUE;
    if (len == 1 && m[0] == 0x30) return TRUE;                                  /* 0.3.23: OPCODE_CURRENT_SRCCAP (read) */
    if (len == 2 && m[0] == 0x32 && m[1] >= 1 && m[1] <= 7) return TRUE;        /* 0.3.23: OPCODE_SRCCAP_REQUEST, PDO position */
    if (len == 6 && RtlCompareMemory(m, g_AltEnter, 6) == 6) return TRUE;
    if (len == 6 && RtlCompareMemory(m, g_DiscId, 6) == 6) return TRUE;   /* 0.3.15 */
    if (len == 10 && m[0] == 0x48 && m[1] == 0x0A && m[2] == 0x11 && m[3] == 0x81 && m[4] == 0x01 && m[5] == 0xFF && m[6] == 0x06 &&
        (m[7] == 0x04 || m[7] == 0x08 || m[7] == 0x10) && m[8] == 0x00 && m[9] == 0x00) return TRUE;
    return FALSE;
}

static NTSTATUS Q2qAltBusWrite(PQ2Q_CTX c, PUCHAR buf, ULONG len)
{
    SPB_TRANSFER_LIST seq;
    WDF_MEMORY_DESCRIPTOR in;
    WDF_REQUEST_SEND_OPTIONS opt;
    ULONG_PTR done = 0;
    NTSTATUS st;
    SPB_TRANSFER_LIST_INIT(&seq, 1);
    seq.Transfers[0] = SPB_TRANSFER_LIST_ENTRY_INIT_SIMPLE(SpbTransferDirectionToDevice, 0, buf, len);
    WDF_MEMORY_DESCRIPTOR_INIT_BUFFER(&in, &seq, sizeof(seq));
    WDF_REQUEST_SEND_OPTIONS_INIT(&opt, WDF_REQUEST_SEND_OPTION_TIMEOUT);
    WDF_REQUEST_SEND_OPTIONS_SET_TIMEOUT(&opt, WDF_REL_TIMEOUT_IN_MS(500));
    st = WdfIoTargetSendIoctlSynchronously(c->Target[VCONN_USBC], NULL, IOCTL_SPB_EXECUTE_SEQUENCE, &in, NULL, &opt, &done);
    if (NT_SUCCESS(st) && done != len) st = STATUS_DEVICE_PROTOCOL_ERROR;
    return st;
}

/* The only interrupt-mask writer: register i of g_MaskReg gets exactly g_MaskInit[i]. */
static NTSTATUS Q2qMaskWrite(PQ2Q_CTX c, ULONG i)
{
    UCHAR buf[2];
    if (i >= 4 || c->Role != 1 || c->AltMode != 1 || c->ConnCount <= VCONN_USBC || !c->Target[VCONN_USBC]) return STATUS_ACCESS_DENIED;
    buf[0] = g_MaskReg[i]; buf[1] = g_MaskInit[i];
    return Q2qAltBusWrite(c, buf, 2);
}

static ULONG Q2qMaskRead(PQ2Q_CTX c)
{
    UCHAR t;
    ULONG i, p = 0;
    for (i = 0; i < 4; i++) {
        if (!NT_SUCCESS(Q2qRead8(c, NULL, 0, g_MaskReg[i], &t))) return Q2Q_REG_FAILED;
        p |= (ULONG)t << (8 * i);
    }
    return p;
}

/* UIC_INT 0x02, CC_INT 0x03, PD_INT 0x04, VDM_INT 0x05 (clear-on-read), packed little endian. Gated polls only. */
static VOID Q2qIntRead(PQ2Q_CTX c)
{
    UCHAR t;
    ULONG i, p = 0;
    for (i = 0; i < 4; i++) {
        if (NT_SUCCESS(Q2qRead8(c, NULL, 0, (UCHAR)(0x02 + i), &t))) p |= (ULONG)t << (8 * i); else c->IntBad++;
    }
    c->IntNow = p;
    c->IntAcc |= p;
    if (p) { c->IntLast = p; c->IntCount++; }
}

/* The only mailbox writer of the driver. m[0] = opcode, m[1..] = data. */
static NTSTATUS Q2qAltSend(PQ2Q_CTX c, const UCHAR *m, ULONG len)
{
    UCHAR buf[11], end[2];
    NTSTATUS st;
    if (c->Role != 1 || c->AltMode != 1 || c->ConnCount <= VCONN_USBC || !c->Target[VCONN_USBC] || len > 10 || !Q2qAltAllowed(m, len)) {
        c->AltErr = 6; c->AltState = Q2Q_ALT_STOPPED;
        return STATUS_ACCESS_DENIED;
    }
    buf[0] = 0x21;
    RtlCopyMemory(buf + 1, m, len);
    end[0] = 0x41; end[1] = 0x00;
    st = Q2qAltBusWrite(c, buf, len + 1);
    if (NT_SUCCESS(st)) st = Q2qAltBusWrite(c, end, 2);
    if (!NT_SUCCESS(st)) { c->AltErr = 7; c->AltState = Q2Q_ALT_STOPPED; return st; }
    c->AltTx++;
    c->AltPendOp = m[0];
    c->AltPendId = (m[0] == 0x4B) ? m[1] : 0;
    return st;
}

/* Response block 0x51..: read only. */
static NTSTATUS Q2qAltReadResp(PQ2Q_CTX c, PUCHAR out, ULONG len)
{
    SPB_TRANSFER_LIST_AND_ENTRIES(2) seq;
    WDF_MEMORY_DESCRIPTOR in;
    WDF_REQUEST_SEND_OPTIONS opt;
    ULONG_PTR done = 0;
    UCHAR address = 0x51;
    NTSTATUS st;
    if (c->Role != 1 || c->ConnCount <= VCONN_USBC || !c->Target[VCONN_USBC] || len == 0 || len > 32) return STATUS_ACCESS_DENIED;
    SPB_TRANSFER_LIST_INIT(&(seq.List), 2);
    seq.List.Transfers[0] = SPB_TRANSFER_LIST_ENTRY_INIT_SIMPLE(SpbTransferDirectionToDevice, 0, &address, 1);
    seq.List.Transfers[1] = SPB_TRANSFER_LIST_ENTRY_INIT_SIMPLE(SpbTransferDirectionFromDevice, 0, out, len);
    WDF_MEMORY_DESCRIPTOR_INIT_BUFFER(&in, &seq, sizeof(seq));
    WDF_REQUEST_SEND_OPTIONS_INIT(&opt, WDF_REQUEST_SEND_OPTION_TIMEOUT);
    WDF_REQUEST_SEND_OPTIONS_SET_TIMEOUT(&opt, WDF_REL_TIMEOUT_IN_MS(500));
    st = WdfIoTargetSendIoctlSynchronously(c->Target[VCONN_USBC], NULL, IOCTL_SPB_EXECUTE_SEQUENCE, &in, NULL, &opt, &done);
    if (NT_SUCCESS(st) && done != 1 + len) st = STATUS_DEVICE_PROTOCOL_ERROR;
    return st;
}

static ULONG Q2qLe32(const UCHAR *p) { return (ULONG)p[0] | ((ULONG)p[1] << 8) | ((ULONG)p[2] << 16) | ((ULONG)p[3] << 24); }

static VOID Q2qAltGate(PQ2Q_CTX c)
{
    /* 0.3.11: on by default; off only with Device Parameters\Q2qAltOff = 1 */
    WDFKEY key;
    ULONG o = 0, v;
    DECLARE_CONST_UNICODE_STRING(name, L"Q2qAltOff");
    if (c->AltGatePolls++ % 8 != 0) return;
    if (NT_SUCCESS(WdfDeviceOpenRegistryKey(c->Device, PLUGPLAY_REGKEY_DEVICE, KEY_READ, WDF_NO_OBJECT_ATTRIBUTES, &key))) {
        if (!NT_SUCCESS(WdfRegistryQueryULong(key, &name, &o))) o = 0;
        WdfRegistryClose(key);
    }
    v = (o == 1) ? 0 : 1;
    {   /* 0.3.13 sinkalt1: Q2qSinkAltOff = 1 -> no sink path; Q2qSinkDrSwap = 1 -> DR_Swap requests allowed */
        ULONG so = 0, sd = 0;
        DECLARE_CONST_UNICODE_STRING(soName, L"Q2qSinkAltOff");
        DECLARE_CONST_UNICODE_STRING(sdName, L"Q2qSinkDrSwap");
        if (NT_SUCCESS(WdfDeviceOpenRegistryKey(c->Device, PLUGPLAY_REGKEY_DEVICE, KEY_READ, WDF_NO_OBJECT_ATTRIBUTES, &key))) {
            if (!NT_SUCCESS(WdfRegistryQueryULong(key, &soName, &so))) so = 0;
            if (!NT_SUCCESS(WdfRegistryQueryULong(key, &sdName, &sd))) sd = 0;
            WdfRegistryClose(key);
        }
        c->SinkOff = (so == 1) ? 1 : 0;
        c->SinkDrOn = (sd == 1 && !c->SinkDrBad) ? 1 : 0;
    }
    if (v != 1 && c->AltMode == 1) {   /* switched off: back to the 0.3.7 behaviour, nothing is sent to undo it */
        c->AltWant = 0; c->AltState = 0; c->AltPendOp = 0; c->AltHpd = 0; c->AltStable = 0; c->AltTries = 0; c->Ini = 0; c->ComUsbSent = 0; c->IdDone = 0; c->AltKeep = 0;
    }
    c->AltMode = v;
}

static VOID Q2qAltStop(PQ2Q_CTX c, ULONG err) { c->AltErr = err; c->AltState = Q2Q_ALT_STOPPED; c->AltPendOp = 0; }

static VOID Q2qAltRequest(PQ2Q_CTX c, UCHAR id)
{
    UCHAR m[2];
    m[0] = 0x4B; m[1] = id;
    (VOID)Q2qAltSend(c, m, 2);
}

/* max77705_vdm_dp_select_pin restricted to C/D/E: multi-function preferred -> D, C, E; else C, E, D. Returns the Configure pin byte. */
static UCHAR Q2qAltPickPin(ULONG pins, ULONG status)
{
    if (status & 0x10) return (pins & 0x08) ? 0x08 : (pins & 0x04) ? 0x04 : (pins & 0x10) ? 0x10 : 0;
    return (pins & 0x04) ? 0x04 : (pins & 0x10) ? 0x10 : (pins & 0x08) ? 0x08 : 0;
}

/* ---- 0.3.23 pd9v: PD sink voltage as Android (max77705_check_pdo / max77705_current_pdo / max77705_select_pdo, sec_battery) ---- */
#define Q2Q_PDO_CAPS 1      /* OPCODE_CURRENT_SRCCAP (0x30) sent */
#define Q2Q_PDO_REQ 2       /* OPCODE_SRCCAP_REQUEST (0x32) sent */
#define Q2Q_PDO_WAIT 3      /* request sent to the partner: wait for the new contract */
#define Q2Q_PDO_VERIFY 4    /* 0x30 sent again: is the selected PDO the current one? */
#define Q2Q_PDO_ACTIVE 5    /* contract on the selected PDO: CHGIN_ILIM wanted (written in the charger block of the poll) */
#define Q2Q_PDO_DONE 6      /* nothing more on this attach */
#define Q2Q_PDO_MAX_MV 9000         /* q2q DT battery,max_input_voltage (Samsung AVAILABLE_VOLTAGE) */
#define Q2Q_PDO_POWER_MW 15000      /* q2q DT battery,pd_charging_charge_power: fixed-PDO input power */
#define Q2Q_PDO_MAX_MA 3000         /* q2q DT battery,max_input_current */
#define Q2Q_PDO_REQS 2              /* 0x32 requests per attach */
#define Q2Q_PDO_READS 8             /* capability reads per attach (from the idle state) */
#define Q2Q_PDO_RECHECK 20          /* ACTIVE: 0x30 every 20 polls (10 s) */
#define Q2Q_PDO_HOT 450             /* BAT0 thermistor, 0.1 C: give the raise back */
#define Q2Q_PDO_COOL 420            /* raise only below this */
#ifndef Q2Q_TEMP_NONE
#define Q2Q_TEMP_NONE ((LONG)0x80000000)   /* the same definition as the 0.3.20 btemp block further down */
#endif

/* r = response of 0x30: r[0] opcode, r[1] = current position << 3 | number of PDOs, PDOs little endian from r[2] (32 bytes read).
 * Returns the position (1-based) of the highest fixed PDO above 5 V and up to Q2Q_PDO_MAX_MV with >= 500 mA, 0 = none. */
static ULONG Q2qPdoPick(const UCHAR *r, ULONG *cur, ULONG *mv, ULONG *ma)
{
    ULONG n = r[1] & 7, i, best = 0, bmv = 0, bma = 0;
    *cur = (r[1] >> 3) & 7;
    for (i = 0; i < n; i++) {
        ULONG p = (ULONG)r[2 + 4 * i] | ((ULONG)r[3 + 4 * i] << 8) | ((ULONG)r[4 + 4 * i] << 16) | ((ULONG)r[5 + 4 * i] << 24);
        ULONG v = ((p >> 10) & 0x3FF) * 50, a = (p & 0x3FF) * 10;
        if ((p >> 30) != 0) continue;   /* fixed supply only: no battery, variable or programmable (PPS) PDO */
        if (v > 5000 && v <= Q2Q_PDO_MAX_MV && a >= 500 && v > bmv) { best = i + 1; bmv = v; bma = a; }
    }
    *mv = bmv; *ma = bma;
    return best;
}

/* CHGIN_ILIM code (CNFG_09 6:0) for a fixed PDO: min(PDO mA, 15000 mW / V, 3000 mA), max77705_set_input_current (mA / 25 - 1) */
static ULONG Q2qPdoIlimCode(ULONG mv, ULONG ma)
{
    ULONG lim;
    if (mv == 0) return 0;
    lim = Q2Q_PDO_POWER_MW * 1000 / mv;
    if (ma < lim) lim = ma;
    if (lim > Q2Q_PDO_MAX_MA) lim = Q2Q_PDO_MAX_MA;
    return (lim >= 100) ? lim / 25 - 1 : 0;
}

/* A PDO mailbox write that fails must not stop the alt machine (Q2qAltSend stops it on a failed alt write). */
static BOOLEAN Q2qPdoSend(PQ2Q_CTX c, UCHAR op, UCHAR arg)
{
    UCHAR m[2];
    ULONG s = c->AltState, e = c->AltErr;
    m[0] = op; m[1] = arg;
    if (NT_SUCCESS(Q2qAltSend(c, m, (op == 0x30) ? 1 : 2))) { if (op == 0x32) c->PdoReqTx++; return TRUE; }
    c->AltState = s; c->AltErr = e; c->AltPendOp = 0;
    c->PdoIlim = 0; c->PdoErr = 7; c->PdoState = Q2Q_PDO_DONE;
    return FALSE;
}

/* One PDO step per poll, before the alt steps. TRUE = a mailbox write was made (the alt machine waits for the next poll). */
static BOOLEAN Q2qPdoStep(PQ2Q_CTX c, UCHAR op, BOOLEAN got, const UCHAR *r, BOOLEAN sinkPd, BOOLEAN sinkDfp)
{
    ULONG cur = 0, mv = 0, ma = 0, pos;
    BOOLEAN settled;
    if (c->LastCc != 1 || g_OtgOn) {   /* not a sink: the next attach starts over */
        c->PdoState = 0; c->PdoIlim = 0; c->PdoReads = 0; c->PdoReqN = 0; c->PdoWait = 0; c->PdoHold = 0; c->PdoCheck = 0;
        return FALSE;
    }
    if (c->AltState == 8) {   /* keep the alt machine's HPD requests: its case 8 reads the same IntNow bits (OR is idempotent) */
        if (c->IntNow & (0x10u << 16)) c->AltWant |= 1;
        if (c->IntNow & (0x04u << 16)) c->AltWant |= 2;
    }
    if (got && op == 0x30) {
        c->PdoCaps = r[1];
        c->Pdo[0] = Q2qLe32(r + 2); c->Pdo[1] = Q2qLe32(r + 6); c->Pdo[2] = Q2qLe32(r + 10); c->Pdo[3] = Q2qLe32(r + 14);
    }
    if (got && op == 0x32) c->PdoRes = r[1];
    if (c->PdoState >= Q2Q_PDO_REQ && c->PdoState <= Q2Q_PDO_ACTIVE && c->HrCount != c->PdoHr) {
        c->PdoIlim = 0; c->PdoErr = 4; c->PdoState = Q2Q_PDO_DONE;   /* hard reset: the 5 V contract it ends in is the source's */
        return FALSE;
    }
    switch (c->PdoState) {
    case 0:
        if (c->PdoHold) { c->PdoHold--; return FALSE; }
        settled = (BOOLEAN)(sinkPd && c->SinkPolls >= 6 && !c->HrHold &&
                            (!(sinkDfp || c->AltKeep) || (c->AltState == 8 && (c->AltHpd || c->AltFastOff || Q2qMs() - c->AltCfgMs >= 6000)) ||   /* 0.3.25: after HPD */
                             c->AltState == Q2Q_ALT_STOPPED || c->SinkPolls >= 120));
        if (c->PdoOff || !settled || c->AltWant) return FALSE;
        if (c->PdoReads >= Q2Q_PDO_READS) { c->PdoErr = 5; c->PdoState = Q2Q_PDO_DONE; return FALSE; }
        c->PdoReads++;
        if (Q2qPdoSend(c, 0x30, 0)) { c->PdoState = Q2Q_PDO_CAPS; return TRUE; }
        return FALSE;
    case Q2Q_PDO_CAPS:
        if (op != 0x30 || !got) { c->PdoErr = 1; c->PdoState = 0; c->PdoHold = 4; return FALSE; }
        pos = Q2qPdoPick(r, &cur, &mv, &ma);
        c->PdoCur = cur;
        if (!pos) { c->PdoErr = 2; c->PdoState = Q2Q_PDO_DONE; return FALSE; }   /* no fixed PDO above 5 V up to 9 V */
        c->PdoPos = pos; c->PdoMv = mv; c->PdoMa = ma;
        if (cur == pos) {
            c->PdoIlim = Q2qPdoIlimCode(mv, ma); c->PdoHr = c->HrCount; c->PdoPd0 = c->LastPd0; c->PdoCheck = 0; c->PdoOk++;
            c->PdoState = Q2Q_PDO_ACTIVE;
            return FALSE;
        }
        if (c->PdoReqN >= Q2Q_PDO_REQS) { c->PdoErr = 3; c->PdoState = Q2Q_PDO_DONE; return FALSE; }
        if (!sinkPd || c->AltWant || c->PdoOff) { c->PdoState = 0; c->PdoHold = 2; return FALSE; }
        c->PdoReqN++; c->PdoHr = c->HrCount;
        if (Q2qPdoSend(c, 0x32, (UCHAR)pos)) { c->PdoState = Q2Q_PDO_REQ; return TRUE; }
        return FALSE;
    case Q2Q_PDO_REQ:
        if (op != 0x32 || !got) { c->PdoErr = 1; c->PdoState = 0; c->PdoHold = 4; return FALSE; }
        if (r[1] == 0x00) { c->PdoWait = 0; c->PdoState = Q2Q_PDO_WAIT; }
        else if (r[1] == 0xFE || r[1] == 0xFF) { c->PdoState = 0; c->PdoHold = 4; }   /* SinkTxNg / not ready: as Android, again later */
        else { c->PdoErr = 8; c->PdoState = Q2Q_PDO_DONE; }
        return FALSE;
    case Q2Q_PDO_WAIT:   /* Accept + PS_RDY: tSrcTransition + tPSTransition < 1 s */
        if (++c->PdoWait < 3 || (!sinkPd && c->PdoWait < 12) || c->AltWant) return FALSE;
        if (Q2qPdoSend(c, 0x30, 0)) { c->PdoState = Q2Q_PDO_VERIFY; return TRUE; }
        return FALSE;
    case Q2Q_PDO_VERIFY:
        if (op != 0x30 || !got) { c->PdoIlim = 0; c->PdoErr = 1; c->PdoState = 0; c->PdoHold = 2; return FALSE; }
        (VOID)Q2qPdoPick(r, &cur, &mv, &ma);
        c->PdoCur = cur;
        if (cur != c->PdoPos || !c->PdoMv) { c->PdoIlim = 0; c->PdoErr = 9; c->PdoState = 0; c->PdoHold = 2; return FALSE; }
        c->PdoIlim = Q2qPdoIlimCode(c->PdoMv, c->PdoMa); c->PdoPd0 = c->LastPd0; c->PdoCheck = 0; c->PdoOk++;
        c->PdoState = Q2Q_PDO_ACTIVE;
        return FALSE;
    case Q2Q_PDO_ACTIVE:
        if (!sinkPd || c->PdoOff) { c->PdoIlim = 0; c->PdoErr = 6; c->PdoState = 0; c->PdoHold = 4; return FALSE; }
        if (c->LastPd0 != c->PdoPd0) {
            c->PdoPd0 = c->LastPd0;
            if (c->LastPd0 == 0x0B || c->LastPd0 == 0x01) {   /* new Source_Capabilities / PS_RDY: a new contract, check it first */
                c->PdoIlim = 0; c->PdoErr = 10; c->PdoState = 0; c->PdoHold = 1;
                return FALSE;
            }
        }
        if (++c->PdoCheck >= Q2Q_PDO_RECHECK && !c->AltWant) {
            c->PdoCheck = 0;
            if (Q2qPdoSend(c, 0x30, 0)) { c->PdoState = Q2Q_PDO_VERIFY; return TRUE; }
        }
        return FALSE;
    default:
        return FALSE;
    }
}

/* One step per 500 ms poll: interrupts, the response of the previous request (if any), then at most one write. PASSIVE_LEVEL, no lock. */
static VOID Q2qAltStep(PQ2Q_CTX c, BOOLEAN attach)
{
    UCHAR r[32], m[10], op, id;
    ULONG hdr = 0, vdo = 0, cmd = 0, type = 0, svid = 0, i, pins;
    BOOLEAN ready, got = FALSE, sinkPd, sinkDfp;   /* 0.3.13 */
    RtlZeroMemory(r, sizeof(r));
    Q2qAltGate(c);
    if (c->AltMode != 1) return;
    Q2qIntRead(c);
    op = c->AltPendOp; id = c->AltPendId;
    if (op) {
        c->AltPendOp = 0;
        if (!NT_SUCCESS(Q2qAltReadResp(c, r, (op == 0x30) ? 31 : (op == 0x4B && (id == 0x01 || id == 0x02)) ? 20 : 12))) {
            c->AltRxBad++;
        } else {
            c->AltResp0 = Q2qLe32(r); c->AltResp1 = Q2qLe32(r + 4); c->AltResp2 = Q2qLe32(r + 8);
            got = (BOOLEAN)(r[0] == op && (op != 0x4B || r[1] == id));
            if (!got) c->AltRxBad++;
            hdr = Q2qLe32(r + 4); vdo = Q2qLe32(r + 8);
            cmd = hdr & 0x1F; type = (hdr >> 6) & 3; svid = hdr >> 16;
            if (op == 0x54) c->OpR54 = c->AltResp0;
            else if (op == 0x55) c->OpR55 = c->AltResp0;
            else if (op == 0x06) c->OpR06 = c->AltResp0;
            else if (op == 0x37) c->OpR37 = c->AltResp0;   /* 0.3.13 */
            if (got && op == 0x4B && id == 0x01 && cmd == 1 && type == 1) { c->IdHdr = vdo; c->IdProd = Q2qLe32(r + 16); }
            if (got && op == 0x4B && id == 0x02 && cmd == 2 && type == 1) c->AltSvids = vdo;
        }
    }
    if (c->Ini == Q2Q_INI_FAILED) return;
    if (c->Ini < Q2Q_INI_READY) {          /* Linux SYSMSG_BOOT_POR / probe order, without the CCIC reset; one step per poll */
        switch (c->Ini) {
        case 0:
            c->MaskPre = Q2qMaskRead(c);
            for (i = 0; i < 4; i++) if (!NT_SUCCESS(Q2qMaskWrite(c, i))) { c->IniErr = 0x10 + i; c->Ini = Q2Q_INI_FAILED; break; }
            c->MaskNow = Q2qMaskRead(c);
            if (c->Ini != Q2Q_INI_FAILED) c->Ini = 1;
            break;
        case 1:
            m[0] = 0x54; m[1] = 0x00;
            if (NT_SUCCESS(Q2qAltSend(c, m, 2))) c->Ini = 2; else { c->IniErr = 0x21; c->Ini = Q2Q_INI_FAILED; }
            break;
        case 2:
            m[0] = 0x55; m[1] = 0x03;
            if (NT_SUCCESS(Q2qAltSend(c, m, 2))) c->Ini = 3; else { c->IniErr = 0x22; c->Ini = Q2Q_INI_FAILED; }
            break;
        default:   /* 3: the 55 03 response was read above */
            c->Ini = Q2Q_INI_READY; c->AltState = 1;
            break;
        }
        return;
    }
    /* 0.3.11 fix 2: configured + source -> sink without an unplug poll = power role swap (charger on the hub): keep the alt state */
    if (c->AltState == 8 && c->LastCc == 1 && (c->AltCcPrev == 2 || c->AltKeep)) c->AltKeep = 1;
    else if (c->LastCc != 1) c->AltKeep = 0;
    c->AltCcPrev = c->LastCc;
    /* 0.3.15 sinkalt3: PD hard reset (PD_STATUS0 0x16 received / 0x19 sent) -> sequence back to state 1, held 10 polls (5 s).
     * sk1: with the charger just unplugged the hub hard-reset right after Configure twice; the restart 1.5 s later failed too. */
    if ((c->LastPd0 == 0x16 || c->LastPd0 == 0x19) && c->PrevPd0 != c->LastPd0) {   /* 0.3.24 hp: not before the first request */
        c->HrCount++; c->HrHold = (!c->AltFastOff && c->AltState <= 1 && !c->SinkIdN && !c->IdDone) ? 0 : 10; c->AltKeep = 0;
    }
    c->PrevPd0 = c->LastPd0;
    /* 0.3.13 sinkalt1: PD sink with an explicit contract (PSRDY); DFP = data role bit 7 of PD_STATUS1.
     * 0.3.14 sinkalt2: bit 6 is NOT the power role (h4d10: 0xD7 as sink, 0x47 / 0xC7 detached); sink = CcStat 1 + boost off. */
    sinkPd = (BOOLEAN)(!c->SinkOff && c->LastCc == 1 && !g_OtgOn && c->LastPd1 != Q2Q_REG_FAILED && (c->LastPd1 & 0x10));
    if (!sinkPd) { c->SinkPolls = 0; c->SinkDrTries = 0; c->SinkIdN = 0; }
    else if (c->SinkPolls < 100000) c->SinkPolls++;
    if (c->SinkDrTx && c->LastPd1 != Q2Q_REG_FAILED && (c->LastPd1 & 0x10) && (c->LastPd1 & 0x40) && !(c->LastPd1 & 0x80)) { c->SinkDrBad = 1; c->SinkDrOn = 0; }
    sinkDfp = (BOOLEAN)(sinkPd && (c->LastPd1 & 0x80));
    if (sinkDfp && !c->SinkDfp) { c->AltDfpMs = Q2qMs(); c->AltIdMs = 0; c->AltCfgMs = 0; c->AltHpdMs = 0; }   /* 0.3.24 hp */
    if (!sinkDfp) c->FastTicks = 0;
    c->SinkDfp = sinkDfp ? 1 : 0;
    if (Q2qPdoStep(c, op, got, r, sinkPd, sinkDfp)) return;   /* 0.3.23 pd9v: a PDO mailbox write this poll */
    if (sinkPd && !sinkDfp && !c->AltKeep && c->SinkDrOn && !c->SinkDrBad && c->SinkPolls >= 6 && (c->SinkPolls % 6) == 0 && c->SinkDrTries < 3) {
        m[0] = 0x37; m[1] = 0x01;
        c->SinkDrTries++;
        if (NT_SUCCESS(Q2qAltSend(c, m, 2))) c->SinkDrTx++;
        return;
    }
    if (!attach && !c->AltKeep && !sinkDfp) { c->ComUsbSent = 0; c->PsrdySeen = 0; }
    else if (c->LastPd0 == 0x04 || (c->LastPd0 >= 0x61 && c->LastPd0 <= 0x68)) c->PsrdySeen = 1;
    if (attach && g_OtgOn && !c->ComUsbSent) {          /* as com_to_usb_ap on DFP attach, once per attach */
        m[0] = 0x06; m[1] = 0x09;
        c->ComUsbSent = 1;
        if (NT_SUCCESS(Q2qAltSend(c, m, 2))) c->ComUsbTx++;
        return;
    }
    if (sinkDfp && !c->AltKeep && !c->ComUsbSent) {     /* 0.3.13: the same com_to_usb_ap once, as DFP sink */
        m[0] = 0x06; m[1] = 0x09;
        c->ComUsbSent = 1;
        if (NT_SUCCESS(Q2qAltSend(c, m, 2))) c->ComUsbTx++;
        return;
    }
    if (c->AltState == 0) c->AltState = 1;   /* the gate was switched off and on again */
    ready = (BOOLEAN)(c->AltKeep || (sinkDfp && c->ComUsbSent && c->SinkPolls >= (c->AltFastOff ? 4u : 2u)) || (attach && g_OtgOn && c->ComUsbSent &&   /* 0.3.13: + DFP sink */
                      (c->PsrdySeen || (c->LastPd1 != Q2Q_REG_FAILED && (c->LastPd1 & 0x10)))));
    if (!ready) {
        if (c->AltState != 0) c->AltState = 1;      /* idle again; a stopped machine restarts on the next attach */
        c->AltStable = 0; c->AltTries = 0; c->AltHpd = 0; c->AltPin = 0; c->AltSvid = 0; c->AltFlip = 0; c->IdDone = 0; c->AltWant = 0;   /* AltErr stays until the next attach */
        return;
    }
    if (c->HrHold) {   /* 0.3.15: after a hard reset, wait; then the whole sequence again (a stopped one too) */
        if (!c->FastTick) c->HrHold--;   /* 0.3.24 hp: 500 ms polls only */ c->AltState = 1; c->AltStable = 0; c->AltTries = 0; c->AltHpd = 0; c->AltPin = 0; c->AltSvid = 0;
        c->AltFlip = 0; c->IdDone = 0; c->AltWant = 0; c->SinkIdN = 0;
        return;
    }
    if (c->AltState == Q2Q_ALT_STOPPED) return;
    if (c->AltStable < (c->AltFastOff ? 4u : 1u)) { c->AltStable++; c->AltErr = 0; return; }   /* 0.3.24 hp: 1 */
    switch (c->AltState) {
    case 1:     /* Discover Identity (telemetry only, up to 4 tries), then the stored Discover SVIDs response: is 0xFF01 there? */
        /* 0.3.15 sinkalt3: as a DFP SINK the firmware does not start discovery (sk1: VDM_INT 0, no SVIDs ACK in 21 reads); Linux
         * sends the Discover Identity request 300 ms after becoming DFP as sink (max77705_pd.c -> send_identity_work). */
        if (c->SinkDfp && !c->AltKeep && c->SinkIdN == 0) {
            c->AltIdMs = Q2qMs();   /* 0.3.24 hp */
            RtlCopyMemory(m, g_DiscId, 6);
            c->SinkIdN++; c->AltTries = 0; c->IdDone = 0;
            if (NT_SUCCESS(Q2qAltSend(c, m, 6))) c->SinkIdTx++;
            break;
        }
        if (!c->IdDone) {
            if ((got && op == 0x4B && id == 0x01) || ++c->AltTries > 4) { c->IdDone = 1; c->AltTries = 0; }
            else { Q2qAltRequest(c, 0x01); break; }
        }
        if (got && id == 0x02 && cmd == 2 && type == 1) {
            for (i = 8; i + 1 < 20; i += 2) if (r[i] == 0x01 && r[i + 1] == 0xFF) { c->AltSvid = 0xFF01; break; }
            if (c->AltSvid == 0xFF01) { c->AltState = 2; c->AltTries = 0; Q2qAltRequest(c, 0x03); break; }
        }
        if (++c->AltTries > Q2Q_ALT_RETRIES) {
            if (c->SinkDfp && !c->AltKeep && c->SinkIdN < 3) {   /* 0.3.15: up to 3 Discover Identity requests per sink attach */
                RtlCopyMemory(m, g_DiscId, 6);
                c->SinkIdN++; c->AltTries = 0; c->IdDone = 0;
                if (NT_SUCCESS(Q2qAltSend(c, m, 6))) c->SinkIdTx++;
                break;
            }
            Q2qAltStop(c, 1); break;
        }
        Q2qAltRequest(c, 0x02);
        break;
    case 2:     /* stored Discover Modes response of SVID 0xFF01: pin assignments (max77705_vdm_process_discover_mode) */
        if (got && id == 0x03 && cmd == 3 && type == 1 && svid == 0xFF01) {
            ULONG cap = vdo & 3, receptacle = (vdo >> 6) & 1;
            c->AltCaps = vdo;
            /* UFP_D capable (1) or both (3): a receptacle lists its pins as UFP_D, a plug (captive cable) as DFP_D; DFP_D only (2) is refused */
            pins = (cap == 1 || cap == 3) ? (receptacle ? ((vdo >> 16) & 0xFF) : ((vdo >> 8) & 0xFF)) : 0;
            c->AltPins = pins;
            if (!(pins & 0x1C)) { Q2qAltStop(c, 2); break; }
            c->AltState = 3; c->AltTries = 0;
            RtlCopyMemory(m, g_AltEnter, 6);
            if (NT_SUCCESS(Q2qAltSend(c, m, 6))) c->AltState = 4;
            break;
        }
        if (++c->AltTries > Q2Q_ALT_RETRIES) { Q2qAltStop(c, 2); break; }
        Q2qAltRequest(c, 0x03);
        break;
    case 4:     /* Enter Mode sent: wait for the stored Enter Mode response */
        if (got && id == 0x04 && cmd == 4 && svid == 0xFF01) {
            if (type == 1) { c->AltState = 5; c->AltTries = 0; Q2qAltRequest(c, 0x10); break; }
            if (type == 2) { Q2qAltStop(c, 3); break; }
        }
        if (++c->AltTries > Q2Q_ALT_RETRIES) { Q2qAltStop(c, 3); break; }
        Q2qAltRequest(c, 0x04);
        break;
    case 5:     /* DP Status Update or Attention with Port_Connected != 0, then the pin and Configure (max77705_vdm_dp_status_update) */
        if (got && (id == 0x10 || id == 0x06) && svid == 0xFF01 && type != 2 && (vdo & 3) != 0) {
            c->AltStatus = vdo; c->AltHpd = (vdo >> 7) & 1;
            if (c->AltHpd && !c->AltHpdMs) c->AltHpdMs = Q2qMs();   /* 0.3.24 hp */
            c->AltPin = Q2qAltPickPin(c->AltPins, vdo);
            if (!c->AltPin) { Q2qAltStop(c, 2); break; }
            c->AltState = 6; c->AltTries = 0;
            m[0] = 0x48; m[1] = 0x0A; m[2] = 0x11; m[3] = 0x81; m[4] = 0x01; m[5] = 0xFF; m[6] = 0x06; m[7] = (UCHAR)c->AltPin; m[8] = 0; m[9] = 0;
            if (NT_SUCCESS(Q2qAltSend(c, m, 10))) c->AltState = 7;
            break;
        }
        if (++c->AltTries > 2 * Q2Q_ALT_RETRIES) { Q2qAltStop(c, 4); break; }
        c->AltFlip ^= 1;
        Q2qAltRequest(c, c->AltFlip ? 0x06 : 0x10);
        break;
    case 7:     /* Configure sent: wait for the stored DP Configure response */
        if (got && id == 0x11 && cmd == 0x11 && svid == 0xFF01) {
            if (type == 1) { c->AltState = 8; c->AltTries = 0; c->AltCfgMs = Q2qMs(); Q2qAltRequest(c, 0x06); break; }   /* 0.3.24 hp: time */
            if (type == 2) { Q2qAltStop(c, 5); break; }
        }
        if (++c->AltTries > Q2Q_ALT_RETRIES) { Q2qAltStop(c, 5); break; }
        Q2qAltRequest(c, 0x11);
        break;
    case 8:     /* 0.3.10: configured. HPD latched from the latest stored Attention / DP Status VDO (HPD_State bit 7, HPD_Interrupt bit 8);
                 * a response is read only after its PD_INT bit (Attention bit 4, DP Status Update bit 2), one per poll, Attention first. */
        if (got && (id == 0x10 || id == 0x06) && svid == 0xFF01 && type != 2 && (vdo & 3) != 0) {
            if (vdo & 0x100) c->AltHpdIrq++;
            c->AltStatus = vdo; c->AltHpd = (vdo >> 7) & 1;
            if (c->AltHpd && !c->AltHpdMs) c->AltHpdMs = Q2qMs();   /* 0.3.24 hp */
        }
        if (c->IntNow & (0x10u << 16)) c->AltWant |= 1;
        if (c->IntNow & (0x04u << 16)) c->AltWant |= 2;
        if (c->AltWant & 1) { c->AltWant &= ~1; Q2qAltRequest(c, 0x06); }
        else if (c->AltWant & 2) { c->AltWant &= ~2; Q2qAltRequest(c, 0x10); }
        break;
    default:
        break;
    }
}

static VOID Q2qVbusPoll(PQ2Q_CTX c)
{
    UCHAR cc0, intok, cnfg00, c06, c02, after, t, inputs;
    USHORT socw;
    LONG cc, chgin, soc = -1;
    ULONG pin;
    BOOLEAN attach, present = FALSE, recycle = FALSE;
    PQ2Q_CTX bat;
    ULONG liteErr0;
    {   /* 0.3.15: cover-case hall = TLMM gpio26 IN (active low = case closed), READ ONLY (PAGE_READONLY), the pin and convention
         * of the miniport's wddm120 poll; published as Q2qLive CaseClosed (0 open, 1 closed, 0xFFFFFFFF not mapped) for q2qfold */
        PHYSICAL_ADDRESS hpa;
        if (!c->HallVa && !c->HallMapTried) {
            c->HallMapTried = 1; hpa.QuadPart = 0x0F11A000LL;
            c->HallVa = (volatile ULONG *)MmMapIoSpaceEx(hpa, 0x10, PAGE_READONLY | PAGE_NOCACHE);
        }
        c->CaseClosed = c->HallVa ? ((READ_REGISTER_ULONG(c->HallVa + 1) & 1U) ? 0UL : 1UL) : 0xFFFFFFFFUL;
    }
    if (!NT_SUCCESS(Q2qRead8(c, NULL, 0, 0x0A, &cc0))) {   /* own USB-C target */
        c->VbusErrors++;
        c->LiteStable = 0;
        Q2qVbusPublish(c);
        return;
    }
    /* 0.3.22 lite: the port was quiet for Q2Q_LITE_STABLE full polls and CC_STATUS0 did not change: nothing else is read on
     * this tick (hall above, as always). Any CC change runs the full poll now; one full poll every Q2Q_LITE_FULL_EVERY ticks. */
    if (c->LiteStable >= Q2Q_LITE_STABLE && !c->LiteOff && cc0 == c->LastCc0 && ++c->LiteTicks < Q2Q_LITE_FULL_EVERY) {
        Q2qVbusPublish(c);
        return;
    }
    c->LiteTicks = 0;
    liteErr0 = c->VbusErrors;
    c->LastCc0 = cc0;
    cc = cc0 & 7;
    if (cc != 0 && c->LastCc == 0) c->AltCcMs = Q2qMs();   /* 0.3.24 hp: CC attach */
    c->LastCc = cc;
    /* 0.3.2: read-only telemetry; a failed read is published as such and decides nothing */
    c->LastCc1 = NT_SUCCESS(Q2qRead8(c, NULL, 0, 0x0B, &t)) ? t : Q2Q_REG_FAILED;
    c->LastSys = NT_SUCCESS(Q2qRead8(c, NULL, 0, 0x07, &t)) ? t : Q2Q_REG_FAILED;
    c->LastBc = NT_SUCCESS(Q2qRead8(c, NULL, 0, 0x08, &t)) ? t : Q2Q_REG_FAILED;
    /* 0.3.7 pdstat: read-only PD/alt-mode status telemetry; decides nothing */
    c->LastUsbc1 = NT_SUCCESS(Q2qRead8(c, NULL, 0, 0x06, &t)) ? t : Q2Q_REG_FAILED;
    c->LastPd1 = NT_SUCCESS(Q2qRead8(c, NULL, 0, 0x0D, &t)) ? t : Q2Q_REG_FAILED;
    if (c->LastPd1 != Q2Q_REG_FAILED && (c->LastPd1 & 0x20)) c->PdEnterSeen = 1;
    if (NT_SUCCESS(Q2qRead8(c, NULL, 0, 0x0C, &t))) {
        if (t != (c->PdMsgHist & 0xFF) || c->LastPd0 == Q2Q_REG_FAILED) c->PdMsgHist = (c->PdMsgHist << 8) | t;
        if (t >= 0x61 && t <= 0x68) c->PdMsgMask |= 1u << (t - 0x61);
        else if (t != 0) c->PdMsgMask |= 0x80000000u;
        c->LastPd0 = t;
    } else c->LastPd0 = Q2Q_REG_FAILED;
    /* 0.3.9 pdinit: after the telemetry, before any lock; decides nothing about the boost */
    Q2qAltStep(c, (BOOLEAN)(cc == 2 || (cc == 0 && (cc0 & 0x08) && (((cc0 >> 6) & 3) == 1 || ((cc0 >> 6) & 3) == 2))));
    if (c->FastTick) { Q2qVbusPublish(c); return; }   /* 0.3.24 hp: an alt tick ends here */
    /* 0.3.2: CCPinStat 7:6 (1 CC1, 2 CC2), CCVcnStat bit 3 */
    pin = (cc0 >> 6) & 3;
    attach = (BOOLEAN)(cc == 2 || (cc == 0 && (cc0 & 0x08) && (pin == 1 || pin == 2)));
    if (attach) {
        c->NoAttachPolls = 0;
        if (c->AttachPolls < Q2Q_ATTACH_POLLS) c->AttachPolls++;
    } else {
        c->AttachPolls = 0;
        if (c->NoAttachPolls < Q2Q_DETACH_POLLS && ++c->NoAttachPolls == Q2Q_DETACH_POLLS) {
            c->OnTries = 0;
        }
    }
    /* 0.3.6: the recovery is armed only by an external source that turned back into an attach without a real detach */
    if (cc == 1) {
        c->FromSource = TRUE;
        c->IdlePolls = c->RecoverTries = c->RecoverPolls = c->RecoverHold = 0;
    } else if (attach) {
        c->IdlePolls = 0;
    } else if (c->IdlePolls < Q2Q_DETACH_POLLS && ++c->IdlePolls == Q2Q_DETACH_POLLS) {
        c->FromSource = FALSE;
        c->RecoverTries = c->RecoverPolls = c->RecoverHold = 0;
    }
    if (c->FromSource && attach && g_OtgOn && c->RecoverTries < Q2Q_RECOVER_TRIES && c->OnTries < Q2Q_MAX_ON_TRIES) {
        if (++c->RecoverPolls >= Q2Q_RECOVER_WAIT_POLLS) {
            c->RecoverPolls = 0;
            if (NT_SUCCESS(Q2qUsbDevicePresent(&present))) {
                if (present) c->FromSource = FALSE; else recycle = TRUE;
            }
        }
    } else {
        c->RecoverPolls = 0;
    }
    if (c->IlimPolls++ % 8 == 0) {   /* 0.3.12 ilim1: opt-out, read at PASSIVE before any lock */
        WDFKEY key;
        ULONG o = 0;
        DECLARE_CONST_UNICODE_STRING(iname, L"Q2qIlimOff");
        if (NT_SUCCESS(WdfDeviceOpenRegistryKey(c->Device, PLUGPLAY_REGKEY_DEVICE, KEY_READ, WDF_NO_OBJECT_ATTRIBUTES, &key))) {
            if (!NT_SUCCESS(WdfRegistryQueryULong(key, &iname, &o))) o = 0;
            WdfRegistryClose(key);
        }
        c->IlimOff = (o == 1) ? 1 : 0;
        {   /* 0.3.16: Q2qOtgHiOff = 1 -> the OTG limit stays at 900 mA with video */
            ULONG oh = 0;
            DECLARE_CONST_UNICODE_STRING(ohName, L"Q2qOtgHiOff");
            if (NT_SUCCESS(WdfDeviceOpenRegistryKey(c->Device, PLUGPLAY_REGKEY_DEVICE, KEY_READ, WDF_NO_OBJECT_ATTRIBUTES, &key))) {
                if (!NT_SUCCESS(WdfRegistryQueryULong(key, &ohName, &oh))) oh = 0;
                WdfRegistryClose(key);
            }
            c->OtgHiOff = (oh == 1) ? 1 : 0;
        }
        {   /* 0.3.18 chgcc: Q2qCcOff = 1 -> CHG_CC left at (or given back to) the boot value */
            ULONG co = 0;
            DECLARE_CONST_UNICODE_STRING(coName, L"Q2qCcOff");
            if (NT_SUCCESS(WdfDeviceOpenRegistryKey(c->Device, PLUGPLAY_REGKEY_DEVICE, KEY_READ, WDF_NO_OBJECT_ATTRIBUTES, &key))) {
                if (!NT_SUCCESS(WdfRegistryQueryULong(key, &coName, &co))) co = 0;
                WdfRegistryClose(key);
            }
            c->CcOff = (co == 1) ? 1 : 0;
        }
        {   /* 0.3.22 lite: Q2qLiteOff = 1 -> every tick is a full poll (0.3.21 behaviour) */
            ULONG lo = 0;
            DECLARE_CONST_UNICODE_STRING(loName, L"Q2qLiteOff");
            if (NT_SUCCESS(WdfDeviceOpenRegistryKey(c->Device, PLUGPLAY_REGKEY_DEVICE, KEY_READ, WDF_NO_OBJECT_ATTRIBUTES, &key))) {
                if (!NT_SUCCESS(WdfRegistryQueryULong(key, &loName, &lo))) lo = 0;
                WdfRegistryClose(key);
            }
            c->LiteOff = (lo == 1) ? 1 : 0;
        }
        {   /* 0.3.23 pd9v: Q2qPdoOff = 1 -> no PDO selection, our CHGIN_ILIM given back (0.3.22 behaviour) */
            ULONG po = 0;
            DECLARE_CONST_UNICODE_STRING(poName, L"Q2qPdoOff");
            if (NT_SUCCESS(WdfDeviceOpenRegistryKey(c->Device, PLUGPLAY_REGKEY_DEVICE, KEY_READ, WDF_NO_OBJECT_ATTRIBUTES, &key))) {
                if (!NT_SUCCESS(WdfRegistryQueryULong(key, &poName, &po))) po = 0;
                WdfRegistryClose(key);
            }
            c->PdoOff = (po == 1) ? 1 : 0;
        }
        {   /* 0.3.24 hp: Q2qAltFastOff = 1 -> the 0.3.23 alt-mode timings */
            ULONG fo = 0;
            DECLARE_CONST_UNICODE_STRING(foName, L"Q2qAltFastOff");
            if (NT_SUCCESS(WdfDeviceOpenRegistryKey(c->Device, PLUGPLAY_REGKEY_DEVICE, KEY_READ, WDF_NO_OBJECT_ATTRIBUTES, &key))) {
                if (!NT_SUCCESS(WdfRegistryQueryULong(key, &foName, &fo))) fo = 0;
                WdfRegistryClose(key);
            }
            c->AltFastOff = (fo == 1) ? 1 : 0;
        }
    }
    if (cc != 1) { c->IlimDone = 0; c->IlimSettle = 0; }
    else if (c->IlimSettle < 100000) c->IlimSettle++;   /* 0.3.16: polls of this sink connection */
    ExAcquireFastMutex(&g_BatMx);
    bat = g_Bat;
    c->BatLinked = bat != NULL;
    if (!bat) goto unlocked;   /* no BAT0 in D0: nothing can be switched (BAT0 turned the boost off on its way out) */
    WdfWaitLockAcquire(bat->Lock, NULL);
    if (!NT_SUCCESS(Q2qRead8(c, bat, 1, 0xB2, &intok)) || !NT_SUCCESS(Q2qRead8(c, bat, 1, 0xB7, &cnfg00))) {
        c->VbusErrors++;
        if (c->VbusErrors % 8 == 0) Q2qVbusOff(c, bat);   /* bus trouble: do not leave the boost on blindly */
        goto out;
    }
    if (NT_SUCCESS(Q2qVRead(c, bat, 2, 0x06, (PUCHAR)&socw, 2)))
        soc = (LONG)((socw >> 8) & 0xFF);
    chgin = (intok >> 6) & 1;
    c->LastIntOk = intok; c->LastCnfg00 = cnfg00;
    {   /* 0.3.17 chglog, READ ONLY: CHG_INT 0xB0 latches BYP_I (bit 0, OTG boost / bypass event), CHGIN_I (6), AICL_I (7)
         * between polls (clear-on-read; nothing else in Windows reads it); CHG_DETAILS_00 0xB3, CHG_DETAILS_02 0xB5 BYP_DTLS
         * (bit 0 = bypass overcurrent limit). Telemetry for the q2qdpxdaily change log; decides nothing. */
        UCHAR ci = 0, d0 = 0, d2 = 0;
        if (NT_SUCCESS(Q2qRead8(c, bat, 1, 0xB0, &ci))) {
            c->ChgInt = ci;
            if (ci) {
                c->ChgIntAcc |= ci; c->ChgIntN++;
                if (ci & 0x01) c->BypIN++;
                if (ci & 0x40) c->ChginIN++;
                if (ci & 0x80) c->AiclIN++;
            }
        } else c->ChgInt = Q2Q_REG_FAILED;
        c->Dtls00 = NT_SUCCESS(Q2qRead8(c, bat, 1, 0xB3, &d0)) ? d0 : Q2Q_REG_FAILED;
        if (NT_SUCCESS(Q2qRead8(c, bat, 1, 0xB5, &d2))) { c->Dtls02 = d2; if (d2 & 0x01) c->BypDtlsPolls++; }
        else c->Dtls02 = Q2Q_REG_FAILED;
    }
    {   /* 0.3.12 ilim1: telemetry, then CHGIN_ILIM for a BC1.2 CDP / DCP as sink (see the builder) */
        UCHAR c09 = 0, c02r = 0;
        BOOLEAN ok09 = NT_SUCCESS(Q2qRead8(c, bat, 1, 0xC0, &c09));
        c->LastCnfg09 = ok09 ? c09 : Q2Q_REG_FAILED;
        c->LastCnfg02 = NT_SUCCESS(Q2qRead8(c, bat, 1, 0xB9, &c02r)) ? c02r : Q2Q_REG_FAILED;
        /* 0.3.16 hubilim: a PD sink that is the data host (PSRDY + DFP) is a hub/dock on its charger; its 5 V rail also feeds
         * the USB devices behind it. sk1: 1500 mA put that rail into AICL (CHG_INT_OK 0xDF -> 0x5F); user 2026-12-04: the
         * hub chain browned out / failed to enumerate and the hub reset ~12 s after each charger attach. Never raise there;
         * give back our raise on such a hub, on detach or on opt-out. */
        BOOLEAN hubSink = (BOOLEAN)(cc == 1 && c->LastPd1 != Q2Q_REG_FAILED && (c->LastPd1 & 0x10) && (c->LastPd1 & 0x80));
        if (ok09 && c->IlimOurs && (cc != 1 || hubSink || c->IlimOff) &&
            NT_SUCCESS(Q2qChgWrite(c, bat, 0xC0, (UCHAR)((c09 & 0x80) | (c->IlimSaved & 0x7F))))) {
            c->IlimOurs = 0; c->IlimRestore++;
            if (hubSink) c->IlimHub++;
        }
        if (ok09 && !g_OtgOn && chgin && cc == 1 && !c->IlimDone && !c->IlimOff && c->IlimSettle >= 8 && hubSink) {
            c->IlimDone = 1; c->IlimHub++;   /* 0.3.16: hub with its charger: CHGIN_ILIM left as it is */
        }
        if (ok09 && !g_OtgOn && chgin && cc == 1 && !c->IlimDone && !c->IlimOff && c->IlimSettle >= 8 && !hubSink && !c->PdoOurs && c->LastBc != Q2Q_REG_FAILED &&
            (((c->LastBc & 0x80) && ((c->LastBc & 3) == 2 || (c->LastBc & 3) == 3)) ||
             ((c->LastCc0 >> 4) & 3) == 3)) {   /* 0.3.14: or Type-C Rp 3.0 A (CC_STATUS0 CCIStat 3), e.g. a hub with its charger */
            c->IlimDone = 1;
            if ((c09 & 0x7F) < 0x3B && NT_SUCCESS(Q2qChgWrite(c, bat, 0xC0, (UCHAR)((c09 & 0x80) | 0x3B)))) {
                c->IlimSet++; c->IlimOurs = 1; c->IlimSaved = c09 & 0x7F;   /* 0.3.16: remembered for the give-back */
            }
        }
    }
    {   /* 0.3.23 pd9v: CHGIN_ILIM for the PDO contract the VBS0 PD step verified (fresh CNFG_09 read, bits 6:0 only).
         * Given back (the value before the raise) as soon as the step drops it, on detach, OTG, opt-out or a hot battery. */
        UCHAR cp = 0;
        BOOLEAN want;
        if (cc != 1) c->PdoIlim = 0;
        if (bat->TempOk && bat->TempMain != Q2Q_TEMP_NONE) {
            if (bat->TempMain >= Q2Q_PDO_HOT) c->PdoHot = 1;
            else if (bat->TempMain < Q2Q_PDO_COOL) c->PdoHot = 0;
        }
        want = (BOOLEAN)(c->PdoIlim && cc == 1 && chgin && !g_OtgOn && !c->PdoOff && !c->IlimOff && c->AltMode == 1 && !c->PdoHot);
        if (NT_SUCCESS(Q2qRead8(c, bat, 1, 0xC0, &cp))) {
            if (c->PdoOurs && !want) {
                if (NT_SUCCESS(Q2qChgWrite(c, bat, 0xC0, (UCHAR)((cp & 0x80) | (c->PdoIlimSaved & 0x7F))))) { c->PdoOurs = 0; c->PdoDrop++; }
                else c->VbusErrors++;
            } else if (c->PdoOurs && (ULONG)(cp & 0x7F) != (c->PdoIlim & 0x7F)) {   /* changed under us (firmware): at most 3 rewrites */
                if (++c->PdoLost <= 3) {
                    if (!NT_SUCCESS(Q2qChgWrite(c, bat, 0xC0, (UCHAR)((cp & 0x80) | (c->PdoIlim & 0x7F))))) c->VbusErrors++;
                } else if (NT_SUCCESS(Q2qChgWrite(c, bat, 0xC0, (UCHAR)((cp & 0x80) | (c->PdoIlimSaved & 0x7F))))) {
                    c->PdoOurs = 0; c->PdoDrop++; c->PdoIlim = 0; c->PdoErr = 11; c->PdoState = Q2Q_PDO_DONE;
                }
            } else if (!c->PdoOurs && want && bat->TempOk && bat->TempMain != Q2Q_TEMP_NONE && c->PdoLost <= 3) {
                ULONG saved = c->IlimOurs ? (c->IlimSaved & 0x7F) : (ULONG)(cp & 0x7F);   /* 0.3.16's raise is handed over */
                if (NT_SUCCESS(Q2qChgWrite(c, bat, 0xC0, (UCHAR)((cp & 0x80) | (c->PdoIlim & 0x7F))))) {
                    c->PdoIlimSaved = saved; c->PdoOurs = 1; c->IlimOurs = 0; c->PdoSet++;
                } else c->VbusErrors++;
            }
        } else c->VbusErrors++;
        if (cc != 1) c->PdoLost = 0;
    }
    {   /* 0.3.18 chgcc: fast-charge current 1800 mA as a charging sink (Android/TWRP value on this cable when warm; boot
         * leaves 900 mA). Input current untouched. Given back on detach, OTG or Q2qCcOff = 1. */
        UCHAR c02c = 0, c06c = 0;
        BOOLEAN sink = (BOOLEAN)(!g_OtgOn && chgin && cc == 1);
        if (c->CcOurs && (!sink || c->CcOff)) {
            if (NT_SUCCESS(Q2qRead8(c, bat, 1, 0xB9, &c02c)) &&
                NT_SUCCESS(Q2qChgWrite(c, bat, 0xB9, (UCHAR)((c02c & 0xC0) | (c->CcSaved & 0x3F))))) { c->CcOurs = 0; c->CcRestore++; }
        } else if (sink && !c->CcOurs && !c->CcOff && c->IlimSettle >= 8 &&
                   NT_SUCCESS(Q2qRead8(c, bat, 1, 0xB9, &c02c)) && (c02c & 0x3F) < 0x24 &&
                   NT_SUCCESS(Q2qRead8(c, bat, 1, 0xBD, &c06c)) &&
                   ((c06c & 0x0C) == 0x0C || NT_SUCCESS(Q2qChgWrite(c, bat, 0xBD, (UCHAR)(c06c | 0x0C)))) &&
                   NT_SUCCESS(Q2qChgWrite(c, bat, 0xB9, (UCHAR)((c02c & 0xC0) | 0x24)))) {
            c->CcSaved = c02c & 0x3F; c->CcOurs = 1; c->CcSet++;
        }
    }
    c->LastChgin = chgin; c->LastSoc = soc;
    if (!g_OtgOn) {
        UCHAR mode = cnfg00 & 0x0F;
        if (c->RecoverHold) {
            c->RecoverHold--;   /* 0.3.6: VBUS is being cycled */
        } else if (attach && c->AttachPolls >= Q2Q_ATTACH_POLLS && c->OnTries < Q2Q_MAX_ON_TRIES &&
            !chgin && soc >= 15 && (mode == 0x0 || mode == 0x4 || mode == 0x5) && !c->Observe) {
            c->OnTries++;
            g_SavedMode = mode;
            if (NT_SUCCESS(Q2qRead8(c, bat, 1, 0xBD, &c06)) && NT_SUCCESS(Q2qRead8(c, bat, 1, 0xB9, &c02)) &&
                NT_SUCCESS(Q2qChgWrite(c, bat, 0xBD, (UCHAR)(c06 | 0x0C))) &&
                NT_SUCCESS(Q2qChgWrite(c, bat, 0xB9, (UCHAR)((c02 & 0x3F) | 0x40))) &&
                NT_SUCCESS(Q2qChgWrite(c, bat, 0xB7, (UCHAR)((cnfg00 & 0xF0) | mode | 0x0A))) &&
                NT_SUCCESS(Q2qRead8(c, bat, 1, 0xB7, &after)) && (after & 0x0A) == 0x0A) {
                g_OtgOn = TRUE;
                c->VbusOn++;
            } else {
                c->VbusErrors++;
                g_OtgOn = TRUE;      /* make Q2qVbusOff restore the saved mode if any write landed */
                Q2qVbusOff(c, bat);
            }
        }
    } else {
        /* 0.3.3: CHGIN_OK reads 1 from our own boost (OTG test 3), so it cannot end it */
        ULONG why = !attach ? Q2Q_OFF_DETACH : (soc >= 0 && soc < 10) ? Q2Q_OFF_SOC : recycle ? Q2Q_OFF_RECOVER : Q2Q_OFF_NONE;
        if (why != Q2Q_OFF_NONE) {
            Q2qVbusOff(c, bat);
            if (!g_OtgOn) {
                c->OffReason = why;
                if (why == Q2Q_OFF_RECOVER) {
                    c->RecoverTries++;
                    c->RecoverCount++;
                    c->RecoverHold = Q2Q_RECOVER_HOLD_POLLS;
                }
            }
        }
    }
    /* 0.3.16 hubilim: OTG current limit 1500 mA (CNFG_02 7:6 = 11) only while we source VBUS AND the DP alt mode is configured
     * (a hub with video: user 2026-12-04, the deepest bus-powered hub and the LAN failed 14-31 s after video came up on the
     * 900 mA boost); 900 mA (01, the boost-on value) again as soon as either ends. Q2qOtgHiOff = 1 keeps 900 mA. */
    if (g_OtgOn && c->AltState == 8 && !c->OtgHiOff && !c->OtgHi) {
        if (NT_SUCCESS(Q2qRead8(c, bat, 1, 0xB9, &c02)) && NT_SUCCESS(Q2qChgWrite(c, bat, 0xB9, (UCHAR)((c02 & 0x3F) | 0xC0)))) {
            c->OtgHi = 1; c->OtgHiCount++;
        } else c->VbusErrors++;
    } else if (c->OtgHi && (!g_OtgOn || c->AltState != 8 || c->OtgHiOff)) {
        if (NT_SUCCESS(Q2qRead8(c, bat, 1, 0xB9, &c02)) && NT_SUCCESS(Q2qChgWrite(c, bat, 0xB9, (UCHAR)((c02 & 0x3F) | 0x40)))) c->OtgHi = 0;
        else c->VbusErrors++;
    }
    /* 0.3.6: BAT0 polls every 15 s; a change of the external inputs refreshes it now. BAT0 is linked, so its timer exists and is not being torn down. */
    inputs = Q2qExternalInputs(intok, cnfg00);
    if (inputs != c->LastInputs) {
        c->LastInputs = inputs;
        WdfTimerStart(bat->Timer, WDF_REL_TIMEOUT_IN_MS(10));
    }
out:
    WdfWaitLockRelease(bat->Lock);
unlocked:
    ExReleaseFastMutex(&g_BatMx);
    {   /* 0.3.22 lite: was this full poll quiet? (bat linked, nothing on CC, no boost / sink / limit of ours / recovery, no new
         * USB-C interrupt, PD/alt machine idle or not in use, no bus error in this poll) */
        BOOLEAN altIdle = (BOOLEAN)(c->AltMode != 1 || c->Ini == Q2Q_INI_FAILED ||
                                    (c->Ini >= Q2Q_INI_READY && c->AltState == 1 && !c->AltPendOp && !c->AltKeep));
        /* HrHold is not checked: it only counts down on the ready path (bl2: a PC cable left 10 after one hard reset at attach,
         * PD_STATUS0 0x19, with the machine not ready); a ready machine is not in state 1 for 16 polls */
        BOOLEAN common = (BOOLEAN)(c->BatLinked && altIdle && c->IntNow == 0 && c->VbusErrors == liteErr0 && !g_OtgOn &&
                                   !c->RecoverHold && !c->OtgHi && !(c->LastCc0 & 0x08) &&
                                   !c->PdoOurs && (c->PdoState == 0 || c->PdoState == Q2Q_PDO_DONE));   /* 0.3.23 */
        /* nothing attached, and the detach bookkeeping (tries, recovery, our limits given back) finished */
        BOOLEAN idle = (BOOLEAN)(c->LastCc == 0 && c->LastChgin == 0 && !c->FromSource && !c->CcOurs && !c->IlimOurs &&
                                 c->NoAttachPolls >= Q2Q_DETACH_POLLS && c->IdlePolls >= Q2Q_DETACH_POLLS);
        /* steady charging sink (PC cable / charger) whose input / charge-current decisions are long made (8 polls) */
        BOOLEAN sink = (BOOLEAN)(c->LastCc == 1 && c->LastChgin == 1 && c->IlimSettle >= 16);
        BOOLEAN quiet = (BOOLEAN)(common && (idle || sink));
        c->LiteWhy = (c->BatLinked ? 0 : 1u) | (altIdle ? 0 : 2u) | (c->IntNow ? 4u : 0) | (c->VbusErrors != liteErr0 ? 8u : 0) |
                     (g_OtgOn ? 0x10u : 0) | (c->RecoverHold ? 0x20u : 0) | (c->OtgHi ? 0x40u : 0) | ((c->LastCc0 & 0x08) ? 0x80u : 0) |
                     ((idle || sink) ? 0 : 0x100u) | (c->AltMode != 1 ? 0x200u : 0) | (c->AltPendOp ? 0x400u : 0) | (c->HrHold ? 0x800u : 0) |
                     (c->AltKeep ? 0x1000u : 0) | (c->AltState != 1 ? 0x2000u : 0) | (c->Ini < Q2Q_INI_READY ? 0x4000u : 0) |
                     (c->IlimSettle < 16 ? 0x8000u : 0) | (c->FromSource ? 0x10000u : 0) |
                     ((c->PdoOurs || (c->PdoState != 0 && c->PdoState != Q2Q_PDO_DONE)) ? 0x20000u : 0);   /* diagnostics only */
        if (!quiet) c->LiteStable = 0;
        else if (c->LiteStable < Q2Q_LITE_STABLE) c->LiteStable++;
    }
    Q2qVbusPublish(c);
}

/* 0.3: BAT0 side. Linked = its targets are open and it is in D0; unlinking switches the boost off first. */
static VOID Q2qBatLink(PQ2Q_CTX c, BOOLEAN link)
{
    if (c->Role != 0) return;
    ExAcquireFastMutex(&g_BatMx);
    if (link) {
        g_Bat = c;
    } else if (g_Bat == c) {
        WdfWaitLockAcquire(c->Lock, NULL);
        Q2qVbusOff(NULL, c);
        WdfWaitLockRelease(c->Lock);
        g_Bat = NULL;
    }
    ExReleaseFastMutex(&g_BatMx);
}

/* fg-registers.json: VCELL ~ 78.125 uV/LSB (exact integer form of max77705_fg_read_vcell). */
static ULONG Q2qVcellMv(USHORT w)
{
    ULONG v = ((ULONG)(w & 0xFFF) * 78125) / 1000000;
    v += (((ULONG)((w & 0xF000) >> 4) * 78125) / 1000000) << 4;
    return v;
}
/* CURRENT/AVGCURRENT: two's complement, 15625*fg_resistor/100000 mA per LSB, fg_resistor = 2 (DT). */
static LONG Q2qCurrentMa(USHORT w)
{
    ULONG t = w; LONG ma; BOOLEAN neg = (w & 0x8000) != 0;
    if (neg) t = ((~t) & 0xFFFF) + 1;
    ma = (LONG)((t * 15625 * 2) / 100000);
    return neg ? -ma : ma;
}
/* SOCREP: 0.1 % = ((hi*100) + (lo*100/256)) / 10, clamp 1000. */
static LONG Q2qSoc0p1(USHORT w)
{
    LONG s = ((((w >> 8) & 0xFF) * 100) + (((w & 0xFF) * 100) / 256)) / 10;
    return s > 1000 ? 1000 : s;
}
/* Capacity registers: mAh = raw * fg_resistor / 2 (= raw with fg_resistor 2). */
static ULONG Q2qCapMah(USHORT w) { return ((ULONG)w * 2) / 2; }

static VOID Q2qSamplePack(PQ2Q_CTX c, ULONG conn, Q2Q_PACK *p)
{
    UCHAR r[6];
    ULONG i;
    RtlZeroMemory(p, sizeof(*p));
    for (i = 0; i < 6; i++)
        if (!NT_SUCCESS(Q2qReadRegs(c, conn, (UCHAR)(0x09 + i), &r[i], 1))) return;
    /* s2asl01: raw12 = (VAL1 << 4) | (VAL2 >> 4); VBAT 1.25 mV/LSB, ICHG/IDISCHG 1.5625 mA/LSB */
    p->VbatMv = (((ULONG)r[0] << 4) | (r[1] >> 4)) * 1250 / 1000;
    p->IchgMa = (((ULONG)r[2] << 4) | (r[3] >> 4)) * 15625 / 10 / 1000;
    p->IdischgMa = (((ULONG)r[4] << 4) | (r[5] >> 4)) * 15625 / 10 / 1000;
    p->Valid = TRUE;
}

static NTSTATUS Q2qSample(PQ2Q_CTX c, Q2Q_SAMPLE *s)
{
    USHORT w; NTSTATUS st; UCHAR b;
    RtlZeroMemory(s, sizeof(*s));
    if (!NT_SUCCESS(st = Q2qRead16(c, 0x06, &w))) return st; s->Soc0p1 = Q2qSoc0p1(w);
    if (!NT_SUCCESS(st = Q2qRead16(c, 0x09, &w))) return st; s->VcellMv = Q2qVcellMv(w);
    if (!NT_SUCCESS(st = Q2qRead16(c, 0x0A, &w))) return st; s->CurrentMa = Q2qCurrentMa(w);
    if (!NT_SUCCESS(st = Q2qRead16(c, 0x0B, &w))) return st; s->AvgCurrentMa = Q2qCurrentMa(w);
    if (!NT_SUCCESS(st = Q2qRead16(c, 0x35, &w))) return st; s->FullCapRepMah = Q2qCapMah(w);
    if (!NT_SUCCESS(st = Q2qRead16(c, 0x18, &w))) return st; s->DesignCapMah = Q2qCapMah(w);
    if (!NT_SUCCESS(st = Q2qRead16(c, 0x17, &w))) return st; s->Cycles = w;
    if (NT_SUCCESS(Q2qReadRegs(c, CONN_CHG, 0xB2, &b, 1))) {
        s->ChgIntOk = b;
        s->ChgValid = TRUE;
        if (NT_SUCCESS(Q2qReadRegs(c, CONN_CHG, 0xB4, &b, 1))) s->ChgDtls01 = b; else s->ChgValid = FALSE;
        if (NT_SUCCESS(Q2qReadRegs(c, CONN_CHG, 0xB7, &b, 1))) s->ChgCnfg00 = b; else s->ChgValid = FALSE;
    }
    Q2qSamplePack(c, CONN_LIM_MAIN, &s->Pack[0]);
    Q2qSamplePack(c, CONN_LIM_SUB, &s->Pack[1]);
    if (s->FullCapRepMah == 0 || s->DesignCapMah == 0) return STATUS_DEVICE_DATA_ERROR;
    s->Valid = TRUE;
    return STATUS_SUCCESS;
}

static ULONG Q2qFullMwh(PQ2Q_CTX c, const Q2Q_SAMPLE *s) { return s->FullCapRepMah * c->NominalMv / 1000; }

static ULONG Q2qPowerState(const Q2Q_SAMPLE *s)
{
    ULONG ps = 0;
    if (s->ChgValid && Q2qExternalInputs(s->ChgIntOk, s->ChgCnfg00)) ps |= BATTERY_POWER_ON_LINE;
    if ((ps & BATTERY_POWER_ON_LINE) && s->AvgCurrentMa > 0) ps |= BATTERY_CHARGING;
    if (s->AvgCurrentMa < 0) ps |= BATTERY_DISCHARGING;
    if (s->Soc0p1 < 40 && (ps & BATTERY_DISCHARGING)) ps |= BATTERY_CRITICAL;
    return ps;
}

static VOID Q2qPublish(PQ2Q_CTX c, const Q2Q_SAMPLE *s)
{
    WDFKEY parent = NULL, live = NULL;
    DECLARE_CONST_UNICODE_STRING(name, L"Q2qLive");
    struct { PCWSTR n; ULONG v; } vals[] = {
        { L"FgSoc_0p1pct", (ULONG)s->Soc0p1 }, { L"FgVcell_mV", s->VcellMv }, { L"FgCurrent_mA", (ULONG)s->CurrentMa },
        { L"FgAvgCurrent_mA", (ULONG)s->AvgCurrentMa }, { L"FgFullCapRep_mAh", s->FullCapRepMah },
        { L"FgDesignCap_mAh", s->DesignCapMah }, { L"FgCycles", s->Cycles }, { L"ChgIntOk", s->ChgIntOk },
        { L"ChgDetails01", s->ChgDtls01 }, { L"ChgCnfg00", s->ChgCnfg00 }, { L"ChgValid", s->ChgValid },
        { L"MainValid", s->Pack[0].Valid }, { L"MainVbat_mV", s->Pack[0].VbatMv }, { L"MainIchg_mA", s->Pack[0].IchgMa },
        { L"MainIdischg_mA", s->Pack[0].IdischgMa }, { L"SubValid", s->Pack[1].Valid },
        { L"SubVbat_mV", s->Pack[1].VbatMv }, { L"SubIchg_mA", s->Pack[1].IchgMa },
        { L"SubIdischg_mA", s->Pack[1].IdischgMa }, { L"PowerState", Q2qPowerState(s) }, { L"Failures", c->Failures },
        { L"BatTemp_0p1C", (ULONG)c->TempMain }, { L"SubBatTemp_0p1C", (ULONG)c->TempSub }, { L"TempOk", c->TempOk }, { L"TempErr", c->TempErr },
    };
    ULONG i;
    if (!NT_SUCCESS(WdfDeviceOpenRegistryKey(c->Device, PLUGPLAY_REGKEY_DEVICE, KEY_CREATE_SUB_KEY,
                                              WDF_NO_OBJECT_ATTRIBUTES, &parent))) return;
    if (NT_SUCCESS(WdfRegistryCreateKey(parent, &name, KEY_SET_VALUE, REG_OPTION_VOLATILE, NULL,
                                        WDF_NO_OBJECT_ATTRIBUTES, &live))) {
        for (i = 0; i < ARRAYSIZE(vals); i++) {
            UNICODE_STRING vn;
            RtlInitUnicodeString(&vn, vals[i].n);
            WdfRegistryAssignULong(live, &vn, vals[i].v);
        }
        WdfRegistryClose(live);
    }
    WdfRegistryClose(parent);
}

/* Poll: refresh the sample, publish it, notify the battery class on a state / percent change or a threshold. */
/* ---- 0.3.20 btemp: battery thermistors through the PMK8350 ADC7 (qcspmi IOCTLs; see scripts/build_q2qbatt_btemp.py) ---- */
#define Q2Q_SPMI_READ 0x85B5240Cu
#define Q2Q_SPMI_WRITE 0x85B52410u
#define Q2Q_VADC 0x3100u
#define Q2Q_TEMP_NONE ((LONG)0x80000000)
typedef struct { ULONG Unused; ULONG Address; ULONG Length; UCHAR Data[8]; } Q2Q_SPMI_IO;
static const LONG Q2qTempData[23] = { 900, 850, 800, 750, 700, 650, 600, 550, 500, 450, 400, 350, 300, 250, 200, 150, 100, 50, 0, -50, -100, -150, -200 };
static const ULONG Q2qTempMain[23] = { 0x14696, 0x17714, 0x1b15e, 0x1f45b, 0x24430, 0x2a262, 0x330e1, 0x3be49, 0x432d2, 0x4efdc, 0x5a55b, 0x64e32,
    0x72b9d, 0x815b3, 0x90485, 0x9f940, 0xae868, 0xbbfd3, 0xc88cd, 0xd3f05, 0xddbcf, 0xe5d7b, 0xeded5 };
static const ULONG Q2qTempSub[23] = { 0x11b6b, 0x14c40, 0x1887b, 0x1cca7, 0x21e83, 0x27e0f, 0x2eeec, 0x37098, 0x4046e, 0x4b001, 0x56e14, 0x63fc0,
    0x721e6, 0x810b8, 0x90061, 0x9f3c3, 0xae419, 0xbc479, 0xc9258, 0xd493d, 0xde482, 0xe6707, 0xed737 };

static NTSTATUS Q2qSpmiIo(PQ2Q_CTX c, BOOLEAN write, ULONG reg, PUCHAR data, ULONG length)
{
    Q2Q_SPMI_IO io;
    IO_STATUS_BLOCK iosb;
    NTSTATUS st;
    if (!length || length > 8) return STATUS_INVALID_PARAMETER;
    /* the only writes: SID 0 ADC7 user 0x3140 (1), 0x3142 (4), 0x3147 (1) */
    if (write && !((reg == Q2Q_VADC + 0x40 && length == 1) || (reg == Q2Q_VADC + 0x42 && length == 4) || (reg == Q2Q_VADC + 0x47 && length == 1)))
        return STATUS_ACCESS_DENIED;
    RtlZeroMemory(&io, sizeof(io));
    io.Address = reg;   /* SID 0 */
    io.Length = length;
    if (write) RtlCopyMemory(io.Data, data, length);
    iosb.Status = STATUS_UNSUCCESSFUL; iosb.Information = 0;
    st = ZwDeviceIoControlFile(c->Spmi, NULL, NULL, NULL, &iosb, write ? Q2Q_SPMI_WRITE : Q2Q_SPMI_READ,
                               &io, write ? 12 + length : 12, write ? NULL : io.Data, write ? 0 : length);
    if (NT_SUCCESS(st)) st = iosb.Status;
    if (NT_SUCCESS(st) && !write) {
        if (iosb.Information != length) return STATUS_DEVICE_DATA_ERROR;
        RtlCopyMemory(data, io.Data, length);
    }
    return st;
}

/* one ADC7 conversion of channel (sid << 8 | amux), Linux adc7_configure + adc7_do_conversion; returns uV or Q2Q_TEMP_NONE */
static LONG Q2qAdcUv(PQ2Q_CTX c, ULONG ch)
{
    UCHAR sid, dig[4], req = 0x80, st1 = 0, d[2];
    LARGE_INTEGER t;
    ULONG code;
    if (!NT_SUCCESS(Q2qSpmiIo(c, FALSE, Q2Q_VADC + 0x40, &sid, 1))) return Q2Q_TEMP_NONE;
    sid = (UCHAR)((sid & 0xF0) | ((ch >> 8) & 0x0F));
    if (!NT_SUCCESS(Q2qSpmiIo(c, TRUE, Q2Q_VADC + 0x40, &sid, 1))) return Q2Q_TEMP_NONE;
    if (!NT_SUCCESS(Q2qSpmiIo(c, FALSE, Q2Q_VADC + 0x42, dig, 4))) return Q2Q_TEMP_NONE;
    dig[0] = (UCHAR)((dig[0] & ~0x7C) | (1u << 4) | (2u << 2));   /* timer cal, ratiometric, decimation 2 */
    dig[1] = (UCHAR)(dig[1] & ~0x07);                              /* 1 sample */
    dig[2] = (UCHAR)(ch & 0xFF);
    dig[3] = (UCHAR)((dig[3] & ~0x0F) | 2u);                       /* settle 200 us */
    if (!NT_SUCCESS(Q2qSpmiIo(c, TRUE, Q2Q_VADC + 0x42, dig, 4))) return Q2Q_TEMP_NONE;
    if (!NT_SUCCESS(Q2qSpmiIo(c, TRUE, Q2Q_VADC + 0x47, &req, 1))) return Q2Q_TEMP_NONE;
    t.QuadPart = -10000LL * 20;
    KeDelayExecutionThread(KernelMode, FALSE, &t);
    if (!NT_SUCCESS(Q2qSpmiIo(c, FALSE, Q2Q_VADC + 0x08, &st1, 1)) || (st1 & 0x80)) return Q2Q_TEMP_NONE;
    if (!NT_SUCCESS(Q2qSpmiIo(c, FALSE, Q2Q_VADC + 0x50, d, 2))) return Q2Q_TEMP_NONE;
    code = (ULONG)d[0] | ((ULONG)d[1] << 8);
    if (code == 0x8000 || code > 0x7FFF) return Q2Q_TEMP_NONE;
    return (LONG)((ULONGLONG)code * 1875000ULL / 0x70E4ULL);
}

static LONG Q2qThermC10(LONG uv, const ULONG *tab)
{
    ULONG i;
    if (uv == Q2Q_TEMP_NONE || (ULONG)uv < tab[0] || (ULONG)uv > tab[22]) return Q2Q_TEMP_NONE;   /* outside the table: no value */
    for (i = 0; i < 22; i++)
        if ((ULONG)uv <= tab[i + 1])
            return Q2qTempData[i] - (LONG)((LONGLONG)(Q2qTempData[i] - Q2qTempData[i + 1]) * (LONG)((ULONG)uv - tab[i]) / (LONG)(tab[i + 1] - tab[i]));
    return Q2Q_TEMP_NONE;
}

static VOID Q2qTemp(PQ2Q_CTX c)
{
    LONG m, s;
    if (!c->Spmi) {
        UNICODE_STRING dev = RTL_CONSTANT_STRING(L"\\Device\\Spmi\\SUPERUSER");
        OBJECT_ATTRIBUTES a;
        IO_STATUS_BLOCK io;
        HANDLE h = NULL;
        InitializeObjectAttributes(&a, &dev, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
        if (!NT_SUCCESS(ZwCreateFile(&h, FILE_READ_DATA | FILE_WRITE_DATA | SYNCHRONIZE, &a, &io, NULL, FILE_ATTRIBUTE_NORMAL,
                                     FILE_SHARE_READ | FILE_SHARE_WRITE, FILE_OPEN, FILE_NON_DIRECTORY_FILE | FILE_SYNCHRONOUS_IO_NONALERT, NULL, 0))) {
            c->TempErr++; c->TempOk = 0; return;
        }
        c->Spmi = h;
    }
    m = Q2qThermC10(Q2qAdcUv(c, 0x14b), Q2qTempMain);
    s = Q2qThermC10(Q2qAdcUv(c, 0x14c), Q2qTempSub);
    if (m == Q2Q_TEMP_NONE) c->TempErr++;
    c->TempMain = m;
    c->TempSub = s;
    c->TempOk = (m != Q2Q_TEMP_NONE);
    ZwClose(c->Spmi); c->Spmi = NULL;   /* 0.3.21: qcspmi admits one open of SUPERUSER: never keep it (DpxDaily rails probe) */
}

static VOID Q2qTempClose(PQ2Q_CTX c)
{
    if (c->Spmi) { ZwClose(c->Spmi); c->Spmi = NULL; }
    c->TempOk = 0;
}

static VOID Q2qRefresh(PQ2Q_CTX c, BOOLEAN notify)
{
    Q2Q_SAMPLE s;
    NTSTATUS st;
    ULONG ps, pct, cap;
    BOOLEAN changed = FALSE;
    Q2qTemp(c);   /* 0.3.20: outside the lock (two 20 ms conversions) */
    WdfWaitLockAcquire(c->Lock, NULL);
    st = Q2qSample(c, &s);
    if (NT_SUCCESS(st)) {
        c->Failures = 0;
        if (!c->Last.Valid) changed = TRUE;
        c->Last = s;
    } else if (++c->Failures >= 4 && c->Last.Valid) {
        RtlZeroMemory(&c->Last, sizeof(c->Last));  /* 60 s without a good sample: report not present */
        c->Tag = BATTERY_TAG_INVALID;
        changed = TRUE;
    }
    if (c->Last.Valid) {
        ps = Q2qPowerState(&c->Last);
        pct = (ULONG)c->Last.Soc0p1 / 10;
        cap = (ULONG)c->Last.Soc0p1 * Q2qFullMwh(c, &c->Last) / 1000;
        if (ps != c->LastPowerState || pct != c->LastPercent) changed = TRUE;
        if (c->NotifySet && ((c->Notify.PowerState && !(c->Notify.PowerState & ps)) ||
            cap < c->Notify.LowCapacity || cap > c->Notify.HighCapacity)) changed = TRUE;
        c->LastPowerState = ps;
        c->LastPercent = pct;
        if (c->Tag == BATTERY_TAG_INVALID) c->Tag = ++c->NextTag;
        Q2qPublish(c, &c->Last);
    }
    WdfWaitLockRelease(c->Lock);
    if (notify && changed) {
        WdfWaitLockAcquire(c->ClassLock, NULL);
        if (c->ClassHandle) BatteryClassStatusNotify(c->ClassHandle);
        WdfWaitLockRelease(c->ClassLock);
    }
}

/* ---- battery class callbacks ---- */
static NTSTATUS Q2qQueryTag(PVOID Context, PULONG BatteryTag)
{
    PQ2Q_CTX c = (PQ2Q_CTX)Context;
    WdfWaitLockAcquire(c->Lock, NULL);
    *BatteryTag = c->Last.Valid ? c->Tag : BATTERY_TAG_INVALID;
    WdfWaitLockRelease(c->Lock);
    return *BatteryTag == BATTERY_TAG_INVALID ? STATUS_NO_SUCH_DEVICE : STATUS_SUCCESS;
}

static NTSTATUS Q2qQueryInformation(PVOID Context, ULONG BatteryTag, BATTERY_QUERY_INFORMATION_LEVEL Level,
                                    LONG AtRate, PVOID Buffer, ULONG BufferLength, PULONG ReturnedLength)
{
    PQ2Q_CTX c = (PQ2Q_CTX)Context;
    BATTERY_INFORMATION bi;
    ULONG ul, n = 0;
    PVOID src = NULL;
    Q2Q_SAMPLE s;
    static const WCHAR device[] = L"q2q dual pack (MAX77705)";
    static const WCHAR maker[] = L"Samsung";
    static const WCHAR unique[] = L"q2q-max77705-fg";
    UNREFERENCED_PARAMETER(AtRate);
    WdfWaitLockAcquire(c->Lock, NULL);
    s = c->Last;
    WdfWaitLockRelease(c->Lock);
    if (!s.Valid || BatteryTag != c->Tag) return STATUS_NO_SUCH_DEVICE;
    switch (Level) {
    case BatteryInformation:
        RtlZeroMemory(&bi, sizeof(bi));
        bi.Capabilities = BATTERY_SYSTEM_BATTERY;   /* no SET_* capabilities: Windows cannot control charging */
        bi.Technology = 1;
        RtlCopyMemory(bi.Chemistry, "LION", 4);
        bi.DesignedCapacity = s.DesignCapMah * c->NominalMv / 1000;
        bi.FullChargedCapacity = Q2qFullMwh(c, &s);
        bi.DefaultAlert1 = bi.FullChargedCapacity * 7 / 100;
        bi.DefaultAlert2 = bi.FullChargedCapacity * 4 / 100;
        bi.CriticalBias = 0;
        bi.CycleCount = s.Cycles;
        src = &bi; n = sizeof(bi);
        break;
    case BatteryDeviceName: src = (PVOID)device; n = sizeof(device); break;
    case BatteryManufactureName: src = (PVOID)maker; n = sizeof(maker); break;
    case BatteryUniqueID: src = (PVOID)unique; n = sizeof(unique); break;
    case BatteryEstimatedTime:
        ul = BATTERY_UNKNOWN_TIME;
        if (s.AvgCurrentMa < -10)  /* seconds = remaining mAh / discharge mA * 3600 */
            ul = (ULONG)(((ULONGLONG)s.Soc0p1 * s.FullCapRepMah / 1000) * 3600 / (ULONG)(-s.AvgCurrentMa));
        src = &ul; n = sizeof(ul);
        break;
    case BatteryTemperature:         /* FG TEMPERATURE is stale (thermal_source = ADC); 0.3.20: the ADC thermistor, tenths of K */
        if (!c->TempOk || c->TempMain == Q2Q_TEMP_NONE) return STATUS_INVALID_DEVICE_REQUEST;
        ul = (ULONG)(c->TempMain + 2732);
        src = &ul; n = sizeof(ul);
        break;
    case BatteryGranularityInformation:
    case BatteryManufactureDate:
    case BatterySerialNumber:
    default:
        return STATUS_INVALID_DEVICE_REQUEST;
    }
    if (BufferLength < n) return STATUS_BUFFER_TOO_SMALL;
    RtlCopyMemory(Buffer, src, n);
    *ReturnedLength = n;
    return STATUS_SUCCESS;
}

static NTSTATUS Q2qQueryStatus(PVOID Context, ULONG BatteryTag, PBATTERY_STATUS Status)
{
    PQ2Q_CTX c = (PQ2Q_CTX)Context;
    Q2Q_SAMPLE s;
    WdfWaitLockAcquire(c->Lock, NULL);
    if (NT_SUCCESS(Q2qSample(c, &s))) { c->Last = s; c->Failures = 0; }
    s = c->Last;
    WdfWaitLockRelease(c->Lock);
    if (!s.Valid || BatteryTag != c->Tag) return STATUS_NO_SUCH_DEVICE;
    RtlZeroMemory(Status, sizeof(*Status));
    Status->PowerState = Q2qPowerState(&s);
    Status->Capacity = (ULONG)s.Soc0p1 * Q2qFullMwh(c, &s) / 1000;
    Status->Voltage = s.VcellMv;
    Status->Rate = (LONG)((LONGLONG)s.AvgCurrentMa * (LONGLONG)s.VcellMv / 1000);  /* mW, - = discharging */
    return STATUS_SUCCESS;
}

static NTSTATUS Q2qSetStatusNotify(PVOID Context, ULONG BatteryTag, PBATTERY_NOTIFY Notify)
{
    PQ2Q_CTX c = (PQ2Q_CTX)Context;
    if (BatteryTag != c->Tag) return STATUS_NO_SUCH_DEVICE;
    WdfWaitLockAcquire(c->Lock, NULL);
    c->Notify = *Notify;
    c->NotifySet = TRUE;
    WdfWaitLockRelease(c->Lock);
    return STATUS_SUCCESS;
}

static NTSTATUS Q2qDisableStatusNotify(PVOID Context)
{
    PQ2Q_CTX c = (PQ2Q_CTX)Context;
    WdfWaitLockAcquire(c->Lock, NULL);
    c->NotifySet = FALSE;
    WdfWaitLockRelease(c->Lock);
    return STATUS_SUCCESS;
}

static NTSTATUS Q2qSetInformation(PVOID Context, ULONG BatteryTag, BATTERY_SET_INFORMATION_LEVEL Level, PVOID Buffer)
{
    UNREFERENCED_PARAMETER(Context); UNREFERENCED_PARAMETER(BatteryTag); UNREFERENCED_PARAMETER(Level);
    UNREFERENCED_PARAMETER(Buffer);
    return STATUS_NOT_SUPPORTED;  /* never change charger / limiter state */
}

/* ---- WDF plumbing ---- */
/* 0.3.24 hp: alt ticks (150 ms) while the alt mode of a DFP sink comes up; the full poll stays every 500 ms */
static BOOLEAN Q2qAltFastWanted(PQ2Q_CTX c)
{
    if (c->AltFastOff || c->AltMode != 1 || c->Ini < Q2Q_INI_READY || g_OtgOn || c->HrHold || c->FastTicks >= 200) return FALSE;
    if (!c->SinkDfp || c->AltKeep) return FALSE;
    if (c->AltState >= 1 && c->AltState <= 7) return TRUE;
    return (BOOLEAN)(c->AltState == 8 && !c->AltHpd && c->AltPendOp);
}

static VOID Q2qTimer(WDFTIMER Timer)
{
    PQ2Q_CTX c = Q2qGetCtx(WdfTimerGetParentObject(Timer));
    if (c->Role == 1) {
        LONGLONG now = (LONGLONG)KeQueryInterruptTime(), left;
        c->FastTick = (BOOLEAN)(c->AltFastNext && now < c->FullDueIt);
        if (!c->FastTick) c->FullDueIt = now + (LONGLONG)Q2Q_VBUS_POLL_MS * 10000LL;
        else c->FastTicks++;
        Q2qVbusPoll(c);
        c->FastTick = FALSE;
        c->AltFastNext = Q2qAltFastWanted(c);
        left = (c->FullDueIt - (LONGLONG)KeQueryInterruptTime()) / 10000LL;
        if (left < 1) left = 1;
        if (c->AltFastNext && left > 150) left = 150;
        WdfTimerStart(Timer, WDF_REL_TIMEOUT_IN_MS(left));
        return;
    }
    Q2qRefresh(c, TRUE);
    WdfTimerStart(Timer, WDF_REL_TIMEOUT_IN_MS(Q2Q_POLL_MS));  /* passive-level timers cannot be periodic */
}

static NTSTATUS Q2qPrepareHardware(WDFDEVICE Device, WDFCMRESLIST Raw, WDFCMRESLIST Translated)
{
    PQ2Q_CTX c = Q2qGetCtx(Device);
    ULONG i, count = WdfCmResourceListGetCount(Translated);
    NTSTATUS st;
    UNREFERENCED_PARAMETER(Raw);
    c->ConnCount = 0;
    for (i = 0; i < count && c->ConnCount < CONN_COUNT; i++) {
        PCM_PARTIAL_RESOURCE_DESCRIPTOR d = WdfCmResourceListGetDescriptor(Translated, i);
        if (d && d->Type == CmResourceTypeConnection && d->u.Connection.Class == CM_RESOURCE_CONNECTION_CLASS_SERIAL &&
            d->u.Connection.Type == CM_RESOURCE_CONNECTION_TYPE_SERIAL_I2C) {
            c->ConnId[c->ConnCount].LowPart = d->u.Connection.IdLowPart;
            c->ConnId[c->ConnCount].HighPart = d->u.Connection.IdHighPart;
            c->ConnCount++;
        }
    }
    if (c->ConnCount == 0) return STATUS_INSUFFICIENT_RESOURCES;
    for (i = 0; i < c->ConnCount; i++) {
        WDF_IO_TARGET_OPEN_PARAMS open;
        DECLARE_UNICODE_STRING_SIZE(path, RESOURCE_HUB_PATH_SIZE);
        st = RESOURCE_HUB_CREATE_PATH_FROM_ID(&path, c->ConnId[i].LowPart, c->ConnId[i].HighPart);
        if (!NT_SUCCESS(st)) return st;
        st = WdfIoTargetCreate(Device, WDF_NO_OBJECT_ATTRIBUTES, &c->Target[i]);
        if (!NT_SUCCESS(st)) return st;
        WDF_IO_TARGET_OPEN_PARAMS_INIT_OPEN_BY_NAME(&open, &path, GENERIC_READ | GENERIC_WRITE);
        st = WdfIoTargetOpen(c->Target[i], &open);
        if (!NT_SUCCESS(st)) {
            WdfObjectDelete(c->Target[i]);
            c->Target[i] = NULL;
            if (i == CONN_FG) return st;  /* the gauge is mandatory; the others only feed diagnostics */
        }
    }
    return STATUS_SUCCESS;
}

static NTSTATUS Q2qReleaseHardware(WDFDEVICE Device, WDFCMRESLIST Translated)
{
    PQ2Q_CTX c = Q2qGetCtx(Device);
    ULONG i;
    UNREFERENCED_PARAMETER(Translated);
    for (i = 0; i < CONN_COUNT; i++) {
        if (c->Target[i]) { WdfIoTargetClose(c->Target[i]); WdfObjectDelete(c->Target[i]); c->Target[i] = NULL; }
    }
    c->ConnCount = 0;
    if (c->HallVa) { MmUnmapIoSpace((PVOID)(ULONG_PTR)c->HallVa, 0x10); c->HallVa = NULL; }   /* 0.3.15; the poll timer is stopped */
    c->HallMapTried = 0;
    return STATUS_SUCCESS;
}

static NTSTATUS Q2qSelfManagedIoInit(WDFDEVICE Device)
{
    PQ2Q_CTX c = Q2qGetCtx(Device);
    BATTERY_MINIPORT_INFO_V1_1 info;
    NTSTATUS st;
    if (c->Role == 1) {   /* VBUS role: no battery class, just the 500 ms poll */
        Q2qVbusPoll(c);
        WdfTimerStart(c->Timer, WDF_REL_TIMEOUT_IN_MS(Q2Q_VBUS_POLL_MS));
        return STATUS_SUCCESS;
    }
    Q2qRefresh(c, FALSE);
    RtlZeroMemory(&info, sizeof(info));
    info.MajorVersion = BATTERY_CLASS_MAJOR_VERSION;
    info.MinorVersion = BATTERY_CLASS_MINOR_VERSION_1;
    info.Context = c;
    info.QueryTag = Q2qQueryTag;
    info.QueryInformation = Q2qQueryInformation;
    info.SetInformation = Q2qSetInformation;
    info.QueryStatus = Q2qQueryStatus;
    info.SetStatusNotify = Q2qSetStatusNotify;
    info.DisableStatusNotify = Q2qDisableStatusNotify;
    info.Pdo = WdfDeviceWdmGetPhysicalDevice(Device);
    info.DeviceName = NULL;
    info.Fdo = WdfDeviceWdmGetDeviceObject(Device);
    WdfWaitLockAcquire(c->ClassLock, NULL);
    st = BatteryClassInitializeDevice((PBATTERY_MINIPORT_INFO)&info, &c->ClassHandle);
    WdfWaitLockRelease(c->ClassLock);
    if (!NT_SUCCESS(st)) return st;
    Q2qBatLink(c, TRUE);   /* 0.3 */
    WdfTimerStart(c->Timer, WDF_REL_TIMEOUT_IN_MS(Q2Q_POLL_MS));
    return STATUS_SUCCESS;
}

static VOID Q2qSelfManagedIoCleanup(WDFDEVICE Device)
{
    PQ2Q_CTX c = Q2qGetCtx(Device);
    Q2qBatLink(c, FALSE);   /* 0.3: boost off + unlink before the targets close; 0.3.6: before the timer stops, so VBS0 cannot re-arm it (no-op for VBS0) */
    WdfTimerStop(c->Timer, TRUE);
    Q2qTempClose(c);   /* 0.3.20 */
    if (c->Role == 1) {   /* never leave the boost on */
        ExAcquireFastMutex(&g_BatMx);
        if (g_Bat) {
            WdfWaitLockAcquire(g_Bat->Lock, NULL);
            Q2qVbusOff(c, g_Bat);
            WdfWaitLockRelease(g_Bat->Lock);
        }
        ExReleaseFastMutex(&g_BatMx);
        Q2qVbusPublish(c);
    }
    WdfWaitLockAcquire(c->ClassLock, NULL);
    if (c->ClassHandle) { BatteryClassUnload(c->ClassHandle); c->ClassHandle = NULL; }
    WdfWaitLockRelease(c->ClassLock);
}

/* VBUS role: power-down (Sx, shutdown, D3) -> stop polling and drop the boost; back in D0 -> poll again */
static NTSTATUS Q2qSelfManagedIoSuspend(WDFDEVICE Device)
{
    PQ2Q_CTX c = Q2qGetCtx(Device);
    if (c->Role != 1) {   /* 0.3: BAT0 leaving D0: boost off, unlink */
        Q2qBatLink(c, FALSE);
        return STATUS_SUCCESS;
    }
    WdfTimerStop(c->Timer, TRUE);
    ExAcquireFastMutex(&g_BatMx);
    if (g_Bat) {
        WdfWaitLockAcquire(g_Bat->Lock, NULL);
        Q2qVbusOff(c, g_Bat);
        WdfWaitLockRelease(g_Bat->Lock);
    }
    ExReleaseFastMutex(&g_BatMx);
    Q2qVbusPublish(c);
    return STATUS_SUCCESS;
}

static NTSTATUS Q2qSelfManagedIoRestart(WDFDEVICE Device)
{
    PQ2Q_CTX c = Q2qGetCtx(Device);
    if (c->Role == 1) WdfTimerStart(c->Timer, WDF_REL_TIMEOUT_IN_MS(Q2Q_VBUS_POLL_MS));
    else if (c->ClassHandle) Q2qBatLink(c, TRUE);   /* 0.3: BAT0 back in D0 */
    return STATUS_SUCCESS;
}

static VOID Q2qIoDeviceControl(WDFQUEUE Queue, WDFREQUEST Request, size_t OutLen, size_t InLen, ULONG Code)
{
    /* 0.3.1: only IOCTLs battc did not take reach the WDF queue (see Q2qPreprocessDeviceControl) */
    UNREFERENCED_PARAMETER(Queue); UNREFERENCED_PARAMETER(OutLen); UNREFERENCED_PARAMETER(InLen); UNREFERENCED_PARAMETER(Code);
    WdfRequestComplete(Request, STATUS_NOT_SUPPORTED);
}

/* 0.3.1: battc gets the raw IRP before KMDF owns it (simbatt pattern); unsupported ones continue to the WDF queue. */
static NTSTATUS Q2qPreprocessDeviceControl(WDFDEVICE Device, PIRP Irp)
{
    PQ2Q_CTX c = Q2qGetCtx(Device);
    NTSTATUS st = STATUS_NOT_SUPPORTED;
    WdfWaitLockAcquire(c->ClassLock, NULL);
    if (c->ClassHandle) st = BatteryClassIoctl(c->ClassHandle, Irp);
    WdfWaitLockRelease(c->ClassLock);
    if (st == STATUS_NOT_SUPPORTED) {
        IoSkipCurrentIrpStackLocation(Irp);
        st = WdfDeviceWdmDispatchPreprocessedIrp(Device, Irp);
    }
    return st;
}

static NTSTATUS Q2qDeviceAdd(WDFDRIVER Driver, PWDFDEVICE_INIT Init)
{
    WDF_PNPPOWER_EVENT_CALLBACKS pnp;
    WDF_OBJECT_ATTRIBUTES attr;
    WDF_IO_QUEUE_CONFIG qc;
    WDF_TIMER_CONFIG tc;
    WDFDEVICE device;
    PQ2Q_CTX c;
    NTSTATUS st;
    WDFKEY key;
    UNREFERENCED_PARAMETER(Driver);
    WdfDeviceInitSetPowerPolicyOwnership(Init, TRUE);
    WDF_PNPPOWER_EVENT_CALLBACKS_INIT(&pnp);
    pnp.EvtDevicePrepareHardware = Q2qPrepareHardware;
    pnp.EvtDeviceReleaseHardware = Q2qReleaseHardware;
    pnp.EvtDeviceSelfManagedIoInit = Q2qSelfManagedIoInit;
    pnp.EvtDeviceSelfManagedIoCleanup = Q2qSelfManagedIoCleanup;
    pnp.EvtDeviceSelfManagedIoSuspend = Q2qSelfManagedIoSuspend;
    pnp.EvtDeviceSelfManagedIoRestart = Q2qSelfManagedIoRestart;
    WdfDeviceInitSetPnpPowerEventCallbacks(Init, &pnp);
    st = WdfDeviceInitAssignWdmIrpPreprocessCallback(Init, Q2qPreprocessDeviceControl, IRP_MJ_DEVICE_CONTROL, NULL, 0);  /* 0.3.1 */
    if (!NT_SUCCESS(st)) return st;
    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&attr, Q2Q_CTX);
    st = WdfDeviceCreate(&Init, &attr, &device);
    if (!NT_SUCCESS(st)) return st;
    c = Q2qGetCtx(device);
    RtlZeroMemory(c, sizeof(*c));
    c->Device = device;
    c->Tag = BATTERY_TAG_INVALID;
    c->NominalMv = 3880;
    if (NT_SUCCESS(WdfDeviceOpenRegistryKey(device, PLUGPLAY_REGKEY_DEVICE, KEY_READ, WDF_NO_OBJECT_ATTRIBUTES, &key))) {
        DECLARE_CONST_UNICODE_STRING(nv, L"NominalVoltage_mV");
        DECLARE_CONST_UNICODE_STRING(rn, L"Q2qRole");
        DECLARE_CONST_UNICODE_STRING(on, L"Q2qVbusObserve");
        ULONG v = 0;
        if (NT_SUCCESS(WdfRegistryQueryULong(key, &nv, &v)) && v >= 3000 && v <= 4500) c->NominalMv = v;
        v = 0;
        if (NT_SUCCESS(WdfRegistryQueryULong(key, &rn, &v)) && v == 1) c->Role = 1;
        v = 0;
        if (NT_SUCCESS(WdfRegistryQueryULong(key, &on, &v)) && v == 1) c->Observe = TRUE;
        WdfRegistryClose(key);
    }
    WDF_OBJECT_ATTRIBUTES_INIT(&attr);
    attr.ParentObject = device;
    if (!NT_SUCCESS(st = WdfWaitLockCreate(&attr, &c->Lock))) return st;
    if (!NT_SUCCESS(st = WdfWaitLockCreate(&attr, &c->ClassLock))) return st;
    WDF_TIMER_CONFIG_INIT(&tc, Q2qTimer);  /* one-shot, re-armed by Q2qTimer (passive timers cannot be periodic) */
    tc.AutomaticSerialization = FALSE;
    WDF_OBJECT_ATTRIBUTES_INIT(&attr);
    attr.ParentObject = device;
    attr.ExecutionLevel = WdfExecutionLevelPassive;
    if (!NT_SUCCESS(st = WdfTimerCreate(&tc, &attr, &c->Timer))) return st;
    WDF_IO_QUEUE_CONFIG_INIT_DEFAULT_QUEUE(&qc, WdfIoQueueDispatchParallel);
    qc.EvtIoDeviceControl = Q2qIoDeviceControl;
    qc.PowerManaged = WdfFalse;
    if (!NT_SUCCESS(st = WdfIoQueueCreate(device, &qc, WDF_NO_OBJECT_ATTRIBUTES, NULL))) return st;
    return STATUS_SUCCESS;
}

NTSTATUS DriverEntry(PDRIVER_OBJECT DriverObject, PUNICODE_STRING RegistryPath)
{
    WDF_DRIVER_CONFIG cfg;
    ExInitializeFastMutex(&g_BatMx);   /* 0.3 */
    WDF_DRIVER_CONFIG_INIT(&cfg, Q2qDeviceAdd);
    cfg.DriverPoolTag = Q2Q_TAG;
    return WdfDriverCreate(DriverObject, RegistryPath, WDF_NO_OBJECT_ATTRIBUTES, &cfg, WDF_NO_HANDLE);
}
