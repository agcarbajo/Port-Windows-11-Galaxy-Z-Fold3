/* SPDX-License-Identifier: GPL-2.0-only
 * q2qfp_secure (2026-12-12): the secure start-up the fingerprint TA needs once per boot, shared by q2q_fptest and the WinBio
 * adapter: keymaster64 StrongBox start-up (0x200, 0x207, 0x20d DMA bind with the q2qspss buffer, 0x215, 0x3121, 0x2116) and the
 * HwVault credential restore 0 (persistent), 1 (persistent), 11 (ordinary) from the K250A secure element. */
#pragma once
#include <windows.h>
#include "q2qfp_ta.h"

typedef VOID (*SECURE_LOG)(const char *fmt, ...);
VOID SecureSetLog(SECURE_LOG log);                 /* default: printf */
int  KmConfigure(ULONG osv, ULONG ospl, ULONG vpl);
int  KmInit(ULONG osv, ULONG ospl, ULONG vpl);
int  HvRestoreOne(Q2QFP_TA *hv, BYTE idx, int persistent);
/* once per boot (volatile marker HKLM\SOFTWARE\q2qfp\Boot\SecureReady): KmInit + EseOpen + restore 0p,1p,11.
 * Returns 0 when credential 11 is cached (now or earlier in this boot). */
DWORD SecureStartup(VOID);
/* same, but first waits up to waitSeconds for q2qspss (SPL listener interface present and KmDmaPa published); while it is not
 * ready nothing is sent to the secure element (no authenticated GET is spent on a boot without the SPU path). */
DWORD SecureStartupWait(DWORD waitSeconds);
/* 2026-12-13: TRUE when credential 11 was cached in this boot (marker only; no TrustZone call). */
BOOL SecureReady(VOID);
