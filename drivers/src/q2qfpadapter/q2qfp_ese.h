/* SPDX-License-Identifier: GPL-2.0-only
 * q2qfp_ese (2026-12-09): K250A secure element client over q2qese.sys (T=1 + SECURE_NVM read-only APDUs). See q2qfp_ese.c. */
#pragma once
#include <windows.h>

DWORD EseOpen(void);
void EseClose(void);
void EseResetProtocol(void);
BOOL EseTransceive(const BYTE *apdu, DWORD alen, BYTE *rsp, DWORD rcap, DWORD *rlen);
BOOL EseOpenNvm(BYTE nonce[32]);
BOOL EseGetCredential(BYTE index, BOOL persistent, const BYTE signedReq[77], const BYTE reqHash[32],
                      BYTE *cred, DWORD ccap, DWORD *clen, BYTE respHash[32]);
BOOL EseProbe(void);
void EseCrumb(const char *what);
