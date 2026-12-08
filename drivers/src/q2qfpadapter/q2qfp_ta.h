/* SPDX-License-Identifier: GPL-2.0-only
 * q2qfp_ta (2026-12-07): client of the Samsung fingerprint trusted app "securefp" (bauth TA) from Windows, through the
 * QcTrEE SecureApp service (AdditionalSecureServices\{Q2QFP_TA_SERVICE}) and the trusted runtime IOCTLs.
 * Message layout, from the TA's tl_cmd_handler and the Android client library (observed in the binaries, own code):
 *   small commands:  request/response 0x40 bytes, request u32[0] = command id;
 *   data commands:   request {u32 cmd, u32 -, u32 param, u8 data[0xa000], u32 data_len @0xa00c} (0xa040 bytes), the
 *                    response has the same shape (u32 status @4, data @0xc, data_len @0xa00c);
 *   per command sizes (request/response): prepare 0xa040/0xa040, enroll_init 0x180/0x40, enroll_do 0x40/0xa0040,
 *   enroll_final 0x40/0xa040, identify_init 0x96780/0x1c0, identify_do 0x40/0xa00c0, identify_final 0x40/0xa040,
 *   cancel 0x40/0x40, type_check 0x40/0x40.
 */
#pragma once
#include <windows.h>

#define Q2QFP_TA_SERVICE L"{9F09DA80-D70D-439C-AE8B-FAB382562CB9}"

enum {
    TA_PREPARE = 1, TA_ENROLL_INIT = 2, TA_ENROLL_DO = 3, TA_ENROLL_FINAL = 4, TA_IDENTIFY_INIT = 5, TA_IDENTIFY_DO = 6,
    TA_IDENTIFY_FINAL = 7, TA_SET_PASSWORD = 8, TA_VERIFY_PASSWORD = 9, TA_CANCEL = 10, TA_CONTROL_OP = 12, TA_HAT_OP = 13,
    TA_TEMPLATE_MIGRATION = 14, TA_DECAP_KEY = 15, TA_TYPE_CHECK = 16, TA_GENERATE_CHALLENGE = 19
};

typedef struct {
    HANDLE Service;
    ULONG InterfaceVersion, Major, Minor;
    DWORD LastError;
    ULONGLONG LastWritten;
} Q2QFP_TA;

/* open the TA service; returns ERROR_SUCCESS or a Win32 error */
DWORD TaOpen(Q2QFP_TA *ta);
DWORD TaOpenGuid(Q2QFP_TA *ta, const GUID *g);
#define Q2QFP_AUTHHAT_SERVICE L"{5D1C2E3A-8B47-4F6E-9A21-6C0B3D7E8F41}"
#define Q2QFP_SKM_SERVICE L"{7E2B4C1D-3A58-4D9F-B6E2-0F1A2C3B4D52}"
VOID TaClose(Q2QFP_TA *ta);
/* raw send (SecureApp FunctionCode 0): request and response buffers as the TA expects them */
DWORD TaSend(Q2QFP_TA *ta, const VOID *req, DWORD reqLen, VOID *rsp, DWORD rspLen);
/* command 16: sensor check over the TZ secure SPI; *result = value of tlSecSPIGetType, *status = response word 0 */
DWORD TaTypeCheck(Q2QFP_TA *ta, ULONG type, ULONG *status, ULONG *result);
