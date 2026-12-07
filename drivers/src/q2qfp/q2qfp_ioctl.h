/* SPDX-License-Identifier: GPL-2.0-only
 * q2qfp (2026-12-07): vendor IOCTLs of the q2q fingerprint WBDI driver, shared with the user-mode adapter. */
#pragma once

#define Q2QFP_VERSION 0x00010000
/* sample format of the 4-byte CAPTURE_DATA marker (the real data never leaves TrustZone) */
#define Q2QFP_FORMAT_OWNER 0xFFFF   /* vendor-specific owner, see WINBIO_REGISTERED_FORMAT */
#define Q2QFP_FORMAT_TYPE  0x0001

#define Q2QFP_IOCTL_POWER     CTL_CODE(FILE_DEVICE_BIOMETRIC, 0x800, METHOD_BUFFERED, FILE_ANY_ACCESS)   /* in ULONG 1 on / 0 off */
#define Q2QFP_IOCTL_HW_RESET  CTL_CODE(FILE_DEVICE_BIOMETRIC, 0x801, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define Q2QFP_IOCTL_STATE     CTL_CODE(FILE_DEVICE_BIOMETRIC, 0x802, METHOD_BUFFERED, FILE_ANY_ACCESS)   /* out Q2QFP_STATE */
#define Q2QFP_IOCTL_WAIT_IRQ  CTL_CODE(FILE_DEVICE_BIOMETRIC, 0x803, METHOD_BUFFERED, FILE_ANY_ACCESS)   /* out ULONG, pends until gpio38 high */

typedef struct {
    ULONG Version, Powered, PowerResult, L16, Irq, IrqCount, ResetPad, IrqPad;
} Q2QFP_STATE;
