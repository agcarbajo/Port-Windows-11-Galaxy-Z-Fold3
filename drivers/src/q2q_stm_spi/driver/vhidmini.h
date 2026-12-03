/*++

Copyright (C) Microsoft Corporation, All Rights Reserved

Module Name:

    vhidmini.h

Abstract:

    This module contains the type definitions for the driver

Environment:

    Windows Driver Framework (WDF)

--*/

#ifdef _KERNEL_MODE
#include <ntddk.h>
#else
#include <windows.h>
#endif

#include <ntddk.h>
#include <wdm.h>
#include <ntstrsafe.h>

#include <wdf.h>

#include <hidport.h>  // located in $(DDK_INC_PATH)/wdm

#include <spb.h>

#include "common.h"
#include "q2q_stm_protocol.h"

#define RESHUB_USE_HELPER_ROUTINES
#include "reshub.h"

typedef UCHAR HID_REPORT_DESCRIPTOR, *PHID_REPORT_DESCRIPTOR;

DRIVER_INITIALIZE                   DriverEntry;
EVT_WDF_DRIVER_DEVICE_ADD           EvtDeviceAdd;
EVT_WDF_TIMER                       EvtTimerFunc;
EVT_WDF_OBJECT_CONTEXT_CLEANUP      EvtDriverCleanup;

EVT_WDF_DEVICE_PREPARE_HARDWARE      OnPrepareHardware;
EVT_WDF_DEVICE_RELEASE_HARDWARE      OnReleaseHardware;
EVT_WDF_DEVICE_D0_ENTRY              OnD0Entry;
EVT_WDF_DEVICE_D0_EXIT               OnD0Exit;

typedef struct _DEVICE_CONTEXT
{
    WDFDEVICE               Device;
    WDFQUEUE                DefaultQueue;
    WDFQUEUE                ManualQueue;
    HID_DEVICE_ATTRIBUTES   HidDeviceAttributes;
    BYTE                    DeviceData;
    HID_DESCRIPTOR          HidDescriptor;
    PHID_REPORT_DESCRIPTOR  ReportDescriptor;
    BOOLEAN                 ReadReportDescFromRegistry;

    LARGE_INTEGER           PeripheralId;
    WDFINTERRUPT            Interrupt;
    WDFIOTARGET             SpbController;
    UCHAR                   ConnectionType;
    WDFWAITLOCK             StateLock;
    Q2Q_STM_STATE           TouchState;
    ULONG                   SpiFrames;
    BOOLEAN                 DiagnosticRecorded;
    BOOLEAN                 SpiScanRestoreNeeded;
    WDFTIMER                SpiTimer;
    volatile LONG           SpiPolling;
    ULONG                   SpiPolls;
    ULONG                   SpiPollFailures;
    NTSTATUS                SpiLastStatus;
    Q2Q_STM_REPORT_QUEUE     InputReports;
    WDFMEMORY               ReportDescriptorMemory;
    BOOLEAN                 InvertY;
    BOOLEAN                 InvertX;
    BOOLEAN                 ExchangeXY;

} DEVICE_CONTEXT, *PDEVICE_CONTEXT;

WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(DEVICE_CONTEXT, GetDeviceContext);

typedef struct _QUEUE_CONTEXT
{
    WDFQUEUE                Queue;
    PDEVICE_CONTEXT         DeviceContext;
    UCHAR                   OutputReport;

} QUEUE_CONTEXT, *PQUEUE_CONTEXT;

WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(QUEUE_CONTEXT, GetQueueContext);

NTSTATUS
QueueCreate(
    _In_  WDFDEVICE         Device,
    _Out_ WDFQUEUE          *Queue
    );

typedef struct _MANUAL_QUEUE_CONTEXT
{
    WDFQUEUE                Queue;
    PDEVICE_CONTEXT         DeviceContext;
    WDFTIMER                Timer;

} MANUAL_QUEUE_CONTEXT, *PMANUAL_QUEUE_CONTEXT;

WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(MANUAL_QUEUE_CONTEXT, GetManualQueueContext);

NTSTATUS
ManualQueueCreate(
    _In_  WDFDEVICE         Device,
    _Out_ WDFQUEUE          *Queue
    );

NTSTATUS
ReadReport(
    _In_  PQUEUE_CONTEXT    QueueContext,
    _In_  WDFREQUEST        Request,
    _Always_(_Out_)
          BOOLEAN*          CompleteRequest
    );

NTSTATUS
WriteReport(
    _In_  PQUEUE_CONTEXT    QueueContext,
    _In_  WDFREQUEST        Request
    );

NTSTATUS
GetFeature(
    _In_  PQUEUE_CONTEXT    QueueContext,
    _In_  WDFREQUEST        Request
    );

NTSTATUS
SetFeature(
    _In_  PQUEUE_CONTEXT    QueueContext,
    _In_  WDFREQUEST        Request
    );

NTSTATUS
GetInputReport(
    _In_  PQUEUE_CONTEXT    QueueContext,
    _In_  WDFREQUEST        Request
    );

NTSTATUS
SetOutputReport(
    _In_  PQUEUE_CONTEXT    QueueContext,
    _In_  WDFREQUEST        Request
    );

NTSTATUS
GetString(
    _In_  WDFREQUEST        Request
    );

NTSTATUS
GetIndexedString(
    _In_  WDFREQUEST        Request
    );

NTSTATUS
GetStringId(
    _In_  WDFREQUEST        Request,
    _Out_ ULONG            *StringId,
    _Out_ ULONG            *LanguageId
    );

NTSTATUS
RequestCopyFromBuffer(
    _In_  WDFREQUEST        Request,
    _In_  PVOID             SourceBuffer,
    _When_(NumBytesToCopyFrom == 0, __drv_reportError(NumBytesToCopyFrom cannot be zero))
    _In_  size_t            NumBytesToCopyFrom
    );

NTSTATUS
RequestGetHidXferPacket_ToReadFromDevice(
    _In_  WDFREQUEST        Request,
    _Out_ HID_XFER_PACKET  *Packet
    );

NTSTATUS
RequestGetHidXferPacket_ToWriteToDevice(
    _In_  WDFREQUEST        Request,
    _Out_ HID_XFER_PACKET  *Packet
    );

BOOLEAN
OnInterruptIsr(
    _In_  WDFINTERRUPT FxInterrupt,
    _In_  ULONG        MessageID
);

/* q2q fold (2026-11-17): the cover panel's STM fts9cu59 is on I2C (Q2Q_STM_FOLD_I2C build); the inner fts9cu80f on SPI */
#ifdef Q2Q_STM_FOLD_I2C
#define Q2Q_STM_BUS_TYPE CM_RESOURCE_CONNECTION_TYPE_SERIAL_I2C
#else
#define Q2Q_STM_BUS_TYPE CM_RESOURCE_CONNECTION_TYPE_SERIAL_SPI
#endif

#ifdef Q2Q_STM_FOLD_BB
/* q2q fold 0.4.0.0: GPIO transport of the cover touch, q2q_stm_gpio.c (no SPB target, no SE17/GSI) */
NTSTATUS Q2qBbOpen(VOID);
VOID Q2qBbClose(VOID);
NTSTATUS Q2qBbWriteRead(const UCHAR *Tx, ULONG TxLength, UCHAR *Rx, ULONG RxLength);
BOOLEAN Q2qBbShouldRead(VOID);
extern ULONG Q2qBbVals[16];
extern ULONG Q2qBbTaps[8];   /* raw x << 16 | y of the last touch-downs */
extern ULONG Q2qBbTapCount;
#endif

NTSTATUS
Q2qSpiStart(PDEVICE_CONTEXT Device);
NTSTATUS
Q2qSpiStop(PDEVICE_CONTEXT Device);
NTSTATUS
Q2qSpiInitialize(PDEVICE_CONTEXT Device);
BOOLEAN
Q2qSpiInterrupt(PDEVICE_CONTEXT Device);
VOID
Q2qSpiDeliver(PDEVICE_CONTEXT Device);
VOID
Q2qSpiRecordStatus(PDEVICE_CONTEXT Device, NTSTATUS Status);
VOID
msleep(ULONG Milliseconds);

NTSTATUS
SpbDeviceOpen(
    _In_  PDEVICE_CONTEXT  pDevice
);
VOID
SpbDeviceClose(
    _In_  PDEVICE_CONTEXT  pDevice
);
VOID
SpbDeviceWrite(
    _In_ PDEVICE_CONTEXT pDevice,
    _In_ PVOID pInputBuffer,
    _In_ size_t inputBufferLength
);
NTSTATUS
SpbWriteRead(
	_In_                            PDEVICE_CONTEXT pDevice,
	_In_reads_(SendLength)          PVOID           SendData,
	_In_                            USHORT          SendLength,
	_Out_writes_(Length)            PVOID           Data,
	_In_                            USHORT          Length,
	_In_                            ULONG           DelayUs
);

NTSTATUS
ReadDescriptorFromRegistry(
    WDFDEVICE Device
);
NTSTATUS
CheckRegistryForDescriptor(
    WDFDEVICE Device
);

//
// Misc definitions
//
#define CONTROL_FEATURE_REPORT_ID   0x54

//
// These are the device attributes returned by the mini driver in response
// to IOCTL_HID_GET_DEVICE_ATTRIBUTES.
//
#define HIDMINI_PID             0xFEED
#define HIDMINI_VID             0xDEED
#define HIDMINI_VERSION         0x0101
