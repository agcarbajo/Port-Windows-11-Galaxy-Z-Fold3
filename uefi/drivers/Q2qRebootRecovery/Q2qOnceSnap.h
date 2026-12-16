/** @file
  rr4 (2026-12-15, bootrdy): snapshot of the ESP one-shot markers (\q2q\*.once) taken by Q2qRebootRecoveryDxe at the start
  of its ReadyToBoot callback, before it consumes its own marker. Its event is created by the last driver of the FV, so the
  core (InsertHeadList on gEventSignalQueue) signals it before the other ReadyToBoot consumers (Q2qIpaPilDxe,
  Q2qSpssPilDxe, ...). Published as a protocol interface (boot-services memory, this boot only; no variable, no file).
  Q2qRebootRecoveryApp restores, before its reset, exactly the snapshot markers that are gone by then, with the same bytes.

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/
#ifndef Q2Q_ONCE_SNAP_H_
#define Q2Q_ONCE_SNAP_H_

#define Q2Q_ONCE_SNAP_GUID \
  { 0x5d0b6a42, 0x8f1e, 0x4c37, { 0x9b, 0x2a, 0x3e, 0x61, 0xc0, 0xd4, 0xf7, 0xa9 } }

#define Q2Q_ONCE_SNAP_VERSION  1
#define Q2Q_ONCE_MAX           16
#define Q2Q_ONCE_NAME          48     // CHAR16, with the terminator
#define Q2Q_ONCE_DATA          64     // bytes kept per marker; a larger marker is listed but never restored

typedef struct {
  EFI_HANDLE  Fs;                     // SIMPLE_FILE_SYSTEM handle of the volume (valid for this boot)
  UINT64      Size;                   // real file size
  CHAR16      Name[Q2Q_ONCE_NAME];    // file name inside \q2q
  UINT8       Data[Q2Q_ONCE_DATA];
} Q2Q_ONCE_ENTRY;

typedef struct {
  UINT32          Version;
  UINT32          Count;
  UINT32          Skipped;            // markers not recorded (table full or name too long)
  UINT32          Volumes;            // FAT volumes with a \q2q directory
  Q2Q_ONCE_ENTRY  Entry[Q2Q_ONCE_MAX];
} Q2Q_ONCE_SNAP;

#endif
