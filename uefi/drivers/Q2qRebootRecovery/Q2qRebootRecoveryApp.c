/** @file
  q2q "Reboot to recovery (TWRP)" boot manager entry (2026-12-15, bootrdy). Started only when the user selects it.

  The same route as the project's proven return to TWRP (scripts/q2q_misc_chainload.c, F2 test 2026-11-17, and every
  arm-misc recovery since): exactly one BlockIo partition whose HD node is GPT entry 10 (start LBA 25387, 256 blocks, unique
  GUID 82acc91f-357c-4a68-9c8f-689e1b1a23a1 = q2q misc) with 4096-byte blocks; block 0 is read; if it is all zero the AOSP
  bootloader_message "boot-recovery" (offset 0) + "recovery\n" (offset 64) is written, flushed and read back once (a block
  that already holds exactly that is left as is; any other content is never overwritten and nothing is reset). Then a cold
  reset: the Samsung ABL starts the recovery partition (TWRP), which clears the message.
  Writes: misc block 0 only. Nothing else, no variables.
  rr3 (2026-12-15): selecting the entry passes through ReadyToBoot, where Q2qIpaPilDxe consumes ESP \q2q\ipa-pil.once
  and loads PAS 15; Windows never runs to re-arm it, so the next Windows boot had no mobile data (bootrdy test br13).
  Before the reset the application now re-arms \q2q\ipa-pil.once ("q2q-ipa-pil\n", only if absent) on the q2q ESP
  (the FAT volume holding \EFI\Microsoft\Boot\bootmgfw-q2q.efi) when THIS boot's UEFI record shows PAS 15 loaded and
  authenticated (variable Q2qIpaVote: version 7, vote 0, stage 9, auth 0) - the rule q2qdataup applies to the
  switch-to-Android boot. That file is the only other write.
  rr4 (2026-12-15): generic. The same happened to \q2q\spss-pil.once (Q2qSpssPilDxe; the SPU then never starts and
  SecureReady never comes). Q2qRebootRecoveryDxe snapshots every \q2q\*.once with its bytes at the start of ReadyToBoot
  (Q2qOnceSnap.h); after misc is armed this application restores exactly the snapshot markers that are gone now, on the
  same volume with the same bytes (never a marker that was not there at boot), reads each back once and logs every action
  to \q2q\rr-restore.txt on that volume. Sanity fallback, used only if the snapshot missed one (logged as such): the rr3
  rule for ipa-pil.once and the same rule for spss-pil.once (Q2qSpssProbe: this boot's Q2qSpssPilDxe consumed it).

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/
#include <Uefi.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DevicePathLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/PrintLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiRuntimeServicesTableLib.h>
#include <Protocol/BlockIo.h>
#include <Protocol/DevicePath.h>
#include <Protocol/SimpleFileSystem.h>
#include <Guid/FileInfo.h>
#include "Q2qOnceSnap.h"

#define MISC_PARTITION  10
#define MISC_START      25387ULL
#define MISC_BLOCKS     256ULL
#define MISC_BLOCK      4096

STATIC CONST UINT8  mMiscGuid[16] = {   // 82acc91f-357c-4a68-9c8f-689e1b1a23a1 (mixed-endian, as in the GPT entry)
  0x1f, 0xc9, 0xac, 0x82, 0x7c, 0x35, 0x68, 0x4a, 0x9c, 0x8f, 0x68, 0x9e, 0x1b, 0x1a, 0x23, 0xa1
};

STATIC
VOID
Say (
  IN CONST CHAR16  *Text
  )
{
  if ((gST->ConOut != NULL) && (Text != NULL)) {
    gST->ConOut->OutputString (gST->ConOut, (CHAR16 *)Text);
  }
}

STATIC
BOOLEAN
IsMiscPath (
  IN EFI_DEVICE_PATH_PROTOCOL  *Dp
  )
{
  UINTN                  Hits;
  HARDDRIVE_DEVICE_PATH  *Hd;

  Hits = 0;
  for ( ; !IsDevicePathEnd (Dp); Dp = NextDevicePathNode (Dp)) {
    if ((DevicePathType (Dp) == MEDIA_DEVICE_PATH) && (DevicePathSubType (Dp) == MEDIA_HARDDRIVE_DP) &&
        (DevicePathNodeLength (Dp) == sizeof (HARDDRIVE_DEVICE_PATH)))
    {
      Hd = (HARDDRIVE_DEVICE_PATH *)Dp;
      if ((Hd->PartitionNumber == MISC_PARTITION) && (Hd->PartitionStart == MISC_START) && (Hd->PartitionSize == MISC_BLOCKS) &&
          (Hd->MBRType == MBR_TYPE_EFI_PARTITION_TABLE_HEADER) && (Hd->SignatureType == SIGNATURE_TYPE_GUID) &&
          (CompareMem (Hd->Signature, mMiscGuid, sizeof (mMiscGuid)) == 0))
      {
        Hits++;
      }
    }
  }

  return Hits == 1;
}

STATIC
EFI_STATUS
ArmMisc (
  OUT UINTN  *Stage
  )
{
  EFI_STATUS                Status;
  UINTN                     Count;
  EFI_HANDLE                *Handles;
  UINTN                     Index;
  UINTN                     Matches;
  EFI_BLOCK_IO_PROTOCOL     *Found;
  EFI_BLOCK_IO_PROTOCOL     *Bio;
  EFI_DEVICE_PATH_PROTOCOL  *Dp;
  UINT8                     *Block;
  UINT8                     *Want;
  BOOLEAN                   Zero;
  BOOLEAN                   Armed;

  *Stage = 1;
  Status = gBS->LocateHandleBuffer (ByProtocol, &gEfiBlockIoProtocolGuid, NULL, &Count, &Handles);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  Matches = 0;
  Found   = NULL;
  for (Index = 0; Index < Count; Index++) {
    if (EFI_ERROR (gBS->HandleProtocol (Handles[Index], &gEfiDevicePathProtocolGuid, (VOID **)&Dp)) || (Dp == NULL)) {
      continue;
    }

    if (!IsMiscPath (Dp)) {
      continue;
    }

    if (EFI_ERROR (gBS->HandleProtocol (Handles[Index], &gEfiBlockIoProtocolGuid, (VOID **)&Bio)) || (Bio == NULL)) {
      continue;
    }

    Matches++;
    Found = Bio;
  }

  FreePool (Handles);
  *Stage = 2;
  if ((Matches != 1) || (Found == NULL)) {
    return EFI_NOT_FOUND;
  }

  if (!Found->Media->MediaPresent || !Found->Media->LogicalPartition || Found->Media->ReadOnly ||
      (Found->Media->BlockSize != MISC_BLOCK) || (Found->Media->LastBlock != MISC_BLOCKS - 1))
  {
    return EFI_ABORTED;
  }

  *Stage = 3;
  Block  = AllocatePages (2);   // page aligned: any BlockIo IoAlign up to 4096
  if (Block == NULL) {
    return EFI_OUT_OF_RESOURCES;
  }

  Want   = Block + MISC_BLOCK;
  Status = Found->ReadBlocks (Found, Found->Media->MediaId, 0, MISC_BLOCK, Block);
  if (EFI_ERROR (Status)) {
    goto Done;
  }

  *Stage = 4;
  ZeroMem (Want, MISC_BLOCK);
  CopyMem (Want, "boot-recovery", 13);
  CopyMem (Want + 64, "recovery\n", 9);
  Zero  = IsZeroBuffer (Block, MISC_BLOCK);
  Armed = (CompareMem (Block, Want, MISC_BLOCK) == 0);
  if (Armed) {
    *Stage = 9;   // already exactly armed: nothing written
    goto Done;
  }

  if (!Zero) {
    Status = EFI_ABORTED;   // unknown content: never overwritten
    goto Done;
  }

  *Stage = 5;
  Status = Found->WriteBlocks (Found, Found->Media->MediaId, 0, MISC_BLOCK, Want);
  if (EFI_ERROR (Status)) {
    goto Done;
  }

  *Stage = 6;
  Status = Found->FlushBlocks (Found);
  if (EFI_ERROR (Status)) {
    goto Done;
  }

  *Stage = 7;
  SetMem (Block, MISC_BLOCK, 0xA5);
  Status = Found->ReadBlocks (Found, Found->Media->MediaId, 0, MISC_BLOCK, Block);
  if (EFI_ERROR (Status)) {
    goto Done;
  }

  if (CompareMem (Block, Want, MISC_BLOCK) != 0) {
    Status = EFI_DEVICE_ERROR;
    goto Done;
  }

  *Stage = 8;
Done:
  FreePages (Block, 2);
  return Status;
}

// ---- rr4: restore the one-shot markers consumed in this boot (snapshot of Q2qRebootRecoveryDxe) ----
STATIC EFI_GUID  mSnapGuid   = Q2Q_ONCE_SNAP_GUID;
STATIC EFI_GUID  mQ2qVarGuid = { 0x2e819bca, 0x9385, 0x44b1, { 0xad, 0xca, 0x98, 0x07, 0xa2, 0x9c, 0x1d, 0x89 } };   // Q2qIpaVote
STATIC EFI_GUID  mSpssGuid   = { 0x4f14baf0, 0x498d, 0x4295, { 0xa2, 0x6e, 0x76, 0x9b, 0x8c, 0xab, 0xe7, 0xf0 } };   // Q2qSpssProbe

STATIC
VOID
Log (
  IN EFI_FILE_PROTOCOL  *Root,
  IN CONST CHAR8        *Text
  )
{
  EFI_FILE_PROTOCOL  *File;
  UINTN              Len;
  CHAR16             Wide[200];

  UnicodeSPrint (Wide, sizeof (Wide), L"%a", Text);
  Say (Wide);
  if ((Root == NULL) ||
      EFI_ERROR (Root->Open (Root, &File, L"\\q2q\\rr-restore.txt", EFI_FILE_MODE_READ | EFI_FILE_MODE_WRITE | EFI_FILE_MODE_CREATE, 0)))
  {
    return;
  }

  File->SetPosition (File, MAX_UINT64);
  Len = AsciiStrLen (Text);
  File->Write (File, &Len, (VOID *)Text);
  File->Flush (File);
  File->Close (File);
}

// TRUE if the file \q2q\<Name> exists on Root
STATIC
BOOLEAN
Exists (
  IN EFI_FILE_PROTOCOL  *Root,
  IN CONST CHAR16       *Path
  )
{
  EFI_FILE_PROTOCOL  *File;

  if (EFI_ERROR (Root->Open (Root, &File, (CHAR16 *)Path, EFI_FILE_MODE_READ, 0))) {
    return FALSE;
  }

  File->Close (File);
  return TRUE;
}

// creates Path (known absent) with Data, flushes, reads it back once; TRUE only if the readback matches
STATIC
BOOLEAN
WriteMarker (
  IN EFI_FILE_PROTOCOL  *Root,
  IN CONST CHAR16       *Path,
  IN CONST UINT8        *Data,
  IN UINTN              Size
  )
{
  EFI_FILE_PROTOCOL  *File;
  UINT8              Back[Q2Q_ONCE_DATA + 1];
  UINTN              Len;
  BOOLEAN            Ok;

  if ((Size > Q2Q_ONCE_DATA) ||
      EFI_ERROR (Root->Open (Root, &File, (CHAR16 *)Path, EFI_FILE_MODE_READ | EFI_FILE_MODE_WRITE | EFI_FILE_MODE_CREATE, 0)))
  {
    return FALSE;
  }

  Len = Size;
  Ok  = (Size == 0) || (!EFI_ERROR (File->Write (File, &Len, (VOID *)Data)) && (Len == Size));
  Ok  = Ok && !EFI_ERROR (File->Flush (File));
  File->Close (File);
  Root->Flush (Root);
  if (!Ok || EFI_ERROR (Root->Open (Root, &File, (CHAR16 *)Path, EFI_FILE_MODE_READ, 0))) {
    return FALSE;
  }

  Len = sizeof (Back);
  Ok  = !EFI_ERROR (File->Read (File, &Len, Back)) && (Len == Size) && (CompareMem (Back, Data, Size) == 0);
  File->Close (File);
  return Ok;
}

STATIC
VOID
RestoreSnapshot (
  VOID
  )
{
  Q2Q_ONCE_SNAP                    *Snap;
  Q2Q_ONCE_ENTRY                   *E;
  UINTN                            Index;
  EFI_SIMPLE_FILE_SYSTEM_PROTOCOL  *Fs;
  EFI_FILE_PROTOCOL                *Root;
  CHAR16                           Path[Q2Q_ONCE_NAME + 8];
  CHAR8                            Line[200];

  if (EFI_ERROR (gBS->LocateProtocol (&mSnapGuid, NULL, (VOID **)&Snap)) || (Snap->Version != Q2Q_ONCE_SNAP_VERSION)) {
    Log (NULL, "rr4: no one-shot snapshot in this boot (nothing restored from it)\r\n");
    return;
  }

  for (Index = 0; (Index < Snap->Count) && (Index < Q2Q_ONCE_MAX); Index++) {
    E = &Snap->Entry[Index];
    if (EFI_ERROR (gBS->HandleProtocol (E->Fs, &gEfiSimpleFileSystemProtocolGuid, (VOID **)&Fs)) || EFI_ERROR (Fs->OpenVolume (Fs, &Root))) {
      AsciiSPrint (Line, sizeof (Line), "rr4: %s: volume not available, not restored\r\n", E->Name);
      Log (NULL, Line);
      continue;
    }

    UnicodeSPrint (Path, sizeof (Path), L"\\q2q\\%s", E->Name);
    if (Exists (Root, Path)) {
      AsciiSPrint (Line, sizeof (Line), "rr4: %s: still present (not consumed), untouched\r\n", E->Name);
    } else if (E->Size > Q2Q_ONCE_DATA) {
      AsciiSPrint (Line, sizeof (Line), "rr4: %s: consumed, but %Ld B not kept: NOT restored\r\n", E->Name, E->Size);
    } else if (WriteMarker (Root, Path, E->Data, (UINTN)E->Size)) {
      AsciiSPrint (Line, sizeof (Line), "rr4: %s: consumed in this boot, restored (%Ld B, readback ok)\r\n", E->Name, E->Size);
    } else {
      AsciiSPrint (Line, sizeof (Line), "rr4: %s: consumed in this boot, restore FAILED\r\n", E->Name);
    }

    Log (Root, Line);
    Root->Close (Root);
  }

  if (Snap->Skipped != 0) {
    AsciiSPrint (Line, sizeof (Line), "rr4: %u marker(s) not in the snapshot (table full or long name): not restored\r\n", Snap->Skipped);
    Log (NULL, Line);
  }
}

// Sanity fallback: a marker that this boot's UEFI record proves was consumed, still absent after the snapshot restore
// (only if the snapshot missed it). Only on the q2q ESP (the FAT volume holding \EFI\Microsoft\Boot\bootmgfw-q2q.efi).
STATIC
VOID
Fallback (
  IN CONST CHAR16  *Path,
  IN CONST CHAR8   *Text,
  IN CONST CHAR8   *What
  )
{
  EFI_HANDLE                       *Handles;
  UINTN                            Count;
  UINTN                            Index;
  EFI_SIMPLE_FILE_SYSTEM_PROTOCOL  *Fs;
  EFI_FILE_PROTOCOL                *Root;
  CHAR8                            Line[200];

  Handles = NULL;
  if (EFI_ERROR (gBS->LocateHandleBuffer (ByProtocol, &gEfiSimpleFileSystemProtocolGuid, NULL, &Count, &Handles))) {
    return;
  }

  for (Index = 0; Index < Count; Index++) {
    if (EFI_ERROR (gBS->HandleProtocol (Handles[Index], &gEfiSimpleFileSystemProtocolGuid, (VOID **)&Fs)) ||
        EFI_ERROR (Fs->OpenVolume (Fs, &Root)))
    {
      continue;
    }

    if (!Exists (Root, L"\\EFI\\Microsoft\\Boot\\bootmgfw-q2q.efi")) {
      Root->Close (Root);
      continue;
    }

    if (!Exists (Root, Path)) {
      AsciiSPrint (Line, sizeof (Line), "rr4: WARNING %a consumed in this boot but missing from the snapshot; fallback %a\r\n",
                   What, WriteMarker (Root, Path, (CONST UINT8 *)Text, AsciiStrLen (Text)) ? "re-armed (readback ok)" : "FAILED");
      Log (Root, Line);
    }

    Root->Close (Root);
    break;
  }

  FreePool (Handles);
}

STATIC
VOID
RestoreOnceMarkers (
  VOID
  )
{
  UINT32  Rec[256];
  UINTN   Size;

  RestoreSnapshot ();

  // ipa-pil.once: the rr3 rule (Q2qIpaVote v7, vote 0, stage 9, auth 0 = PAS 15 loaded from the marker in this boot)
  Size = sizeof (Rec);
  ZeroMem (Rec, sizeof (Rec));
  if (!EFI_ERROR (gRT->GetVariable (L"Q2qIpaVote", &mQ2qVarGuid, NULL, &Size, Rec)) && (Size >= 420) &&
      (Rec[0] == 7) && (Rec[1] == 0) && (Rec[71] == 9) && (Rec[85] == 0))
  {
    Fallback (L"\\q2q\\ipa-pil.once", "q2q-ipa-pil\n", "ipa-pil.once");
  }

  // spss-pil.once: Q2qSpssProbe v1 with Stage >= 5 = Q2qSpssPilDxe deleted the marker in this boot (2 = no marker)
  Size = sizeof (Rec);
  ZeroMem (Rec, sizeof (Rec));
  if (!EFI_ERROR (gRT->GetVariable (L"Q2qSpssProbe", &mSpssGuid, NULL, &Size, Rec)) && (Size >= 16) &&
      (Rec[0] == 1) && (Rec[1] >= 5) && (Rec[3] == 0))
  {
    Fallback (L"\\q2q\\spss-pil.once", "q2q-spss-pil\n", "spss-pil.once");
  }
}

EFI_STATUS
EFIAPI
Q2qRebootRecoveryAppEntry (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  EFI_STATUS     Status;
  UINTN          Stage;
  UINTN          Index;
  EFI_INPUT_KEY  Key;

  if (gST->ConOut != NULL) {
    gST->ConOut->ClearScreen (gST->ConOut);
  }

  Say (L"q2q: reboot to recovery (TWRP)\r\n");
  Stage  = 0;
  Status = ArmMisc (&Stage);
  if (!EFI_ERROR (Status)) {
    RestoreOnceMarkers ();     // rr3/rr4: only after misc is armed; any failure here is reported and the reset still happens
    Say (L"misc bootloader message set; restarting into recovery...\r\n");
    gBS->Stall (1500000);
    gRT->ResetSystem (EfiResetCold, EFI_SUCCESS, 0, NULL);
    // not reached
  }

  Say (L"misc not armed (no partition match, unexpected content or I/O error): nothing written after the check, no restart.\r\n");
  Say (L"Press a key to return to the menu.\r\n");
  if (gST->ConIn != NULL) {
    gBS->WaitForEvent (1, &gST->ConIn->WaitForKey, &Index);
    gST->ConIn->ReadKeyStroke (gST->ConIn, &Key);
  }

  return Status;
}
