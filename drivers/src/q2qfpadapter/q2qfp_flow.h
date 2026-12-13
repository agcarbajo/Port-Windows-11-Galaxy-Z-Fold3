/* SPDX-License-Identifier: GPL-2.0-only
 * q2qfp_flow (2026-12-07): the TA command sequence used by the WinBio adapters (see q2qfp_flow.c). */
#pragma once
#include <windows.h>
#include <winbio_types.h>

VOID FlowInit(VOID);
VOID FlowLog(const char *fmt, ...);
HRESULT FlowAttach(HANDLE device);
VOID FlowDetach(VOID);
BOOL FlowReady(VOID);
HRESULT FlowArm(WINBIO_BIR_PURPOSE purpose);
HRESULT FlowFinish(WINBIO_BIR_PURPOSE purpose, PWINBIO_REJECT_DETAIL reject);
VOID FlowCancel(VOID);
VOID FlowAbort(VOID);
BOOL FlowStopping(VOID);           /* 0.3.9: abort requested or WbioSrvc STOP_PENDING */              /* 0.3.8: end any silent wait now (no lock) */
HRESULT FlowEnrollBegin(VOID);
HRESULT FlowEnrollStatus(PWINBIO_REJECT_DETAIL reject);
HRESULT FlowEnrollCommit(PWINBIO_IDENTITY id, WINBIO_BIOMETRIC_SUBTYPE sub, LONG *index);
SIZE_T FlowEnrollSamplesHint(VOID);
ULONG FlowEnrollPercent(VOID);
LONG FlowLastMatch(VOID);
BOOL FlowIdentityForIndex(LONG index, PWINBIO_IDENTITY id, PWINBIO_BIOMETRIC_SUBTYPE sub);
