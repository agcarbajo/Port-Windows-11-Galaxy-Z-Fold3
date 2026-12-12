/** @file
  q2q (Galaxy Z Fold3, SM-F926B) SPU bring-up probe, 2026-12-09 (fingerprint phase B step 1.

  Goal of the trial: the secure processor (SPSS, PAS 14) runs and its GLINK edge comes up, i.e. the SPU announces its
  channels (Android: sp_kernel, sp_ssr and the spcom application channels). Under Windows nothing boots the SPU: the
  RMB register sp2soc (0x1881020) reads 0, and Qualcomm's SPSSDxe builds the image name from the chip version
  (\image\spss2p on this v2 SoC) while the phone only carries \image\spss1p (Android spss_utils prod name).

  ONE-SHOT, at ReadyToBoot, only if \q2q\spss-pil.once exists on a FAT volume (it is deleted, and its absence checked,
  BEFORE anything else, so a hang or reset here cannot repeat at the next boot):
    1. read the SPSS status registers (read only);
    2. vote the SPU rails on from APPS RSC DRV2 as one AMC: RPMh XOB vreg.sp (cmd-db 0x45000) and gpio.sp (0x45100),
       enable register +4 = 1 (Android: spcom vreg_sp-supply / gpio_sp-supply; SPSSDxe: /pm/vreg.sp/en, /pm/gpiob7/en);
    3. if init-done (bit 24) is clear: PILDxe ProcessPilImage(L"SPSS") = the [SPSS] entry of this image's uefipil.cfg
       (apnhlos, PAS 14, 0x8B51C000 + 0x100000; ImagePath rewritten to \image\spss1p by the image builder). PILDxe calls
       SPSSDxe's PIL proxy (2B4DE7E9) for the pre/post-load steps;
    4. wait up to 5 s for init-done;
    5. GLINK SPSS edge, as Linux qcom_glink_spss (GPL-2.0 reference, reimplemented here): SMEM item 478 for host 8
       (24-byte descriptor + 2 KiB TX + 2 KiB RX FIFO), descriptor address (64 bit) at 0x1885008 and size at 0x1885010,
       GLINK VERSION (v1, intent reuse) into the TX FIFO and IPCC MPROC send client 16 signal 0;
    6. poll the RX FIFO for up to 3 s: answer VERSION with VERSION_ACK, record every command and the channel names of
       OPEN requests. No channel is opened or acknowledged; nothing else is written.
  Result: volatile variable Q2qSpssProbe (BS|RT, GUID below), read by the Windows hook.

  SPDX-License-Identifier: GPL-2.0-only
**/

#include <Uefi.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DxeServicesTableLib.h>
#include <Library/IoLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiRuntimeServicesTableLib.h>
#include <Protocol/SimpleFileSystem.h>
#include <Protocol/BlockIo.h>

// ---- RPMh APPS RSC DRV2 (same layout as Q2qL3cVoteDxe) ----
#define DRV2_BASE            0x18220000UL
#define TCS_BASE             (DRV2_BASE + 0xD00)
#define TCS_STRIDE           0x2A0
#define CMD_STRIDE           0x14
#define RSC_DRV_ID           0x00
#define DRV_PRNT_CHLD_CONFIG 0x0C
#define IRQ_ENABLE           0x00
#define IRQ_STATUS           0x04
#define IRQ_CLEAR            0x08
#define TCS_WAIT_FOR_CMPL    0x10
#define TCS_CONTROL          0x14
#define TCS_STATUS           0x18
#define TCS_CMD_ENABLE       0x1C
#define CMD_MSGID            0x30
#define CMD_ADDR             0x34
#define CMD_DATA             0x38
#define CMD_STATUS           0x3C
#define AMC_MODE_ENABLE      BIT16
#define AMC_MODE_TRIGGER     BIT24
#define MSGID_VALUE          (8 | BIT8 | BIT16)
#define CMD_STATUS_ISSUED    BIT8
#define CMD_STATUS_COMPL     BIT16
#define EXPECTED_TCS         8
#define TCS_REG(Tcs, Reg)    (TCS_BASE + (Reg) + (UINTN)(Tcs) * TCS_STRIDE)
#define CMDN_REG(Tcs, N, Reg) (TCS_REG (Tcs, Reg) + (UINTN)(N) * CMD_STRIDE)

#define VREG_SP_EN           (0x45000UL + 4)
#define GPIO_SP_EN           (0x45100UL + 4)

// ---- SPSS registers (DT qcom,spss@1880000, qcom,spcom, qcom,spss_utils, glink spss) ----
#define SP2SOC_RMB           0x1881020UL    // bit 24 init done, bit 25 PBL done
#define SP2SOC_IRQ_STATUS    0x188101CUL
#define RMB_ERR              0x188103CUL
#define RMB_GP               0x1881100UL
#define RMB_ERR_SPARE2       0x1882014UL
#define SOC2SP_RMB           0x1881030UL
#define SP_DEBUG0            0x1886020UL
#define SP_DEBUG1            0x1886024UL
#define GLINK_SPSS_ADDR      0x1885008UL    // 64 bit
#define GLINK_SPSS_SIZE      0x1885010UL
#define INIT_DONE            BIT24
#define PBL_DONE             BIT25

#define IPCC_MPROC_SEND      (0x408000UL + 0x0C)
#define IPCC_SPSS_SIGNAL0    ((16U << 16) | 0)

// ---- GLINK native ----
#define SMEM_GLINK_NATIVE_XPRT_DESCRIPTOR  478
#define SPSS_REMOTE_PID      8
#define FIFO_SIZE            2048
#define GLINK_CMD_VERSION    0
#define GLINK_CMD_VERSION_ACK 1
#define GLINK_CMD_OPEN       2
#define GLINK_VERSION_1      1
#define GLINK_FEATURE_INTENT_REUSE BIT0

#pragma pack(1)
typedef struct {
  UINT32  TxTail;
  UINT32  TxHead;
  UINT32  TxFifoSize;
  UINT32  RxTail;
  UINT32  RxHead;
  UINT32  RxFifoSize;
} GLINK_SPSS_CFG;

#define MAX_CMDS   24
#define MAX_NAMES  8
#define NAME_LEN   32
typedef struct {
  UINT32  Version;              // 1
  UINT32  Stage;                // last stage reached (see Q2qSpssReadyToBoot)
  UINT32  MarkerVolume;
  UINT32  DeleteStatus;
  UINT32  RecheckStatus;
  UINT32  BlkHandles;
  UINT32  FsHandles;
  UINT32  RegsBefore[8];        // SP2SOC_RMB, IRQ_STATUS, RMB_ERR, RMB_GP, ERR_SPARE2, SOC2SP_RMB, DEBUG0, DEBUG1
  UINT32  VoteResult;           // 0 ok, 1 bad version/config, 2 no free TCS, 3 timeout, 4 not issued
  UINT32  VoteTcs;
  UINT32  VoteCmdStatus[2];
  UINT32  VotePolls;
  UINT64  PilStatus;            // ProcessPilImage(L"SPSS"); 0xFFFF... = not called
  UINT32  WaitMs;               // ms until init done (or the timeout)
  UINT32  RegsAfter[8];
  UINT64  SmemStatus;
  UINT64  SmemAddr;
  UINT32  SmemSize;
  UINT32  SmemFlags;
  UINT64  AddrReadback;
  UINT32  SizeReadback;
  UINT32  TxHead;
  UINT32  RxHeadFinal;
  UINT32  RxTailFinal;
  UINT32  TxTailFinal;
  UINT32  GlinkMs;
  UINT32  NumCmds;
  UINT32  Cmds[MAX_CMDS][2];    // (cmd | param1 << 16), param2
  UINT32  NumNames;
  CHAR8   Names[MAX_NAMES][NAME_LEN];
} Q2Q_SPSS_PROBE;
#pragma pack()

typedef EFI_STATUS (EFIAPI *Q2Q_PIL_PROCESS_IMAGE)(IN CHAR16 *Name);
typedef struct {
  UINT64                   Revision;
  Q2Q_PIL_PROCESS_IMAGE    ProcessPilImage;
} Q2Q_PIL_PROTOCOL;

// SmemDxe protocol (QcomPkg EFISmem.h): +0x18 = smem_alloc_ex(params), checked in SmemDxe.efi (0x144c -> 0x2114):
// params { u32 remote_host; u32 smem_type; u32 size; u32 pad; void *buffer; u32 flags }.
typedef struct {
  UINT32  RemoteHost;
  UINT32  SmemType;
  UINT32  Size;
  UINT32  Pad;
  VOID    *Buffer;
  UINT32  Flags;
  UINT32  Pad2;
} Q2Q_SMEM_PARAMS;
typedef EFI_STATUS (EFIAPI *Q2Q_SMEM_EX)(IN OUT Q2Q_SMEM_PARAMS *Params);
typedef struct {
  UINT64       Revision;
  VOID         *Alloc;
  VOID         *GetAddr;
  Q2Q_SMEM_EX  AllocEx;
  Q2Q_SMEM_EX  GetAddrEx;
} Q2Q_SMEM_PROTOCOL;

STATIC EFI_GUID  mVarGuid = { 0x4f14baf0, 0x498d, 0x4295, { 0xa2, 0x6e, 0x76, 0x9b, 0x8c, 0xab, 0xe7, 0xf0 } };
STATIC EFI_GUID  mReadyToBootGuid = { 0x7ce88fb3, 0x4bd7, 0x4679, { 0x87, 0xa8, 0xa8, 0xd8, 0xde, 0xe5, 0x0d, 0x2b } };
STATIC EFI_GUID  mPilGuid = { 0x1f4f1da3, 0x4d8d, 0x4894, { 0xba, 0x2a, 0x13, 0xd3, 0x20, 0x7f, 0x97, 0x39 } };
STATIC EFI_GUID  mSmemGuid = { 0xf4e5c7d0, 0xd239, 0x47cb, { 0xaa, 0xcd, 0x7f, 0x66, 0xef, 0x76, 0x32, 0x38 } };
STATIC EFI_EVENT mEvent;
STATIC Q2Q_SPSS_PROBE  mR;
STATIC EFI_FILE_PROTOCOL  *mTrace;

#define SPSS_REGION_BASE     0x1880000UL    // not in the q2q UEFI MMU map (sp3: Synchronous Exception in MmioRead32)
#define SPSS_REGION_SIZE     0x10000UL

// One line "<text> 0x<16 hex>\r\n" appended to \q2q\sp3-trace.txt and flushed, before the step it names.
STATIC
VOID
Crumb (
  IN CONST CHAR8  *Text,
  IN UINT64       Value
  )
{
  CHAR8  Line[112];
  UINTN  N;
  UINTN  I;

  if (mTrace == NULL) {
    return;
  }

  for (N = 0; (Text[N] != 0) && (N < 80); N++) {
    Line[N] = Text[N];
  }

  Line[N++] = ' ';
  Line[N++] = '0';
  Line[N++] = 'x';
  for (I = 0; I < 16; I++) {
    Line[N++] = "0123456789ABCDEF"[(Value >> (60 - 4 * I)) & 0xF];
  }

  Line[N++] = '\r';
  Line[N++] = '\n';
  mTrace->Write (mTrace, &N, Line);
  mTrace->Flush (mTrace);
}

// Map 0x1880000..+0x10000 as uncached device memory through GCD (ArmPkg CpuDxe then builds the page table entries).
STATIC
EFI_STATUS
MapSpssRegion (
  VOID
  )
{
  EFI_GCD_MEMORY_SPACE_DESCRIPTOR  D;
  EFI_STATUS                       Status;

  Status = gDS->GetMemorySpaceDescriptor (SPSS_REGION_BASE, &D);
  Crumb ("gcd descriptor status", Status);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  Crumb ("gcd type/attributes", ((UINT64)D.GcdMemoryType << 56) | (D.Attributes & 0x00FFFFFFFFFFFFFFULL));
  if (D.GcdMemoryType == EfiGcdMemoryTypeNonExistent) {
    Status = gDS->AddMemorySpace (EfiGcdMemoryTypeMemoryMappedIo, SPSS_REGION_BASE, SPSS_REGION_SIZE, EFI_MEMORY_UC | EFI_MEMORY_XP);
    Crumb ("gcd add mmio", Status);
    if (EFI_ERROR (Status)) {
      return Status;
    }
  } else if (D.GcdMemoryType != EfiGcdMemoryTypeMemoryMappedIo) {
    return EFI_UNSUPPORTED;
  }

  Status = gDS->SetMemorySpaceAttributes (SPSS_REGION_BASE, SPSS_REGION_SIZE, EFI_MEMORY_UC | EFI_MEMORY_XP);
  Crumb ("gcd set attributes UC|XP", Status);
  return Status;
}

STATIC
VOID
Publish (
  VOID
  )
{
  gRT->SetVariable (L"Q2qSpssProbe", &mVarGuid, EFI_VARIABLE_BOOTSERVICE_ACCESS | EFI_VARIABLE_RUNTIME_ACCESS,
                    sizeof (mR), &mR);
}

STATIC
VOID
ReadRegs (
  OUT UINT32  *Regs
  )
{
  Regs[0] = MmioRead32 (SP2SOC_RMB);
  Regs[1] = MmioRead32 (SP2SOC_IRQ_STATUS);
  Regs[2] = MmioRead32 (RMB_ERR);
  Regs[3] = MmioRead32 (RMB_GP);
  Regs[4] = MmioRead32 (RMB_ERR_SPARE2);
  Regs[5] = MmioRead32 (SOC2SP_RMB);
  Regs[6] = MmioRead32 (SP_DEBUG0);
  Regs[7] = MmioRead32 (SP_DEBUG1);
}

// One-shot marker, as Q2qIpaPilDxe: TRUE only if \q2q\spss-pil.once existed and is gone now.
STATIC
BOOLEAN
ConsumeMarker (
  VOID
  )
{
  EFI_HANDLE                       *Handles;
  UINTN                            Count;
  UINTN                            Index;
  EFI_STATUS                       Status;
  EFI_SIMPLE_FILE_SYSTEM_PROTOCOL  *Fs;
  EFI_FILE_PROTOCOL                *Root;
  EFI_FILE_PROTOCOL                *File;
  BOOLEAN                          Consumed;

  Consumed = FALSE;
  Handles  = NULL;
  Count    = 0;
  if (!EFI_ERROR (gBS->LocateHandleBuffer (ByProtocol, &gEfiBlockIoProtocolGuid, NULL, &Count, &Handles))) {
    mR.BlkHandles = (UINT32)Count;
    for (Index = 0; Index < Count; Index++) {
      gBS->ConnectController (Handles[Index], NULL, NULL, TRUE);
    }

    gBS->FreePool (Handles);
  }

  Handles = NULL;
  Count   = 0;
  Status       = gBS->LocateHandleBuffer (ByProtocol, &gEfiSimpleFileSystemProtocolGuid, NULL, &Count, &Handles);
  mR.FsHandles = (UINT32)Count;
  if (EFI_ERROR (Status)) {
    return FALSE;
  }

  mR.MarkerVolume = 0xFF;
  for (Index = 0; Index < Count; Index++) {
    if (EFI_ERROR (gBS->HandleProtocol (Handles[Index], &gEfiSimpleFileSystemProtocolGuid, (VOID **)&Fs))) {
      continue;
    }

    if (EFI_ERROR (Fs->OpenVolume (Fs, &Root))) {
      continue;
    }

    Status = Root->Open (Root, &File, L"\\q2q\\spss-pil.once", EFI_FILE_MODE_READ | EFI_FILE_MODE_WRITE, 0);
    if (EFI_ERROR (Status)) {
      Root->Close (Root);
      continue;
    }

    mR.MarkerVolume  = (UINT32)Index;
    Status           = File->Delete (File);          // closes the handle in every case
    mR.DeleteStatus  = (UINT32)Status;
    Root->Flush (Root);
    Status           = Root->Open (Root, &File, L"\\q2q\\spss-pil.once", EFI_FILE_MODE_READ, 0);
    mR.RecheckStatus = (UINT32)Status;
    if (!EFI_ERROR (Status)) {
      File->Close (File);
    }

    Consumed = (mR.DeleteStatus == (UINT32)EFI_SUCCESS) && (Status == EFI_NOT_FOUND);
    // sp3b: breadcrumb file on the same FAT volume (written and flushed BEFORE every step; survives a hang or reset)
    if (Consumed &&
        !EFI_ERROR (Root->Open (Root, &mTrace, L"\\q2q\\sp3-trace.txt", EFI_FILE_MODE_READ | EFI_FILE_MODE_WRITE | EFI_FILE_MODE_CREATE, 0)))
    {
      mTrace->SetPosition (mTrace, MAX_UINT64);
    } else {
      mTrace = NULL;
    }

    Root->Close (Root);
    break;
  }

  gBS->FreePool (Handles);
  return Consumed;
}

STATIC
VOID
SetTrigger (
  IN UINTN    Tcs,
  IN BOOLEAN  Trigger
  )
{
  UINT32  Enable;

  Enable  = MmioRead32 (TCS_REG (Tcs, TCS_CONTROL));
  Enable &= ~AMC_MODE_TRIGGER;
  MmioWrite32 (TCS_REG (Tcs, TCS_CONTROL), Enable);
  Enable &= ~AMC_MODE_ENABLE;
  MmioWrite32 (TCS_REG (Tcs, TCS_CONTROL), Enable);
  if (Trigger) {
    Enable = AMC_MODE_ENABLE;
    MmioWrite32 (TCS_REG (Tcs, TCS_CONTROL), Enable);
    Enable |= AMC_MODE_TRIGGER;
    MmioWrite32 (TCS_REG (Tcs, TCS_CONTROL), Enable);
  }
}

// vreg.sp and gpio.sp enable as ONE active-only AMC with two commands (Linux rpmh-rsc __tcs_buffer_write).
STATIC
VOID
VoteSpRails (
  VOID
  )
{
  STATIC CONST UINT32  Addr[2] = { VREG_SP_EN, GPIO_SP_EN };
  UINT32               DrvId, Config, NumTcs, Ncpt, IrqEnable, IrqStatus, Sts;
  UINTN                Index, Tcs;
  EFI_TPL              OldTpl;

  mR.VoteTcs    = 0xFF;
  OldTpl        = gBS->RaiseTPL (TPL_NOTIFY);
  DrvId         = MmioRead32 (DRV2_BASE + RSC_DRV_ID);
  Config        = MmioRead32 (DRV2_BASE + DRV_PRNT_CHLD_CONFIG);
  NumTcs        = (Config >> (6 * 2)) & 0x3F;
  Ncpt          = (Config >> 27) & 0x1F;
  if ((((DrvId >> 16) & 0xFF) != 2) || (NumTcs != EXPECTED_TCS) || (Ncpt < 2)) {
    mR.VoteResult = 1;
    goto Done;
  }

  IrqEnable = MmioRead32 (TCS_BASE + IRQ_ENABLE);
  IrqStatus = MmioRead32 (TCS_BASE + IRQ_STATUS);
  Tcs       = 0xFF;
  for (Index = 0; Index < EXPECTED_TCS; Index++) {
    UINTN  C = (Index < 2) ? Index : (EXPECTED_TCS + 1 - Index);

    if ((MmioRead32 (TCS_REG (C, TCS_STATUS)) != 0) && (MmioRead32 (TCS_REG (C, TCS_CONTROL)) == 0) &&
        (MmioRead32 (TCS_REG (C, TCS_CMD_ENABLE)) == 0) && ((IrqEnable & (1U << C)) == 0) && ((IrqStatus & (1U << C)) == 0))
    {
      Tcs = C;
      break;
    }
  }

  if (Tcs == 0xFF) {
    mR.VoteResult = 2;
    goto Done;
  }

  mR.VoteTcs = (UINT32)Tcs;
  MmioWrite32 (TCS_REG (Tcs, TCS_CMD_ENABLE), 0);
  for (Index = 0; Index < 2; Index++) {
    MmioWrite32 (CMDN_REG (Tcs, Index, CMD_MSGID), MSGID_VALUE);
    MmioWrite32 (CMDN_REG (Tcs, Index, CMD_ADDR), Addr[Index]);
    MmioWrite32 (CMDN_REG (Tcs, Index, CMD_DATA), 1);
  }

  MmioWrite32 (TCS_REG (Tcs, TCS_WAIT_FOR_CMPL), BIT0 | BIT1);
  MmioWrite32 (TCS_REG (Tcs, TCS_CMD_ENABLE), BIT0 | BIT1);
  SetTrigger (Tcs, TRUE);
  mR.VoteResult = 3;
  for (mR.VotePolls = 0; mR.VotePolls < 2000; mR.VotePolls++) {     // 20 ms
    gBS->Stall (10);
    Sts = MmioRead32 (CMDN_REG (Tcs, 0, CMD_STATUS)) & MmioRead32 (CMDN_REG (Tcs, 1, CMD_STATUS));
    if (((Sts & CMD_STATUS_COMPL) != 0) && (MmioRead32 (TCS_REG (Tcs, TCS_STATUS)) != 0)) {
      mR.VoteResult = 0;
      break;
    }
  }

  mR.VoteCmdStatus[0] = MmioRead32 (CMDN_REG (Tcs, 0, CMD_STATUS));
  mR.VoteCmdStatus[1] = MmioRead32 (CMDN_REG (Tcs, 1, CMD_STATUS));
  if ((mR.VoteResult == 0) && (((mR.VoteCmdStatus[0] & mR.VoteCmdStatus[1]) & CMD_STATUS_ISSUED) == 0)) {
    mR.VoteResult = 4;
  }

  if (mR.VoteResult == 0) {
    SetTrigger (Tcs, FALSE);
    MmioWrite32 (TCS_REG (Tcs, TCS_CMD_ENABLE), 0);
    MmioWrite32 (TCS_REG (Tcs, TCS_WAIT_FOR_CMPL), 0);
    if ((MmioRead32 (TCS_BASE + IRQ_STATUS) & (1U << Tcs)) != 0) {
      MmioWrite32 (TCS_BASE + IRQ_CLEAR, 1U << Tcs);
    }
  }

Done:
  gBS->RestoreTPL (OldTpl);
}

// SMEM may be mapped as device memory in UEFI: byte accesses only (no unaligned wide loads/stores).
STATIC
VOID
ByteCopy (
  OUT VOID        *Dst,
  IN  CONST VOID  *Src,
  IN  UINT32      Count
  )
{
  volatile UINT8        *D = (volatile UINT8 *)Dst;
  CONST volatile UINT8  *S = (CONST volatile UINT8 *)Src;

  while (Count-- != 0) {
    *D++ = *S++;
  }
}

STATIC
VOID
FifoWrite (
  IN UINT8        *Fifo,
  IN OUT UINT32   *Head,
  IN CONST VOID   *Data,
  IN UINT32       Count
  )
{
  UINT32  Len;

  Len = MIN (Count, FIFO_SIZE - *Head);
  ByteCopy (Fifo + *Head, Data, Len);
  if (Len != Count) {
    ByteCopy (Fifo, (CONST UINT8 *)Data + Len, Count - Len);
  }

  *Head += Count;
  if (*Head >= FIFO_SIZE) {
    *Head -= FIFO_SIZE;
  }
}

STATIC
VOID
SendCmd (
  IN GLINK_SPSS_CFG  *Cfg,
  IN UINT16          Cmd,
  IN UINT16          Param1,
  IN UINT32          Param2
  )
{
  UINT32  Msg[2];
  UINT32  Head;

  Msg[0] = Cmd | ((UINT32)Param1 << 16);
  Msg[1] = Param2;
  Head   = MmioRead32 ((UINTN)&Cfg->TxHead);
  FifoWrite ((UINT8 *)(Cfg + 1), &Head, Msg, sizeof (Msg));
  Head = (Head + 7) & ~7U;
  if (Head >= FIFO_SIZE) {
    Head -= FIFO_SIZE;
  }

  MemoryFence ();
  MmioWrite32 ((UINTN)&Cfg->TxHead, Head);
  mR.TxHead = Head;
  MemoryFence ();
  MmioWrite32 (IPCC_MPROC_SEND, IPCC_SPSS_SIGNAL0);
}

STATIC
VOID
RxPeek (
  IN  UINT8   *Fifo,
  IN  UINT32  Tail,
  IN  UINT32  Offset,
  OUT VOID    *Data,
  IN  UINT32  Count
  )
{
  UINT32  Len;

  Tail += Offset;
  if (Tail >= FIFO_SIZE) {
    Tail -= FIFO_SIZE;
  }

  Len = MIN (Count, FIFO_SIZE - Tail);
  ByteCopy (Data, Fifo + Tail, Len);
  if (Len != Count) {
    ByteCopy ((UINT8 *)Data + Len, Fifo, Count - Len);
  }
}

STATIC
VOID
GlinkEdge (
  VOID
  )
{
  Q2Q_SMEM_PROTOCOL  *Smem;
  Q2Q_SMEM_PARAMS    P;
  GLINK_SPSS_CFG     *Cfg;
  UINT8              *RxFifo;
  UINT32             Head, Tail, Avail, Msg[2], Need, Quiet;
  EFI_STATUS         Status;

  mR.Stage = 40;
  Status   = gBS->LocateProtocol (&mSmemGuid, NULL, (VOID **)&Smem);
  if (EFI_ERROR (Status) || (Smem == NULL) || (Smem->AllocEx == NULL)) {
    mR.SmemStatus = (UINT64)Status | BIT62;
    return;
  }

  ZeroMem (&P, sizeof (P));
  P.RemoteHost  = SPSS_REMOTE_PID;
  P.SmemType    = SMEM_GLINK_NATIVE_XPRT_DESCRIPTOR;
  P.Size        = sizeof (GLINK_SPSS_CFG) + 2 * FIFO_SIZE;
  Crumb ("smem alloc_ex 478 host 8, size", P.Size);
  Status        = Smem->AllocEx (&P);
  Crumb ("smem status", Status);
  Crumb ("smem buffer", (UINT64)(UINTN)P.Buffer);
  mR.SmemStatus = (UINT64)Status;
  mR.SmemAddr   = (UINT64)(UINTN)P.Buffer;
  mR.SmemSize   = P.Size;
  mR.SmemFlags  = P.Flags;
  if (EFI_ERROR (Status) || (P.Buffer == NULL) || (P.Size != sizeof (GLINK_SPSS_CFG) + 2 * FIFO_SIZE)) {
    return;
  }

  // qcom_glink_spss_register(): sizes, rx_tail = tx_head = 0, then advertise (writeq addr, writel size).
  mR.Stage = 41;
  Cfg      = (GLINK_SPSS_CFG *)P.Buffer;
  RxFifo   = (UINT8 *)(Cfg + 1) + FIFO_SIZE;
  MmioWrite32 ((UINTN)&Cfg->TxFifoSize, FIFO_SIZE);
  MmioWrite32 ((UINTN)&Cfg->RxFifoSize, FIFO_SIZE);
  MmioWrite32 ((UINTN)&Cfg->RxTail, 0);
  MmioWrite32 ((UINTN)&Cfg->TxHead, 0);
  MemoryFence ();
#ifdef Q2Q_SP4_NO_GREET
  // sp4: the Windows driver q2qspss advertises the edge and runs GLINK from VERSION on (no half-open state).
  mR.Stage = 45;
  Crumb ("sp4: SMEM 478 ready, NOT advertised, no VERSION (Windows q2qspss does it)", (UINT64)(UINTN)P.Buffer);
  return;
#endif
  Crumb ("advertise at 0x1885008/0x1885010", GLINK_SPSS_ADDR);
  MmioWrite64 (GLINK_SPSS_ADDR, (UINT64)(UINTN)P.Buffer);
  MmioWrite32 (GLINK_SPSS_SIZE, P.Size);
  mR.AddrReadback = MmioRead64 (GLINK_SPSS_ADDR);
  mR.SizeReadback = MmioRead32 (GLINK_SPSS_SIZE);

  // qcom_glink_native_probe(): our VERSION first.
  mR.Stage = 42;
  Crumb ("send VERSION + IPCC 16:0", IPCC_MPROC_SEND);
  SendCmd (Cfg, GLINK_CMD_VERSION, GLINK_VERSION_1, GLINK_FEATURE_INTENT_REUSE);

  mR.Stage = 43;
  Quiet    = 0;
  for (mR.GlinkMs = 0; mR.GlinkMs < 3000; mR.GlinkMs++) {
    Head  = MmioRead32 ((UINTN)&Cfg->RxHead);
    Tail  = MmioRead32 ((UINTN)&Cfg->RxTail);
    if ((Head >= FIFO_SIZE) || (Tail >= FIFO_SIZE)) {
      mR.Stage = 49;                          // corrupt indices: stop reading
      break;
    }

    Avail = (Head >= Tail) ? (Head - Tail) : (FIFO_SIZE - Tail + Head);
    if (Avail < sizeof (Msg)) {
      if ((mR.NumNames > 0) && (++Quiet > 500)) {
        break;                                // 0.5 s without new commands after the first OPEN
      }

      gBS->Stall (1000);
      continue;
    }

    Quiet = 0;
    RxPeek (RxFifo, Tail, 0, Msg, sizeof (Msg));
    Need = sizeof (Msg);
    if ((Msg[0] & 0xFFFF) == GLINK_CMD_OPEN) {
      Need += (Msg[1] + 7) & ~7U;             // name_len (with NUL), padded to 8
      if ((Msg[1] > 255) || (Avail < Need)) {
        if (Msg[1] > 255) {
          mR.Stage = 48;
          break;
        }

        gBS->Stall (1000);
        continue;
      }

      if (mR.NumNames < MAX_NAMES) {
        RxPeek (RxFifo, Tail, sizeof (Msg), mR.Names[mR.NumNames], MIN (Msg[1], NAME_LEN - 1));
        mR.NumNames++;
      }
    } else if (((Msg[0] & 0xFFFF) != GLINK_CMD_VERSION) && ((Msg[0] & 0xFFFF) != GLINK_CMD_VERSION_ACK)) {
      // Unknown length: record it and stop parsing (nothing is consumed).
      if (mR.NumCmds < MAX_CMDS) {
        mR.Cmds[mR.NumCmds][0] = Msg[0];
        mR.Cmds[mR.NumCmds][1] = Msg[1];
        mR.NumCmds++;
      }

      mR.Stage = 47;
      break;
    }

    if (mR.NumCmds < MAX_CMDS) {
      mR.Cmds[mR.NumCmds][0] = Msg[0];
      mR.Cmds[mR.NumCmds][1] = Msg[1];
      mR.NumCmds++;
    }

    Tail += Need;
    if (Tail >= FIFO_SIZE) {
      Tail -= FIFO_SIZE;
    }

    MmioWrite32 ((UINTN)&Cfg->RxTail, Tail);
    if ((Msg[0] & 0xFFFF) == GLINK_CMD_VERSION) {
      // qcom_glink_receive_version(): same version -> VERSION_ACK with the common features.
      SendCmd (Cfg, GLINK_CMD_VERSION_ACK, GLINK_VERSION_1, Msg[1] & GLINK_FEATURE_INTENT_REUSE);
    }
  }

  mR.RxHeadFinal = MmioRead32 ((UINTN)&Cfg->RxHead);
  mR.RxTailFinal = MmioRead32 ((UINTN)&Cfg->RxTail);
  mR.TxTailFinal = MmioRead32 ((UINTN)&Cfg->TxTail);
  if (mR.Stage == 43) {
    mR.Stage = 50;
  }
}

// ---- sp3c: AOP QMP 'load_state spss on' (Linux pil-tz-generic qcom,signal-aop; protocol as qcom_aoss.c qmp_open/qmp_send,
// GPL-2.0 reference). DT qcom,qmp-aop@c300000 (msgram 0x400, mbox-desc-offset 0), doorbell IPCC MPROC client 0 signal 0.
#define QMP_BASE                 0x0C300000UL
#define QMP_MAGIC                0x4D41494CU
#define QMP_STATE_UP             0x0000FFFFU
#define QMP_UCORE_LINK_STATE     0x0C
#define QMP_UCORE_LINK_STATE_ACK 0x10
#define QMP_UCORE_CH_STATE       0x14
#define QMP_UCORE_CH_STATE_ACK   0x18
#define QMP_MCORE_LINK_STATE     0x24
#define QMP_MCORE_LINK_STATE_ACK 0x28
#define QMP_MCORE_CH_STATE       0x2C
#define QMP_MCORE_CH_STATE_ACK   0x30
#define QMP_MCORE_MBOX_SIZE      0x34
#define QMP_MCORE_MBOX_OFFSET    0x38
#define QMP_MSG_LEN              64
#define IPCC_AOP_SIGNAL0         ((0U << 16) | 0)

STATIC
BOOLEAN
QmpWait (
  IN UINTN   Reg,
  IN UINT32  Want,
  IN BOOLEAN Equal
  )
{
  UINTN  Ms;

  for (Ms = 0; Ms < 1000; Ms++) {
    if ((MmioRead32 (QMP_BASE + Reg) == Want) == Equal) {
      return TRUE;
    }

    gBS->Stall (1000);
  }

  return FALSE;
}

STATIC
VOID
AopLoadStateOn (
  VOID
  )
{
  STATIC CONST CHAR8  Msg[] = "{class: image, res: load_state, name: spss, val: on}";
  UINT32              Buf[QMP_MSG_LEN / 4];
  UINT32              Offset, Size, I;

  Crumb ("qmp magic:version", ((UINT64)MmioRead32 (QMP_BASE) << 32) | MmioRead32 (QMP_BASE + 4));
  Crumb ("qmp mcore link:ack", ((UINT64)MmioRead32 (QMP_BASE + QMP_MCORE_LINK_STATE) << 32) | MmioRead32 (QMP_BASE + QMP_MCORE_LINK_STATE_ACK));
  Crumb ("qmp mcore ch:ack", ((UINT64)MmioRead32 (QMP_BASE + QMP_MCORE_CH_STATE) << 32) | MmioRead32 (QMP_BASE + QMP_MCORE_CH_STATE_ACK));
  Crumb ("qmp ucore link:ch", ((UINT64)MmioRead32 (QMP_BASE + QMP_UCORE_LINK_STATE) << 32) | MmioRead32 (QMP_BASE + QMP_UCORE_CH_STATE));
  if ((MmioRead32 (QMP_BASE) != QMP_MAGIC) || (MmioRead32 (QMP_BASE + 4) != 1)) {
    Crumb ("qmp: bad magic/version, no message", 0);
    return;
  }

  Offset = MmioRead32 (QMP_BASE + QMP_MCORE_MBOX_OFFSET);
  Size   = MmioRead32 (QMP_BASE + QMP_MCORE_MBOX_SIZE);
  Crumb ("qmp mcore mbox offset:size", ((UINT64)Offset << 32) | Size);
  if ((Size < QMP_MSG_LEN + 4) || (Offset < 0x40) || (Offset + Size > 0x400)) {
    Crumb ("qmp: mailbox out of range, no message", 0);
    return;
  }

  if ((MmioRead32 (QMP_BASE + QMP_MCORE_CH_STATE_ACK) != QMP_STATE_UP) || (MmioRead32 (QMP_BASE + QMP_MCORE_LINK_STATE) != QMP_STATE_UP)) {
    // qmp_open(): ack the remote link state, local link up, wait ack; local channel up, wait remote channel; ack it; wait ack
    MmioWrite32 (QMP_BASE + QMP_UCORE_LINK_STATE_ACK, MmioRead32 (QMP_BASE + QMP_UCORE_LINK_STATE));
    MmioWrite32 (QMP_BASE + QMP_MCORE_LINK_STATE, QMP_STATE_UP);
    MmioWrite32 (IPCC_MPROC_SEND, IPCC_AOP_SIGNAL0);
    if (!QmpWait (QMP_MCORE_LINK_STATE_ACK, QMP_STATE_UP, TRUE)) {
      Crumb ("qmp: link ack timeout", MmioRead32 (QMP_BASE + QMP_MCORE_LINK_STATE_ACK));
      return;
    }

    MmioWrite32 (QMP_BASE + QMP_MCORE_CH_STATE, QMP_STATE_UP);
    MmioWrite32 (IPCC_MPROC_SEND, IPCC_AOP_SIGNAL0);
    if (!QmpWait (QMP_UCORE_CH_STATE, QMP_STATE_UP, TRUE)) {
      Crumb ("qmp: remote channel timeout", MmioRead32 (QMP_BASE + QMP_UCORE_CH_STATE));
      return;
    }

    MmioWrite32 (QMP_BASE + QMP_UCORE_CH_STATE_ACK, QMP_STATE_UP);
    MmioWrite32 (IPCC_MPROC_SEND, IPCC_AOP_SIGNAL0);
    if (!QmpWait (QMP_MCORE_CH_STATE_ACK, QMP_STATE_UP, TRUE)) {
      Crumb ("qmp: channel ack timeout", MmioRead32 (QMP_BASE + QMP_MCORE_CH_STATE_ACK));
      return;
    }

    Crumb ("qmp: opened here", 1);
  } else {
    Crumb ("qmp: already open", 0);
  }

  if (!QmpWait (Offset, 0, TRUE)) {
    Crumb ("qmp: mailbox busy, no message", MmioRead32 (QMP_BASE + Offset));
    return;
  }

  // qmp_send(): 64-byte zero-padded message as 32-bit words after the length word, then the length, kick, wait for empty
  ZeroMem (Buf, sizeof (Buf));
  CopyMem (Buf, Msg, sizeof (Msg) - 1);
  for (I = 0; I < QMP_MSG_LEN / 4; I++) {
    MmioWrite32 (QMP_BASE + Offset + 4 + 4 * I, Buf[I]);
  }

  MmioWrite32 (QMP_BASE + Offset, QMP_MSG_LEN);
  MmioRead32 (QMP_BASE + Offset);
  Crumb ("qmp: send load_state spss on, len", QMP_MSG_LEN);
  MmioWrite32 (IPCC_MPROC_SEND, IPCC_AOP_SIGNAL0);
  if (QmpWait (Offset, 0, TRUE)) {
    Crumb ("qmp: consumed by AOP", 0);
  } else {
    Crumb ("qmp: not consumed in 1 s, length cleared", MmioRead32 (QMP_BASE + Offset));
    MmioWrite32 (QMP_BASE + Offset, 0);
  }
}

STATIC
VOID
EFIAPI
Q2qSpssReadyToBoot (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  Q2Q_PIL_PROTOCOL  *Pil;
  EFI_STATUS        Status;

  gBS->CloseEvent (Event);
  // sp3b: the marker is consumed FIRST, before any register access; no marker = nothing at all is touched.
  mR.Stage = 1;
  if (!ConsumeMarker ()) {
    mR.Stage = 2;
    Publish ();
    return;
  }

  Crumb ("sp3b marker consumed, volume", mR.MarkerVolume);
  mR.Stage = 5;
  Status   = MapSpssRegion ();
  if (EFI_ERROR (Status)) {
    mR.Stage     = 6;                         // region not mappable: abort before any SPSS access
    mR.PilStatus = (UINT64)Status | BIT61;
    Crumb ("abort: SPSS region not mapped", Status);
    Publish ();
    return;
  }

  Crumb ("read SPSS regs (first access)", SP2SOC_RMB);
  ReadRegs (mR.RegsBefore);
  Crumb ("sp2soc rmb before", mR.RegsBefore[0]);
  mR.Stage = 10;
  Publish ();
  Crumb ("vote vreg.sp/gpio.sp", VREG_SP_EN);
  VoteSpRails ();
  Crumb ("vote result", ((UINT64)mR.VoteResult << 32) | mR.VoteTcs);
  mR.Stage = 15;
  AopLoadStateOn ();
  mR.Stage = 20;
  Publish ();
  if ((MmioRead32 (SP2SOC_RMB) & INIT_DONE) == 0) {
    Crumb ("ProcessPilImage(SPSS) begin", 14);
    Pil    = NULL;
    Status = gBS->LocateProtocol (&mPilGuid, NULL, (VOID **)&Pil);
    if (EFI_ERROR (Status) || (Pil == NULL) || (Pil->ProcessPilImage == NULL)) {
      mR.PilStatus = (UINT64)Status | BIT62;
      ReadRegs (mR.RegsAfter);
      Publish ();
      return;
    }

    mR.PilStatus = (UINT64)Pil->ProcessPilImage (L"SPSS");
  } else {
    mR.PilStatus = 0x5E5E;                    // already up: not loaded again
  }

  Crumb ("pil status", mR.PilStatus);
  Publish ();
  mR.Stage = 30;
  // sp3c: init-done may show in sp2soc_irq_status (DT qcom,spss-scsr-bits 24/25) as well as in the spcom RMB; sample both
  for (mR.WaitMs = 0; mR.WaitMs < 5000; mR.WaitMs++) {
    UINT32  Rmb = MmioRead32 (SP2SOC_RMB);
    UINT32  Irq = MmioRead32 (SP2SOC_IRQ_STATUS);

    if ((mR.WaitMs == 0) || (mR.WaitMs == 10) || (mR.WaitMs == 100) || (mR.WaitMs == 1000) || (mR.WaitMs == 2500) ||
        (mR.WaitMs == 4999))
    {
      Crumb ("t ms / irq_status:rmb", mR.WaitMs);
      Crumb ("  irq_status:rmb", ((UINT64)Irq << 32) | Rmb);
      Crumb ("  debug1:debug0", ((UINT64)MmioRead32 (SP_DEBUG1) << 32) | MmioRead32 (SP_DEBUG0));
      Crumb ("  err_spare2:rmb_err", ((UINT64)MmioRead32 (RMB_ERR_SPARE2) << 32) | MmioRead32 (RMB_ERR));
    }

    if (((Rmb | Irq) & INIT_DONE) != 0) {
      break;
    }

    gBS->Stall (1000);
  }

  ReadRegs (mR.RegsAfter);
  Crumb ("after wait: ms", mR.WaitMs);
  Crumb ("  irq_status:rmb", ((UINT64)mR.RegsAfter[1] << 32) | mR.RegsAfter[0]);
  Crumb ("  gp:rmb_err", ((UINT64)mR.RegsAfter[3] << 32) | mR.RegsAfter[2]);
  Crumb ("  soc2sp:err_spare2", ((UINT64)mR.RegsAfter[5] << 32) | mR.RegsAfter[4]);
  Crumb ("  debug1:debug0", ((UINT64)mR.RegsAfter[7] << 32) | mR.RegsAfter[6]);
  Publish ();
  if (((mR.RegsAfter[0] | mR.RegsAfter[1]) & INIT_DONE) == 0) {
    Crumb ("stop: SPU init-done not set, no GLINK", mR.RegsAfter[2]);
    return;                                   // SPU not up: no GLINK
  }

  Crumb ("glink edge begin (SMEM 478)", SMEM_GLINK_NATIVE_XPRT_DESCRIPTOR);
  GlinkEdge ();
  Crumb ("glink end: stage / names", ((UINT64)mR.Stage << 32) | mR.NumNames);
  Crumb ("glink commands received", mR.NumCmds);
  Publish ();
  if (mTrace != NULL) {
    mTrace->Close (mTrace);
    mTrace = NULL;
  }
}

EFI_STATUS
EFIAPI
Q2qSpssPilEntry (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  ZeroMem (&mR, sizeof (mR));
  mR.Version   = 1;
  mR.PilStatus = MAX_UINT64;
  mR.VoteTcs   = 0xFF;
  Publish ();
  return gBS->CreateEventEx (EVT_NOTIFY_SIGNAL, TPL_CALLBACK, Q2qSpssReadyToBoot, NULL, &mReadyToBootGuid, &mEvent);
}
