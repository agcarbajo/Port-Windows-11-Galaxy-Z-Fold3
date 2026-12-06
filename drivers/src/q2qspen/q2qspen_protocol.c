/* SPDX-License-Identifier: GPL-2.0-only
 * q2qspen protocol (2026-12-06): see q2qspen_protocol.h. Packet decoding follows wacom_i2c_coord_handler /
 * wacom_i2c_coord_modify of the Samsung kernel (GPL-2.0); the HID side is a standard Windows pen collection.
 */
#include "q2qspen_protocol.h"

/* Digitizer / Pen, report 1: InRange Tip Barrel Eraser Invert (5 bits + 3 pad), X, Y 0..32767, TipPressure 0..4095,
 * X/Y tilt -63..63 (degrees, the controller's max_tilt is 0x3f). Physical size of the inner panel ~ 154 x 123 mm. */
const unsigned char Q2qSpenReportDescriptor[] = {
    0x05, 0x0D,             /* Usage Page (Digitizer) */
    0x09, 0x02,             /* Usage (Pen) */
    0xA1, 0x01,             /* Collection (Application) */
    0x85, Q2QSPEN_REPORT_ID,
    0x09, 0x20,             /*   Usage (Stylus) */
    0xA1, 0x00,             /*   Collection (Physical) */
    0x09, 0x32,             /*     In Range */
    0x09, 0x42,             /*     Tip Switch */
    0x09, 0x44,             /*     Barrel Switch */
    0x09, 0x45,             /*     Eraser */
    0x09, 0x3C,             /*     Invert */
    0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x05, 0x81, 0x02,
    0x95, 0x03, 0x81, 0x03, /*     padding */
    0x05, 0x01,             /*     Usage Page (Generic Desktop) */
    0x55, 0x0E,             /*     Unit Exponent (-2) */
    0x65, 0x11,             /*     Unit (cm) */
    0x09, 0x30,             /*     X */
    0x15, 0x00, 0x26, 0xFF, 0x7F, 0x35, 0x00, 0x46, 0x9A, 0x05,   /* 0..32767, physical 0..1434 (14.34 cm) */
    0x75, 0x10, 0x95, 0x01, 0x81, 0x02,
    0x09, 0x31,             /*     Y */
    0x46, 0x7A, 0x04,       /*     physical 0..1146 (11.46 cm) */
    0x81, 0x02,
    0x05, 0x0D,             /*     Usage Page (Digitizer) */
    0x09, 0x30,             /*     Tip Pressure */
    0x26, 0xFF, 0x0F, 0x45, 0x00, 0x65, 0x00, 0x55, 0x00,
    0x81, 0x02,
    0x09, 0x3D,             /*     X Tilt */
    0x09, 0x3E,             /*     Y Tilt */
    0x15, 0xC1, 0x25, 0x3F, 0x75, 0x08, 0x95, 0x02, 0x81, 0x02,
    0xC0,                   /*   End Collection */
    0xC0                    /* End Collection */
};
const unsigned int Q2qSpenReportDescriptorSize = sizeof(Q2qSpenReportDescriptor);

int Q2qSpenParseQuery(const unsigned char *buf, Q2QSPEN_QUERY *q)
{
    const unsigned char *p = buf + Q2QSPEN_QUERY_POS;
    if (p[0] != 0x0F) return 0;
    q->MaxX = (unsigned short)((p[1] << 8) | p[2]);
    q->MaxY = (unsigned short)((p[3] << 8) | p[4]);
    q->MaxPressure = (unsigned short)((p[5] << 8) | p[6]);
    q->FwVer[0] = p[9];      /* EPEN_REG_MPUVER */
    q->FwVer[1] = p[13];     /* EPEN_REG_PROJ_ID (0x0D, shared with height in some firmwares) */
    q->FwVer[2] = p[7];
    q->FwVer[3] = p[8];
    q->MaxTiltX = p[11];
    q->MaxTiltY = p[12];
    q->MaxHeight = p[13];
    return q->MaxX != 0 && q->MaxY != 0;
}

static unsigned short Scale(unsigned int v, unsigned int max)
{
    if (max == 0) return 0;
    if (v > max) v = max;
    return (unsigned short)((v * 32767u + max / 2) / max);
}

int Q2qSpenParseEvent(const unsigned char *d, const Q2QSPEN_QUERY *q, int invertX, int invertY, int swap, Q2QSPEN_STATE *s)
{
    unsigned int x, y, mx = q->MaxX, my = q->MaxY, tool = d[0] & 0x60;
    int tx = (signed char)d[8], ty = (signed char)d[9], t;
    int rdy = (d[0] & 0x80) != 0, prox = (d[0] & 0x10) != 0;
    Q2QSPEN_STATE n = {0};

    if ((d[0] & 0x0F) != Q2QSPEN_COORD_PACKET) return 0;
    x = ((unsigned int)d[1] << 8) | d[2];
    y = ((unsigned int)d[3] << 8) | d[4];
    if (!tool) rdy = 0;                         /* no Tip2 tool: the kernel's "unused" device */
    if (rdy) {
        if (x > mx || y > my) return 0;         /* abnormal raw data, dropped as the kernel does */
        if (invertX) { x = mx - x; tx = -tx; }
        if (invertY) { y = my - y; ty = -ty; }
        if (swap) { t = (int)x; x = y; y = (unsigned int)t; t = (int)mx; mx = my; my = (unsigned int)t; t = tx; tx = ty; ty = t; }
        n.InRange = 1;
        n.Eraser = (unsigned char)(tool == 0x40 && prox);
        n.Invert = (unsigned char)(tool == 0x40);
        n.Tip = (unsigned char)(prox && tool != 0x40);
        n.Barrel = (unsigned char)(tool == 0x20);
        n.X = Scale(x, mx);
        n.Y = Scale(y, my);
        n.Pressure = prox ? (unsigned short)((((unsigned int)d[5] & 0x0F) << 8) | d[6]) : 0;
        n.TiltX = (signed char)(tx > 63 ? 63 : tx < -63 ? -63 : tx);
        n.TiltY = (signed char)(ty > 63 ? 63 : ty < -63 ? -63 : ty);
    } else {
        if (!s->InRange) return 0;              /* nothing in range and nothing to release */
        n.X = s->X; n.Y = s->Y;                 /* out of range: release at the last position */
    }
    *s = n;
    return 1;
}

void Q2qSpenBuildReport(const Q2QSPEN_STATE *s, unsigned char *r)
{
    r[0] = Q2QSPEN_REPORT_ID;
    r[1] = (unsigned char)(s->InRange | (s->Tip << 1) | (s->Barrel << 2) | (s->Eraser << 3) | (s->Invert << 4));
    r[2] = (unsigned char)s->X; r[3] = (unsigned char)(s->X >> 8);
    r[4] = (unsigned char)s->Y; r[5] = (unsigned char)(s->Y >> 8);
    r[6] = (unsigned char)s->Pressure; r[7] = (unsigned char)(s->Pressure >> 8);
    r[8] = (unsigned char)s->TiltX; r[9] = (unsigned char)s->TiltY;
}
