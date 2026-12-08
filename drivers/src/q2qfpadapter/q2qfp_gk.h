/* SPDX-License-Identifier: GPL-2.0-only
 * q2qfp_gk (2026-12-08): Samsung MDFPP Gatekeeper client for Windows, ported faithfully from the Android client
 * vendor/lib64/hw/gatekeeper.mdfpp.so (own code, test device). The Gatekeeper lives inside the TZ app "skeymast";
 * the client talks to it with the keymaster ASN.1 messages KM_INDATA / KM_OUTDATA (BoringSSL ASN1_ITEM), command
 * 0x201 = enroll, 0x202 = verify. We need it because the fingerprint TA securefp will not hand out a template
 * (answers 0x33 at 100 %) until it receives a valid hw_auth_token (HAT) produced by Gatekeeper over its own
 * generate_challenge nonce (cmd 19) and verified with the per-boot shared key.
 *
 * Flow the adapter runs (no user PIN involved; our own password):
 *   1. GkEnroll(uid, password)                 -> enrolled password handle (~58 B), kept in ProgramData\q2qfp.
 *   2. securefp generate_challenge (cmd 19)     -> 64-bit challenge nonce.
 *   3. GkVerify(uid, challenge, handle, pwd)    -> HAT (hw_auth_token, 69 B) bound to that challenge.
 *   4. securefp hat_op (cmd 13) with the HAT    -> enrollment may now reach 100 % with a template.
 */
#pragma once
#include <windows.h>
#include "q2qfp_ta.h"

typedef void (*Q2QFP_GKLOG)(const char *fmt, ...);

/* All buffers caller-owned. *outLen in/out. Return 0 on success, else a step code (logged). */
DWORD GkEnroll(const BYTE *pwd, DWORD pwdLen, BYTE *handleOut, DWORD *handleLen, Q2QFP_GKLOG log);
DWORD GkVerify(ULONGLONG challenge, const BYTE *handle, DWORD handleLen, const BYTE *pwd, DWORD pwdLen,
               BYTE *hatOut, DWORD *hatLen, Q2QFP_GKLOG log);

/* securefp cmd 19 generate_challenge: returns the 64-bit nonce (also logs the raw response). */
DWORD FpGenerateChallenge(Q2QFP_TA *fp, ULONGLONG *challenge, Q2QFP_GKLOG log);
/* securefp cmd 13 hat_op: deliver the 69-byte HAT (request layout from libbauthtzcommon BAuth_Hat_OP). */
DWORD FpPreEnroll(Q2QFP_TA *fp, ULONGLONG *challenge, Q2QFP_GKLOG log);
DWORD FpHatOp(Q2QFP_TA *fp, const BYTE *hat, DWORD hatLen, Q2QFP_GKLOG log);
