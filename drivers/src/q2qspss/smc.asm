; SPDX-License-Identifier: GPL-2.0-only
; q2qspss: one SMC with x0-x7 taken from, and x0-x3 written back to, the UINT64[8] passed in x0 (same as q2qrmtassign).
    AREA |.text|, CODE, READONLY
    EXPORT Q2qSmc
Q2qSmc PROC
    stp x19, x30, [sp, #-16]!
    mov x19, x0
    ldp x0, x1, [x19, #0]
    ldp x2, x3, [x19, #16]
    ldp x4, x5, [x19, #32]
    ldp x6, x7, [x19, #48]
    smc #0
    stp x0, x1, [x19, #0]
    stp x2, x3, [x19, #16]
    ldp x19, x30, [sp], #16
    ret
    ENDP
    END
