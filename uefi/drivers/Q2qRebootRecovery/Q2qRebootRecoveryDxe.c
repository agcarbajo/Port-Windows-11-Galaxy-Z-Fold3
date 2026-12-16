/** @file
  q2q "Reboot to recovery (TWRP)" entry of the Volume Up boot manager menu (2026-12-15, bootrdy).

  Installs EDKII_PLATFORM_BOOT_MANAGER_PROTOCOL (nothing else on this platform provides it). UefiBootManagerLib calls its
  RefreshAllBootOptions() from EfiBootManagerRefreshAllBootOption(), which the Boot Manager Menu runs right before it lists
  the boot options. The refresh returns the enumerated options unchanged plus one: "Reboot to recovery (TWRP)", an
  application in this same firmware volume (Q2qRebootRecoveryApp, FvFile c3a87ba1-429e-41db-b66d-c64c25ff8a81),
  attributes ACTIVE | CATEGORY_APP (BDS never boots an APP-category option by itself). UefiBootManagerLib appends it to
  BootOrder (position -1, after Windows); it is not an auto-created option, so it is never deleted by a later refresh.
  rr2 (2026-12-15): UEFI variables are emulated on this platform (PcdEmuVariableNvModeEnable), so a Boot#### made by the
  menu does not exist at a normal boot. At ReadyToBoot this driver therefore also writes the same option (same attributes,
  description and FvFile path, so the menu refresh never duplicates it) as Boot#### (first free number) and appends it to
  BootOrder; Windows can see it (bcdedit /enum firmware). ONE-SHOT TEST PATH: if \q2q\rr-test.once exists on a FAT volume
  it is deleted (and its absence checked) first, \q2q\rr-test-result.txt is written, and the application is loaded from
  the same FvFile path as the boot option and started (TPL lowered to TPL_APPLICATION for that, as Q2qIpaPilDxe's
  linux.once): the same image the menu runs. If it returns, the boot continues normally.
  The driver writes: those two UEFI variables (volatile here), the marker deletion and the result file. Never misc.
  rr4 (2026-12-15): the menu entry and the test path both pass through ReadyToBoot, where the other one-shot consumers
  (Q2qIpaPilDxe ipa-pil.once, Q2qSpssPilDxe spss-pil.once, ...) delete their markers; the reset into TWRP then comes before
  Windows can re-arm them (rr2/rr3 tests left the next boots without the SPU: no SecureReady). At the start of its
  ReadyToBoot callback (signalled first: see Q2qOnceSnap.h) this driver now reads every \q2q\*.once (except its own
  rr-test.once) on every FAT volume - read only - and publishes the list with the bytes as a protocol interface for the
  application, which restores before its reset exactly the ones that are gone.

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/
#include <Uefi.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DevicePathLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/PrintLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiBootManagerLib.h>
#include <Library/UefiRuntimeServicesTableLib.h>
#include <Guid/GlobalVariable.h>
#include <Protocol/BlockIo.h>
#include <Protocol/LoadedImage.h>
#include <Protocol/PlatformBootManager.h>
#include <Protocol/SimpleFileSystem.h>
#include <Guid/FileInfo.h>
#include "Q2qOnceSnap.h"

STATIC EFI_GUID  mAppFile = { 0xc3a87ba1, 0x429e, 0x41db, { 0xb6, 0x6d, 0xc6, 0x4c, 0x25, 0xff, 0x8a, 0x81 } };
STATIC CHAR16    mDescription[] = L"Reboot to recovery (TWRP)";
STATIC EFI_DEVICE_PATH_PROTOCOL  *mAppPath;
STATIC EFI_GUID                  mReadyToBootGuid = { 0x7ce88fb3, 0x4bd7, 0x4679, { 0x87, 0xa8, 0xa8, 0xd8, 0xde, 0xe5, 0x0d, 0x2b } };
STATIC EFI_EVENT                 mEvent;
STATIC CHAR16                    mMarker[] = L"\\q2q\\rr-test.once";
STATIC CHAR16                    mResult[] = L"\\q2q\\rr-test-result.txt";
STATIC EFI_GUID                  mSnapGuid = Q2Q_ONCE_SNAP_GUID;
STATIC Q2Q_ONCE_SNAP             mSnap;

STATIC
VOID
CopyOption (
  OUT EFI_BOOT_MANAGER_LOAD_OPTION        *Dst,
  IN  CONST EFI_BOOT_MANAGER_LOAD_OPTION  *Src
  )
{
  CopyMem (Dst, Src, sizeof (*Dst));
  Dst->Description  = (Src->Description != NULL) ? AllocateCopyPool (StrSize (Src->Description), Src->Description) : NULL;
  Dst->FilePath     = (Src->FilePath != NULL) ? DuplicateDevicePath (Src->FilePath) : NULL;
  Dst->OptionalData = (Src->OptionalData != NULL && Src->OptionalDataSize != 0) ?
                      AllocateCopyPool (Src->OptionalDataSize, Src->OptionalData) : NULL;
  if (Dst->OptionalData == NULL) {
    Dst->OptionalDataSize = 0;
  }
}

STATIC
EFI_STATUS
EFIAPI
Q2qRefreshAllBootOptions (
  IN  CONST EFI_BOOT_MANAGER_LOAD_OPTION  *BootOptions,
  IN  CONST UINTN                         BootOptionsCount,
  OUT       EFI_BOOT_MANAGER_LOAD_OPTION  **UpdatedBootOptions,
  OUT       UINTN                         *UpdatedBootOptionsCount
  )
{
  EFI_BOOT_MANAGER_LOAD_OPTION  *Out;
  EFI_BOOT_MANAGER_LOAD_OPTION  *Mine;
  UINTN                         Index;

  if ((UpdatedBootOptions == NULL) || (UpdatedBootOptionsCount == NULL) || (mAppPath == NULL) ||
      ((BootOptions == NULL) && (BootOptionsCount != 0)))
  {
    return EFI_INVALID_PARAMETER;   // the caller then keeps its own list unchanged
  }

  Out = AllocateZeroPool ((BootOptionsCount + 1) * sizeof (EFI_BOOT_MANAGER_LOAD_OPTION));
  if (Out == NULL) {
    return EFI_OUT_OF_RESOURCES;
  }

  for (Index = 0; Index < BootOptionsCount; Index++) {
    CopyOption (&Out[Index], &BootOptions[Index]);
  }

  Mine                   = &Out[BootOptionsCount];
  Mine->OptionNumber     = LoadOptionNumberUnassigned;
  Mine->OptionType       = LoadOptionTypeBoot;
  Mine->Attributes       = LOAD_OPTION_ACTIVE | LOAD_OPTION_CATEGORY_APP;
  Mine->Description      = AllocateCopyPool (sizeof (mDescription), mDescription);
  Mine->FilePath         = DuplicateDevicePath (mAppPath);
  Mine->OptionalData     = NULL;
  Mine->OptionalDataSize = 0;
  Mine->Status           = EFI_NOT_STARTED;
  if ((Mine->Description == NULL) || (Mine->FilePath == NULL)) {
    // keep the enumerated list only (still a complete, valid copy)
    if (Mine->Description != NULL) {
      FreePool (Mine->Description);
    }

    if (Mine->FilePath != NULL) {
      FreePool (Mine->FilePath);
    }

    *UpdatedBootOptions      = Out;
    *UpdatedBootOptionsCount = BootOptionsCount;
    return EFI_SUCCESS;
  }

  *UpdatedBootOptions      = Out;
  *UpdatedBootOptionsCount = BootOptionsCount + 1;
  return EFI_SUCCESS;
}

// ---- rr2: Boot#### + BootOrder at ReadyToBoot (variables are emulated: nothing persists across a reset) ----
STATIC
VOID
HexName (
  OUT CHAR16  *Name,      // L"Boot####", 9 chars
  IN  UINT16  Number
  )
{
  CONST CHAR16  *Hex = L"0123456789ABCDEF";
  UINTN         Index;

  CopyMem (Name, L"Boot", 4 * sizeof (CHAR16));
  for (Index = 0; Index < 4; Index++) {
    Name[4 + Index] = Hex[(Number >> (12 - 4 * Index)) & 0xF];
  }

  Name[8] = 0;
}

STATIC
VOID
RegisterOption (
  VOID
  )
{
  UINT8       *Option;
  UINTN       Size;
  UINTN       DescSize;
  UINTN       PathSize;
  UINT16      *Order;
  UINTN       OrderSize;
  UINT16      *NewOrder;
  UINTN       Index;
  UINT16      Number;
  CHAR16      Name[9];
  UINT8       *Cur;
  UINTN       CurSize;
  UINT32      Attr;
  EFI_STATUS  Status;

  if (mAppPath == NULL) {
    return;
  }

  DescSize = sizeof (mDescription);
  PathSize = GetDevicePathSize (mAppPath);
  Size     = sizeof (UINT32) + sizeof (UINT16) + DescSize + PathSize;
  Option   = AllocateZeroPool (Size);
  if (Option == NULL) {
    return;
  }

  *(UINT32 *)Option              = LOAD_OPTION_ACTIVE | LOAD_OPTION_CATEGORY_APP;
  *(UINT16 *)(Option + 4)        = (UINT16)PathSize;
  CopyMem (Option + 6, mDescription, DescSize);
  CopyMem (Option + 6 + DescSize, mAppPath, PathSize);

  Order     = NULL;
  OrderSize = 0;
  Status    = gRT->GetVariable (L"BootOrder", &gEfiGlobalVariableGuid, &Attr, &OrderSize, NULL);
  if (Status == EFI_BUFFER_TOO_SMALL) {
    Order = AllocatePool (OrderSize);
    if ((Order == NULL) || EFI_ERROR (gRT->GetVariable (L"BootOrder", &gEfiGlobalVariableGuid, &Attr, &OrderSize, Order))) {
      goto Done;
    }
  } else {
    OrderSize = 0;
  }

  // already in BootOrder with the same content (menu refresh or an earlier ReadyToBoot): nothing to do
  for (Index = 0; Index < OrderSize / sizeof (UINT16); Index++) {
    HexName (Name, Order[Index]);
    CurSize = 0;
    if (gRT->GetVariable (Name, &gEfiGlobalVariableGuid, NULL, &CurSize, NULL) != EFI_BUFFER_TOO_SMALL || CurSize != Size) {
      continue;
    }

    Cur = AllocatePool (CurSize);
    if ((Cur != NULL) && !EFI_ERROR (gRT->GetVariable (Name, &gEfiGlobalVariableGuid, NULL, &CurSize, Cur)) &&
        (CompareMem (Cur, Option, Size) == 0))
    {
      FreePool (Cur);
      goto Done;
    }

    if (Cur != NULL) {
      FreePool (Cur);
    }
  }

  // first free option number
  for (Number = 0; Number < 0xFFFF; Number++) {
    HexName (Name, Number);
    CurSize = 0;
    if (gRT->GetVariable (Name, &gEfiGlobalVariableGuid, NULL, &CurSize, NULL) == EFI_NOT_FOUND) {
      break;
    }
  }

  if (Number == 0xFFFF) {
    goto Done;
  }

  Status = gRT->SetVariable (Name, &gEfiGlobalVariableGuid,
                             EFI_VARIABLE_NON_VOLATILE | EFI_VARIABLE_BOOTSERVICE_ACCESS | EFI_VARIABLE_RUNTIME_ACCESS, Size, Option);
  if (EFI_ERROR (Status)) {
    goto Done;
  }

  NewOrder = AllocatePool (OrderSize + sizeof (UINT16));
  if (NewOrder == NULL) {
    goto Done;
  }

  if (OrderSize != 0) {
    CopyMem (NewOrder, Order, OrderSize);
  }

  NewOrder[OrderSize / sizeof (UINT16)] = Number;   // appended: after Windows
  gRT->SetVariable (L"BootOrder", &gEfiGlobalVariableGuid,
                    EFI_VARIABLE_NON_VOLATILE | EFI_VARIABLE_BOOTSERVICE_ACCESS | EFI_VARIABLE_RUNTIME_ACCESS,
                    OrderSize + sizeof (UINT16), NewOrder);
  FreePool (NewOrder);
Done:
  if (Order != NULL) {
    FreePool (Order);
  }

  FreePool (Option);
}

// ---- rr2: one-shot test path (\q2q\rr-test.once), as Q2qSpssPilDxe/Q2qIpaPilDxe consume their markers ----
STATIC
VOID
Trace (
  IN EFI_FILE_PROTOCOL  *Root,
  IN CONST CHAR8        *Text
  )
{
  EFI_FILE_PROTOCOL  *File;
  UINTN              Len;

  if ((Root == NULL) || EFI_ERROR (Root->Open (Root, &File, mResult, EFI_FILE_MODE_READ | EFI_FILE_MODE_WRITE | EFI_FILE_MODE_CREATE, 0))) {
    return;
  }

  File->SetPosition (File, MAX_UINT64);
  Len = AsciiStrLen (Text);
  File->Write (File, &Len, (VOID *)Text);
  File->Flush (File);
  File->Close (File);
}

STATIC
VOID
ConnectAllBlockIo (
  VOID
  )
{
  EFI_HANDLE  *Handles;
  UINTN       Count;
  UINTN       Index;

  Handles = NULL;
  Count   = 0;
  if (!EFI_ERROR (gBS->LocateHandleBuffer (ByProtocol, &gEfiBlockIoProtocolGuid, NULL, &Count, &Handles))) {
    for (Index = 0; Index < Count; Index++) {
      gBS->ConnectController (Handles[Index], NULL, NULL, TRUE);
    }

    FreePool (Handles);
  }
}

// ---- rr4: read-only snapshot of \q2q\*.once on every FAT volume ----
STATIC
BOOLEAN
IsOnceName (
  IN CONST CHAR16  *Name
  )
{
  UINTN  Len;

  Len = StrLen (Name);
  if ((Len <= 5) || (StrCmp (Name, L"rr-test.once") == 0)) {
    return FALSE;   // its own test marker is consumed on purpose and never restored
  }

  return (Name[Len - 5] == L'.') && ((Name[Len - 4] | 0x20) == L'o') && ((Name[Len - 3] | 0x20) == L'n') &&
         ((Name[Len - 2] | 0x20) == L'c') && ((Name[Len - 1] | 0x20) == L'e');
}

STATIC
VOID
SnapVolume (
  IN EFI_HANDLE         FsHandle,
  IN EFI_FILE_PROTOCOL  *Root
  )
{
  EFI_FILE_PROTOCOL  *Dir;
  EFI_FILE_PROTOCOL  *File;
  EFI_FILE_INFO      *Info;
  UINTN              InfoSize;
  UINTN              Size;
  Q2Q_ONCE_ENTRY     *E;

  if (EFI_ERROR (Root->Open (Root, &Dir, L"\\q2q", EFI_FILE_MODE_READ, 0))) {
    return;
  }

  InfoSize = SIZE_OF_EFI_FILE_INFO + 256 * sizeof (CHAR16);
  Info     = AllocatePool (InfoSize);
  if (Info == NULL) {
    Dir->Close (Dir);
    return;
  }

  Size = InfoSize;
  if (EFI_ERROR (Dir->GetInfo (Dir, &gEfiFileInfoGuid, &Size, Info)) || ((Info->Attribute & EFI_FILE_DIRECTORY) == 0)) {
    goto Done;
  }

  mSnap.Volumes++;
  for ( ; ; ) {
    Size = InfoSize;
    if (EFI_ERROR (Dir->Read (Dir, &Size, Info)) || (Size == 0)) {
      break;
    }

    if (((Info->Attribute & EFI_FILE_DIRECTORY) != 0) || !IsOnceName (Info->FileName)) {
      continue;
    }

    if ((mSnap.Count >= Q2Q_ONCE_MAX) || (StrLen (Info->FileName) >= Q2Q_ONCE_NAME)) {
      mSnap.Skipped++;
      continue;
    }

    E       = &mSnap.Entry[mSnap.Count];
    E->Fs   = FsHandle;
    E->Size = Info->FileSize;
    StrCpyS (E->Name, Q2Q_ONCE_NAME, Info->FileName);
    if ((Info->FileSize <= Q2Q_ONCE_DATA) && !EFI_ERROR (Dir->Open (Dir, &File, Info->FileName, EFI_FILE_MODE_READ, 0))) {
      Size = (UINTN)Info->FileSize;
      if (EFI_ERROR (File->Read (File, &Size, E->Data)) || (Size != Info->FileSize)) {
        E->Size = MAX_UINT64;   // unreadable: listed, never restored
      }

      File->Close (File);
    } else if (Info->FileSize <= Q2Q_ONCE_DATA) {
      E->Size = MAX_UINT64;
    }

    mSnap.Count++;
  }

Done:
  FreePool (Info);
  Dir->Close (Dir);
}

STATIC
VOID
TakeSnapshot (
  VOID
  )
{
  EFI_HANDLE                       *Handles;
  UINTN                            Count;
  UINTN                            Index;
  EFI_SIMPLE_FILE_SYSTEM_PROTOCOL  *Fs;
  EFI_FILE_PROTOCOL                *Root;
  EFI_HANDLE                       Handle;

  ZeroMem (&mSnap, sizeof (mSnap));
  mSnap.Version = Q2Q_ONCE_SNAP_VERSION;
  Handles       = NULL;
  Count         = 0;
  if (!EFI_ERROR (gBS->LocateHandleBuffer (ByProtocol, &gEfiSimpleFileSystemProtocolGuid, NULL, &Count, &Handles))) {
    for (Index = 0; Index < Count; Index++) {
      if (EFI_ERROR (gBS->HandleProtocol (Handles[Index], &gEfiSimpleFileSystemProtocolGuid, (VOID **)&Fs)) ||
          EFI_ERROR (Fs->OpenVolume (Fs, &Root)))
      {
        continue;
      }

      SnapVolume (Handles[Index], Root);
      Root->Close (Root);
    }

    FreePool (Handles);
  }

  Handle = NULL;
  gBS->InstallProtocolInterface (&Handle, &mSnapGuid, EFI_NATIVE_INTERFACE, &mSnap);
}

STATIC
EFI_FILE_PROTOCOL *
ConsumeMarker (
  VOID
  )
{
  EFI_HANDLE                       *Handles;
  UINTN                            Count;
  UINTN                            Index;
  EFI_SIMPLE_FILE_SYSTEM_PROTOCOL  *Fs;
  EFI_FILE_PROTOCOL                *Root;
  EFI_FILE_PROTOCOL                *File;
  EFI_STATUS                       Del;
  EFI_STATUS                       Again;

  Handles = NULL;
  Count   = 0;
  if (EFI_ERROR (gBS->LocateHandleBuffer (ByProtocol, &gEfiSimpleFileSystemProtocolGuid, NULL, &Count, &Handles))) {
    return NULL;
  }

  for (Index = 0; Index < Count; Index++) {
    if (EFI_ERROR (gBS->HandleProtocol (Handles[Index], &gEfiSimpleFileSystemProtocolGuid, (VOID **)&Fs)) ||
        EFI_ERROR (Fs->OpenVolume (Fs, &Root)))
    {
      continue;
    }

    if (EFI_ERROR (Root->Open (Root, &File, mMarker, EFI_FILE_MODE_READ | EFI_FILE_MODE_WRITE, 0))) {
      Root->Close (Root);
      continue;
    }

    Del = File->Delete (File);   // closes the handle in every case
    Root->Flush (Root);
    Again = Root->Open (Root, &File, mMarker, EFI_FILE_MODE_READ, 0);
    if (!EFI_ERROR (Again)) {
      File->Close (File);
    }

    if ((Del == EFI_SUCCESS) && (Again == EFI_NOT_FOUND)) {
      FreePool (Handles);
      return Root;                // consumed: caller traces on this volume and closes it
    }

    Root->Close (Root);           // not consumed: never run the test
    FreePool (Handles);
    return NULL;
  }

  FreePool (Handles);
  return NULL;
}

STATIC
VOID
EFIAPI
Q2qRrReadyToBoot (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  EFI_FILE_PROTOCOL  *Root;
  EFI_HANDLE         Image;
  EFI_STATUS         Status;

  CHAR8              Line[160];
  UINTN              Index;

  gBS->CloseEvent (Event);   // once per boot
  ConnectAllBlockIo ();
  TakeSnapshot ();           // rr4: before anything is consumed (this driver's own marker included)
  RegisterOption ();
  Root = ConsumeMarker ();
  if (Root == NULL) {
    return;
  }

  AsciiSPrint (Line, sizeof (Line), "rr4 test: one-shot snapshot: %u marker(s) on %u volume(s), %u skipped\r\n",
               mSnap.Count, mSnap.Volumes, mSnap.Skipped);
  Trace (Root, Line);
  for (Index = 0; Index < mSnap.Count; Index++) {
    AsciiSPrint (Line, sizeof (Line), "rr4 test:   %s %Ld B\r\n", mSnap.Entry[Index].Name, mSnap.Entry[Index].Size);
    Trace (Root, Line);
  }

  Trace (Root, "rr2 test: marker consumed; loading the Reboot-to-recovery application from its FvFile path\r\n");
  Image  = NULL;
  gBS->RestoreTPL (TPL_APPLICATION);   // the callback runs at TPL_CALLBACK; images start at TPL_APPLICATION
  Status = gBS->LoadImage (FALSE, gImageHandle, mAppPath, NULL, 0, &Image);
  if (!EFI_ERROR (Status)) {
    Trace (Root, "rr2 test: image loaded, starting it (a cold reset into recovery follows when misc is armed)\r\n");
    Root->Flush (Root);
    Status = gBS->StartImage (Image, NULL, NULL);
  }

  gBS->RaiseTPL (TPL_CALLBACK);
  Trace (Root, EFI_ERROR (Status) ? "rr2 test: load/start failed; normal boot continues\r\n" : "rr2 test: application returned; normal boot continues\r\n");
  Root->Close (Root);
}

STATIC EDKII_PLATFORM_BOOT_MANAGER_PROTOCOL  mPlatformBootManager = {
  EDKII_PLATFORM_BOOT_MANAGER_PROTOCOL_REVISION,
  Q2qRefreshAllBootOptions
};

EFI_STATUS
EFIAPI
Q2qRebootRecoveryDxeEntry (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  EFI_STATUS                         Status;
  EFI_LOADED_IMAGE_PROTOCOL          *LoadedImage;
  EFI_DEVICE_PATH_PROTOCOL           *FvPath;
  MEDIA_FW_VOL_FILEPATH_DEVICE_PATH  FileNode;
  VOID                               *Existing;
  EFI_HANDLE                         Handle;

  // someone else already refreshes the boot options: stay out of the way
  if (!EFI_ERROR (gBS->LocateProtocol (&gEdkiiPlatformBootManagerProtocolGuid, NULL, &Existing))) {
    return EFI_ALREADY_STARTED;
  }

  Status = gBS->HandleProtocol (ImageHandle, &gEfiLoadedImageProtocolGuid, (VOID **)&LoadedImage);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  // the firmware volume this driver was loaded from also holds the application
  Status = gBS->HandleProtocol (LoadedImage->DeviceHandle, &gEfiDevicePathProtocolGuid, (VOID **)&FvPath);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  // FvFile(<application GUID>) node, as EfiInitializeFwVolDevicepathNode() builds it (UefiLib not linked here)
  FileNode.Header.Type    = MEDIA_DEVICE_PATH;
  FileNode.Header.SubType = MEDIA_PIWG_FW_FILE_DP;
  SetDevicePathNodeLength (&FileNode.Header, sizeof (FileNode));
  CopyGuid (&FileNode.FvFileName, &mAppFile);
  mAppPath = AppendDevicePathNode (FvPath, (EFI_DEVICE_PATH_PROTOCOL *)&FileNode);
  if (mAppPath == NULL) {
    return EFI_OUT_OF_RESOURCES;
  }

  // rr2: Boot#### at every normal boot + the one-shot test path (at ReadyToBoot)
  gBS->CreateEventEx (EVT_NOTIFY_SIGNAL, TPL_CALLBACK, Q2qRrReadyToBoot, NULL, &mReadyToBootGuid, &mEvent);
  Handle = NULL;
  return gBS->InstallMultipleProtocolInterfaces (&Handle, &gEdkiiPlatformBootManagerProtocolGuid, &mPlatformBootManager, NULL);
}
