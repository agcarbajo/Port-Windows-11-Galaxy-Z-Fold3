/* SPDX-License-Identifier: GPL-2.0-only
 * q2qspen protocol (2026-12-06): Samsung/Wacom W90xx I2C packets -> one HID pen report.
 * Packet layout from the Samsung kernel driver drivers/input/wacom/wacom_i2c.c (GPL-2.0, wacom_i2c_coord_handler and
 * wacom_i2c_query): event = 17 bytes, data[0] low nibble = packet id (COORD_PACKET 1), bit7 rdy, bit4 prox,
 * (data[0] & 0x60) == 0x20 side button, == 0x40 eraser, 0 = no Tip2 tool (not reported); X/Y big endian in 1-4,
 * pressure 12 bits in 5-6, height 7, tilt X/Y signed in 8-9. Query = 32 bytes, header 0x0F at offset 16.
 * Portable C (no kernel headers) so that the host test builds it unchanged.
 */
#ifndef Q2QSPEN_PROTOCOL_H
#define Q2QSPEN_PROTOCOL_H

#define Q2QSPEN_EVENT_SIZE   17
#define Q2QSPEN_QUERY_SIZE   32
#define Q2QSPEN_QUERY_POS    16
#define Q2QSPEN_COORD_PACKET 1
#define Q2QSPEN_REPORT_ID    1
#define Q2QSPEN_REPORT_SIZE  10

typedef struct {
    unsigned short MaxX, MaxY, MaxPressure;
    unsigned char FwVer[4];      /* mpu, project, fw1, fw2 as the kernel's img_version_of_ic */
    unsigned char MaxTiltX, MaxTiltY, MaxHeight;
} Q2QSPEN_QUERY;

typedef struct {
    unsigned char InRange;       /* the tool is reported (hover or contact) */
    unsigned char Tip, Barrel, Eraser, Invert;
    unsigned short X, Y, Pressure;
    signed char TiltX, TiltY;
} Q2QSPEN_STATE;

/* returns 1 and fills q when the query header is valid */
int Q2qSpenParseQuery(const unsigned char *buf, Q2QSPEN_QUERY *q);
/* returns 1 when the packet changes the pen state (a report must be sent), 0 for ignored packets.
 * Coordinates outside the query maxima are dropped as the kernel does. invertX/invertY/swap = the DT "wacom,invert"
 * triple (q2q: 1 0 1), applied as wacom_i2c_coord_modify. X/Y are then scaled to 0..32767 of the panel axes. */
int Q2qSpenParseEvent(const unsigned char *buf, const Q2QSPEN_QUERY *q, int invertX, int invertY, int swap, Q2QSPEN_STATE *s);
/* writes the 10-byte input report (report id 1) of the descriptor below */
void Q2qSpenBuildReport(const Q2QSPEN_STATE *s, unsigned char *report);

extern const unsigned char Q2qSpenReportDescriptor[];
extern const unsigned int Q2qSpenReportDescriptorSize;

#endif
