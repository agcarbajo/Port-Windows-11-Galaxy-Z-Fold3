/* SPDX-License-Identifier: GPL-2.0-only  -- host test of q2qspen_protocol.c (2026-12-06) */
#include <stdio.h>
#include <string.h>
#include "q2qspen_protocol.h"
static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)
int main(void)
{
    unsigned char q[32] = {0}, e[17] = {0}, r[Q2QSPEN_REPORT_SIZE];
    Q2QSPEN_QUERY qq; Q2QSPEN_STATE s; memset(&s, 0, sizeof(s));
    CHECK(!Q2qSpenParseQuery(q, &qq));
    q[16] = 0x0F; q[17] = 0x3A; q[18] = 0x98; q[19] = 0x2E; q[20] = 0xE0; q[21] = 0x0F; q[22] = 0xFF;   /* 15000 x 12000, 4095 */
    CHECK(Q2qSpenParseQuery(q, &qq) && qq.MaxX == 15000 && qq.MaxY == 12000 && qq.MaxPressure == 4095);
    /* hover pen at raw (0, 12000): invert X, swap -> panel x = raw y = 12000 (max of swapped X axis), y = 15000 - 0 */
    e[0] = 0x80 | 0x20 | 0x01; e[1] = 0; e[2] = 0; e[3] = 0x2E; e[4] = 0xE0;
    CHECK(Q2qSpenParseEvent(e, &qq, 1, 0, 1, &s) && s.InRange && !s.Tip && s.Barrel && s.X == 32767 && s.Y == 32767);
    e[0] = 0x80 | 0x10 | 0x20 | 0x01; e[5] = 0x08; e[6] = 0x00; e[8] = 5; e[9] = (unsigned char)-7;
    CHECK(Q2qSpenParseEvent(e, &qq, 1, 0, 1, &s) && s.Tip && s.Pressure == 0x800 && s.TiltX == -7 && s.TiltY == -5);
    Q2qSpenBuildReport(&s, r);
    CHECK(r[0] == 1 && r[1] == 0x07 && r[6] == 0x00 && r[7] == 0x08);
    e[0] = 0x80 | 0x10 | 0x40 | 0x01;   /* eraser in contact */
    CHECK(Q2qSpenParseEvent(e, &qq, 1, 0, 1, &s) && s.Eraser && s.Invert && !s.Tip);
    e[1] = 0xFF; e[2] = 0xFF;            /* abnormal x: dropped */
    CHECK(!Q2qSpenParseEvent(e, &qq, 1, 0, 1, &s));
    e[0] = 0x01;                          /* not ready: release once, then nothing */
    CHECK(Q2qSpenParseEvent(e, &qq, 1, 0, 1, &s) && !s.InRange && !s.Tip);
    CHECK(!Q2qSpenParseEvent(e, &qq, 1, 0, 1, &s));
    e[0] = 0x82;                          /* other packet id */
    CHECK(!Q2qSpenParseEvent(e, &qq, 1, 0, 1, &s));
    CHECK(Q2qSpenReportDescriptor[Q2qSpenReportDescriptorSize - 1] == 0xC0);
    printf("%s (%d failures), descriptor %u bytes\n", fails ? "FAILED" : "ALL PASS", fails, Q2qSpenReportDescriptorSize);
    return fails != 0;
}
