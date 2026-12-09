/** @file
  q2q Q2qL13cVoteDxe (2026-12-09, eSIM): copy of Q2qL3cVoteDxe (fingerprint eSE work) for pm8350c LDO13 = cmd-db 'ldoc13'
  (addr 0x41700, read from a dump of this phone's cmd-db with the same parser that gives ldoc3 0x41000 and
  ldoc2 0x42600), the nfc_pvdd 1.8 V supply of the NXP NFC/eSE combo (DT i2c@884000 pn547@2b nfc_pvdd-supply =
  regulator-pm8350c-l13, regulator-min/max 1800000, init-voltage 3000000: the same 3.0 V trap as L3C). The modem reports this
  chip as 'combo_euicc' (CP_ESE_RST); under Windows L13C is off and the eUICC never answers the ATR (esimdg3). Same order and
  checks as Q2qL3cVoteDxe: VOLTAGE 1800 mV, MODE 7 = HPM, and only in the enable build ENABLE 1.
  Build Q2qL13cSetDxe (Q2Q_L13C_ENABLE 0): voltage + mode only (setpoint check with the LDO off, as for L3C).
  Build Q2qL13cVoteDxe (Q2Q_L13C_ENABLE 1): voltage + mode + enable. Result record: volatile variable Q2qL13cVote (BS|RT).
  The description of the original follows.
**/
/** @file
  q2q Q2qL3cVoteDxe (2026-12-09, fingerprint eSE): clone of Q2qHk0VoteDxe (same APPS RSC DRV2 AMC path and checks)
  that sends the RPMh VRM votes of pm8350c LDO3 = cmd-db 'ldoc3' (addr 0x41000, read from a dump of this phone's cmd-db; the same dump gives ldoc2 0x42600, already validated by sns12/sns13), the 1.8 V supply of the K250A
  secure element (DT k250a@23 1p8_pvdd-supply = regulator-pm8350c-l3, regulator-min/max 1800000, init-voltage 3008000 = the
  setpoint found under Windows in es1). Order, as the Samsung k250a_rpmh_power() and the user's Ubuntu port: VOLTAGE 1800 mV
  (addr + 0), MODE 7 = HPM (addr + 8), and only in the enable build ENABLE 1 (addr + 4); each command is one AMC with
  completion before the next one; any failure stops the sequence (no enable after a failed voltage/mode).
  Build Q2qL3cSetDxe (Q2Q_L13C_ENABLE 0): voltage + mode only (the Windows probe then checks setpoint 1800 with the LDO still off).
  Build Q2qL3cVoteDxe (Q2Q_L13C_ENABLE 1): voltage + mode + enable. The vote lives until the next reset (RPMh state).
  Result record: volatile variable Q2qL3cVote (BS|RT). The original Q2qHk0VoteDxe description follows.
**/
#include <Uefi.h>
#include <Library/BaseMemoryLib.h>
#include <Library/IoLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiRuntimeServicesTableLib.h>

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
#define MSGID_VALUE          (8 | BIT8 | BIT16)     // CMD_MSGID_LEN | CMD_MSGID_RESP_REQ | CMD_MSGID_WRITE
#define CMD_STATUS_ISSUED    BIT8
#define CMD_STATUS_COMPL     BIT16

#ifndef Q2Q_L13C_ENABLE
#define Q2Q_L13C_ENABLE       0
#endif
#define LDOC13_ADDR          0x41700UL
#ifndef Q2Q_L13C_VEN
#define Q2Q_L13C_VEN         0
#endif
// 2026-12-09 (el2): after a completed enable, the pn547 VEN line as Android leaves it (sec_nfc 'en: 1, firm: 0, pvdd: 1'):
// TLMM gpio62 as GPIO output high with the DT nfc_enable_active config (function gpio, drive-strength 2 mA, bias-pull-up).
// TLMM layout as Q2qCoverTouchPowerDxe (CFG = 0x0F100000 + 0x1000 * pin, IO = CFG + 4; CFG: pull [1:0], func [5:2], drv [8:6],
// OE bit 9; IO: out bit 1). The SPI pins of p61 and the I2C pins of the NFC are not touched; firm (gpio201) neither.
#define TLMM_BASE            0x0F100000UL
#define TLMM_CFG(Pin)        (TLMM_BASE + 0x1000 * (Pin))
#define TLMM_IO(Pin)         (TLMM_CFG (Pin) + 4)
#define VEN_PIN              62
#ifndef Q2Q_VEN_DELAY_US
#define Q2Q_VEN_DELAY_US     1000      // el2/dg2: 1 ms; 2026-12-09 dg3: 20 ms (-DQ2Q_VEN_DELAY_US=20000, the NXP driver's msleep range)
#endif
#define VEN_CFG_ACTIVE       (BIT9 | 0x3)
#define TLMM_IO_OUT          BIT1
STATIC CONST UINT32  mCmdAddr[3] = { LDOC13_ADDR + 0x0, LDOC13_ADDR + 0x8, LDOC13_ADDR + 0x4 };   // voltage, mode, enable
STATIC CONST UINT32  mCmdData[3] = { 1800, 7, 1 };
#define CMD_COUNT            (Q2Q_L13C_ENABLE ? 3 : 2)

#define EXPECTED_TCS         8

#define TCS_REG(Tcs, Reg)    (TCS_BASE + (Reg) + (UINTN)(Tcs) * TCS_STRIDE)
#define CMD_REG(Tcs, Reg)    (TCS_REG (Tcs, Reg))   // command 0 only

STATIC EFI_GUID  mQ2qVarGuid = { 0x5b2e94d1, 0x7c38, 0x4f6a, { 0x9e, 0x21, 0x3d, 0x84, 0xb6, 0x0f, 0xa2, 0x17 } };
STATIC EFI_GUID  mReadyToBootGuid = { 0x7ce88fb3, 0x4bd7, 0x4679, { 0x87, 0xa8, 0xa8, 0xd8, 0xde, 0xe5, 0x0d, 0x2b } };

#define Q2Q_OK               0
#define Q2Q_BAD_VERSION      1
#define Q2Q_BAD_CONFIG       2
#define Q2Q_NO_FREE_TCS      3
#define Q2Q_TIMEOUT          4
#define Q2Q_NOT_COMPLETED    5
#define Q2Q_NOT_RUN          0xFFFFFFFF

#pragma pack(1)
typedef struct {
  UINT32  Version;              // 1
  UINT32  Result;               // Q2Q_*
  UINT32  DrvId;                // RSC_DRV_ID of drv-2
  UINT32  Config;               // DRV_PRNT_CHLD_CONFIG
  UINT32  NumTcs;               // decoded for drv 2
  UINT32  Ncpt;                 // commands per TCS
  UINT32  IrqEnable;
  UINT32  IrqStatusBefore;
  UINT32  Control[EXPECTED_TCS];
  UINT32  Status[EXPECTED_TCS];
  UINT32  CmdEnable[EXPECTED_TCS];
  UINT32  Cmd0Addr[EXPECTED_TCS];
  UINT32  Cmd0Data[EXPECTED_TCS];
  UINT32  Tcs;                  // TCS used, 0xFF none
  UINT32  Enable;               // Q2Q_L13C_ENABLE of this build
  UINT32  Sent;                 // commands completed
  UINT32  Addr[3];
  UINT32  Data[3];
  UINT32  Polls[3];             // 10 us polls until done
  UINT32  CmdStatusAfter[3];
  UINT32  TcsStatusAfter;
  UINT32  IrqStatusAfter;
  UINT32  ControlAfterCleanup;
  UINT32  CmdEnableAfterCleanup;
  UINT32  Ven;                  // 1 = VEN driven high (Q2Q_L13C_VEN builds, after a completed enable)
  UINT32  VenCfgBefore;
  UINT32  VenIoBefore;
  UINT32  VenCfgAfter;
  UINT32  VenIoAfter;
} Q2Q_IPA_VOTE_RESULT;
#pragma pack()

STATIC EFI_EVENT  mEvent;

STATIC
VOID
Publish (
  IN Q2Q_IPA_VOTE_RESULT  *Result
  )
{
  gRT->SetVariable (
         L"Q2qL13cVote",
         &mQ2qVarGuid,
         EFI_VARIABLE_BOOTSERVICE_ACCESS | EFI_VARIABLE_RUNTIME_ACCESS,
         sizeof (*Result),
         Result
         );
}

STATIC
VOID
SetTrigger (
  IN UINTN    Tcs,
  IN BOOLEAN  Trigger
  )
{
  UINT32  Enable;

  // Same order as Linux rpmh-rsc __tcs_set_trigger().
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

STATIC
VOID
EFIAPI
Q2qIpaVoteReadyToBoot (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  Q2Q_IPA_VOTE_RESULT  R;
  EFI_TPL              OldTpl;
  UINTN                Index;
  UINTN                Tcs;
  UINT32               Sts;

  gBS->CloseEvent (Event);
  ZeroMem (&R, sizeof (R));
  R.Version = 1;
  R.Result  = Q2Q_NOT_RUN;
  R.Tcs     = 0xFF;
  R.Enable  = Q2Q_L13C_ENABLE;

  OldTpl = gBS->RaiseTPL (TPL_NOTIFY);

  R.DrvId  = MmioRead32 (DRV2_BASE + RSC_DRV_ID);
  R.Config = MmioRead32 (DRV2_BASE + DRV_PRNT_CHLD_CONFIG);
  R.NumTcs = (R.Config >> (6 * 2)) & 0x3F;     // DRV_NUM_TCS_MASK << (DRV_NUM_TCS_SHIFT * drv_id)
  R.Ncpt   = (R.Config >> 27) & 0x1F;          // DRV_NCPT_MASK << DRV_NCPT_SHIFT
  if (((R.DrvId >> 16) & 0xFF) != 2) {
    R.Result = Q2Q_BAD_VERSION;
    goto Done;
  }

  if ((R.NumTcs != EXPECTED_TCS) || (R.Ncpt == 0)) {
    R.Result = Q2Q_BAD_CONFIG;
    goto Done;
  }

  R.IrqEnable       = MmioRead32 (TCS_BASE + IRQ_ENABLE);
  R.IrqStatusBefore = MmioRead32 (TCS_BASE + IRQ_STATUS);
  for (Index = 0; Index < EXPECTED_TCS; Index++) {
    R.Control[Index]   = MmioRead32 (TCS_REG (Index, TCS_CONTROL));
    R.Status[Index]    = MmioRead32 (TCS_REG (Index, TCS_STATUS));
    R.CmdEnable[Index] = MmioRead32 (TCS_REG (Index, TCS_CMD_ENABLE));
    R.Cmd0Addr[Index]  = MmioRead32 (CMD_REG (Index, CMD_ADDR));
    R.Cmd0Data[Index]  = MmioRead32 (CMD_REG (Index, CMD_DATA));
  }

  // First idle, unconfigured TCS with its IRQ disabled; active TCS (0, 1) first, then the wake ones from the end.
  Tcs = 0xFF;
  for (Index = 0; Index < EXPECTED_TCS; Index++) {
    UINTN  Candidate = (Index < 2) ? Index : (EXPECTED_TCS + 1 - Index);

    if ((R.Status[Candidate] != 0) && (R.Control[Candidate] == 0) && (R.CmdEnable[Candidate] == 0) &&
        ((R.IrqEnable & (1U << Candidate)) == 0) && ((R.IrqStatusBefore & (1U << Candidate)) == 0))
    {
      Tcs = Candidate;
      break;
    }
  }

  if (Tcs == 0xFF) {
    R.Result = Q2Q_NO_FREE_TCS;
    goto Done;
  }

  R.Tcs = (UINT32)Tcs;

  for (Index = 0; Index < CMD_COUNT; Index++) {
    R.Addr[Index] = mCmdAddr[Index];
    R.Data[Index] = mCmdData[Index];
    // Linux __tcs_buffer_write() for one command with wait_for_compl, then __tcs_set_trigger(true).
    MmioWrite32 (TCS_REG (Tcs, TCS_CMD_ENABLE), 0);
    MmioWrite32 (CMD_REG (Tcs, CMD_MSGID), MSGID_VALUE);
    MmioWrite32 (CMD_REG (Tcs, CMD_ADDR), mCmdAddr[Index]);
    MmioWrite32 (CMD_REG (Tcs, CMD_DATA), mCmdData[Index]);
    MmioWrite32 (TCS_REG (Tcs, TCS_WAIT_FOR_CMPL), BIT0);
    MmioWrite32 (TCS_REG (Tcs, TCS_CMD_ENABLE), BIT0);
    SetTrigger (Tcs, TRUE);

    R.Result = Q2Q_TIMEOUT;
    for (R.Polls[Index] = 0; R.Polls[Index] < 2000; R.Polls[Index]++) {      // 20 ms
      gBS->Stall (10);
      Sts = MmioRead32 (CMD_REG (Tcs, CMD_STATUS));
      if (((Sts & CMD_STATUS_COMPL) != 0) && (MmioRead32 (TCS_REG (Tcs, TCS_STATUS)) != 0)) {
        R.Result = Q2Q_OK;
        break;
      }
    }

    R.CmdStatusAfter[Index] = MmioRead32 (CMD_REG (Tcs, CMD_STATUS));
    R.TcsStatusAfter        = MmioRead32 (TCS_REG (Tcs, TCS_STATUS));
    R.IrqStatusAfter        = MmioRead32 (TCS_BASE + IRQ_STATUS);
    if ((R.Result == Q2Q_OK) && ((R.CmdStatusAfter[Index] & CMD_STATUS_ISSUED) == 0)) {
      R.Result = Q2Q_NOT_COMPLETED;
    }

    if (R.Result != Q2Q_OK) {
      break;                     // never send the next command (above all the enable) after a failed one
    }

    // Linux tcs_tx_done(): leave the TCS as found (trigger and AMC mode off, no command enabled, IRQ status cleared).
    SetTrigger (Tcs, FALSE);
    MmioWrite32 (TCS_REG (Tcs, TCS_CMD_ENABLE), 0);
    MmioWrite32 (TCS_REG (Tcs, TCS_WAIT_FOR_CMPL), 0);
    if ((R.IrqStatusAfter & (1U << Tcs)) != 0) {
      MmioWrite32 (TCS_BASE + IRQ_CLEAR, 1U << Tcs);
    }
    R.Sent = (UINT32)Index + 1;
  }

  R.ControlAfterCleanup   = MmioRead32 (TCS_REG (Tcs, TCS_CONTROL));
  R.CmdEnableAfterCleanup = MmioRead32 (TCS_REG (Tcs, TCS_CMD_ENABLE));

#if Q2Q_L13C_ENABLE && Q2Q_L13C_VEN
  if ((R.Result == Q2Q_OK) && (R.Sent == CMD_COUNT)) {
    R.VenCfgBefore = MmioRead32 (TLMM_CFG (VEN_PIN));
    R.VenIoBefore  = MmioRead32 (TLMM_IO (VEN_PIN));
    gBS->Stall (Q2Q_VEN_DELAY_US);                      // PVDD (L13C 1.8 V) first, then VEN, as the pn547 driver orders them
    MmioWrite32 (TLMM_IO (VEN_PIN), TLMM_IO_OUT);       // the level first ...
    MmioWrite32 (TLMM_CFG (VEN_PIN), VEN_CFG_ACTIVE);   // ... then GPIO function + output enable: no low glitch
    R.VenCfgAfter  = MmioRead32 (TLMM_CFG (VEN_PIN));
    R.VenIoAfter   = MmioRead32 (TLMM_IO (VEN_PIN));
    R.Ven          = 1;
  }
#endif

Done:
  gBS->RestoreTPL (OldTpl);
  Publish (&R);
}

EFI_STATUS
EFIAPI
Q2qL13cVoteEntry (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  Q2Q_IPA_VOTE_RESULT  R;

  ZeroMem (&R, sizeof (R));
  R.Version = 1;
  R.Result  = Q2Q_NOT_RUN;
  R.Tcs     = 0xFF;
  Publish (&R);
  return gBS->CreateEventEx (
                EVT_NOTIFY_SIGNAL,
                TPL_CALLBACK,
                Q2qIpaVoteReadyToBoot,
                NULL,
                &mReadyToBootGuid,
                &mEvent
                );
}
