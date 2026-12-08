/* SPDX-License-Identifier: GPL-2.0-only
 * q2qfp_key (2026-12-07): HAT/session key chain skeymast -> authhat -> securefp, see q2qfp_key.c. */
#pragma once
#include <windows.h>
#include "q2qfp_ta.h"

#define DEFINE_GUID_LOCAL(name, l, w1, w2, b1, b2, b3, b4, b5, b6, b7, b8) \
    static const GUID name = { l, w1, w2, { b1, b2, b3, b4, b5, b6, b7, b8 } }

typedef void (*Q2QFP_KEYLOG)(const char *fmt, ...);

/* returns 0 when the sensor TA accepted the key; 1..6 = the step that failed (logged) */
DWORD FpKeyChain(Q2QFP_TA *fp, ULONG sensorType, Q2QFP_KEYLOG log);
