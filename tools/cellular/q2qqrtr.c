/* q2q 2026-11-25: minimal QMI-over-QRTR client for the "modem without the Samsung RIL" test on Android (root, tmpfs).
 * Reads only: DMS operating mode, UIM card/app/session state (no ICCID/IMSI; the AID is used in memory only for `prov`),
 * NAS serving system and per-RAT service status / reject cause / PLMN, and device-id VALIDITY FLAGS (length, numeric, all-zero)
 * - the identifier itself is never printed, stored or sent. Writes: `prov` (UIM change provisioning session, primary GW,
 * the card USIM AID) and `online`/`lpm` (DMS operating mode, RAM only). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>
#include <sys/socket.h>
#include <sys/time.h>
#define AF_QIPCRTR 42
struct sockaddr_qrtr { unsigned short sq_family; uint32_t sq_node; uint32_t sq_port; };
struct ctrl { uint32_t cmd, service, instance, node, port; };
static int fd; static uint16_t txn = 1;
static int lookup(uint32_t svc, struct sockaddr_qrtr *out) {
    struct sockaddr_qrtr me; socklen_t l = sizeof me; struct ctrl c = { 10, svc, 0, 0, 0 }, r; int found = 0;
    getsockname(fd, (struct sockaddr *)&me, &l); me.sq_port = 0xfffffffe;
    if (sendto(fd, &c, sizeof c, 0, (struct sockaddr *)&me, sizeof me) < 0) return 0;
    for (;;) {
        ssize_t n = recv(fd, &r, sizeof r, 0);
        if (n < (ssize_t)sizeof r) break;
        if (r.cmd != 4) continue;
        if (!r.service && !r.node && !r.port) break;
        if (r.service == svc && r.node == 0 && !found) { out->sq_family = AF_QIPCRTR; out->sq_node = r.node; out->sq_port = r.port; found = 1; }
    }
    return found;
}
static uint8_t rsp[8192]; static int rlen;
/* returns QMI result (0 ok) or -1 transport, error code in *err */
static int qmi(uint32_t svc, uint16_t msg, const uint8_t *tlv, int tl, int *err) {
    struct sockaddr_qrtr a; uint8_t b[600]; uint16_t t = txn++; uint16_t L = (uint16_t)tl;
    *err = -1; rlen = 0;
    if (!lookup(svc, &a)) { printf("svc %u not found on node 0\n", svc); return -1; }
    b[0] = 0; memcpy(b + 1, &t, 2); memcpy(b + 3, &msg, 2); memcpy(b + 5, &L, 2); if (tl) memcpy(b + 7, tlv, tl);
    if (sendto(fd, b, 7 + tl, 0, (struct sockaddr *)&a, sizeof a) < 0) { perror("sendto"); return -1; }
    for (int i = 0; i < 40; i++) {
        struct sockaddr_qrtr f; socklen_t fl = sizeof f; ssize_t n = recvfrom(fd, rsp, sizeof rsp, 0, (struct sockaddr *)&f, &fl);
        uint16_t rt, rm;
        if (n < 0) { printf("svc %u msg 0x%x: no answer\n", svc, msg); return -1; }
        if (n < 7) continue;
        memcpy(&rt, rsp + 1, 2); memcpy(&rm, rsp + 3, 2);
        if (f.sq_port == 0xfffffffe || rsp[0] != 2 || rt != t || rm != msg) continue;
        rlen = (int)n;
        for (int p = 7; p + 3 <= rlen;) {
            uint16_t l; memcpy(&l, rsp + p + 1, 2);
            if (rsp[p] == 2 && l >= 4) { uint16_t r0, e0; memcpy(&r0, rsp + p + 3, 2); memcpy(&e0, rsp + p + 5, 2); *err = e0; return r0; }
            p += 3 + l;
        }
        return -1;
    }
    return -1;
}
static const uint8_t *tlv(uint8_t type, int *len) {
    for (int p = 7; p + 3 <= rlen;) {
        uint16_t l; memcpy(&l, rsp + p + 1, 2);
        if (p + 3 + l > rlen) break;
        if (rsp[p] == type) { *len = l; return rsp + p + 3; }
        p += 3 + l;
    }
    *len = 0; return 0;
}
static uint8_t aid[40]; static int aidlen = -1, aidslot = 0;
static void uim(void) {
    int e, l, o = 9; int r = qmi(11, 0x2f, 0, 0, &e); const uint8_t *p; uint16_t gp, xp, gs, xs;
    printf("uim card_status r%d e%d\n", r, e); if (r) return;
    p = tlv(0x10, &l); if (!p || l < 9) { printf("uim: no card status tlv\n"); return; }
    memcpy(&gp, p, 2); memcpy(&xp, p + 2, 2); memcpy(&gs, p + 4, 2); memcpy(&xs, p + 6, 2);
    printf("uim index gw_pri 0x%04x 1x_pri 0x%04x gw_sec 0x%04x 1x_sec 0x%04x slots %d\n", gp, xp, gs, xs, p[8]);
    for (int s = 0; s < p[8] && o + 6 <= l; s++) {
        int napp = p[o + 5]; printf("uim slot %d card_state %d err %d apps %d\n", s + 1, p[o], p[o + 4], napp); o += 6;
        for (int a = 0; a < napp && o + 7 <= l; a++) {
            int al = p[o + 6]; printf("uim slot %d app %d type %d state %d perso %d\n", s + 1, a, p[o], p[o + 1], p[o + 2]);
            if (p[o] == 2 && aidlen < 0 && al <= 32) { aidlen = al; aidslot = s + 1; memcpy(aid, p + o + 7, al); }
            o += 7 + al + 7;
        }
    }
}
static void sysinfo_tlv(const char *name, uint8_t st, uint8_t si) {
    int l; const uint8_t *p = tlv(st, &l);
    if (p && l >= 2) printf("nas %s srv_status %d true_srv %d\n", name, p[0], p[1]); else printf("nas %s srv_status absent\n", name);
    p = tlv(si, &l);
    if (p && l >= 26) {
        printf("nas %s sysinfo dom %d/%d cap %d/%d roam %d/%d forbidden %d/%d reject %d dom %d cause %d", name, p[0], p[1], p[2], p[3], p[4], p[5], p[6], p[7], p[16], p[17], p[18]);
        if (p[19]) printf(" plmn %c%c%c-%c%c%c", p[20], p[21], p[22], p[23], p[24], p[25] == 0xff ? 32 : p[25]);
        printf("\n");
    }
}
static void nas(void) {
    int e, l; const uint8_t *p; int r = qmi(3, 0x24, 0, 0, &e); printf("nas serving_system r%d e%d\n", r, e);
    if (!r) {
        p = tlv(0x01, &l);
        if (p && l >= 5) { printf("nas reg_state %d cs %d ps %d selected %d rat", p[0], p[1], p[2], p[3]); for (int i = 0; i < p[4] && 5 + i < l; i++) printf(" %d", p[5 + i]); printf("\n"); }
        p = tlv(0x12, &l);
        if (p && l >= 5) { uint16_t mcc, mnc; memcpy(&mcc, p, 2); memcpy(&mnc, p + 2, 2); printf("nas plmn %u-%02u\n", mcc, mnc); }
    }
    r = qmi(3, 0x4d, 0, 0, &e); printf("nas sys_info r%d e%d\n", r, e); if (r) return;
    sysinfo_tlv("gsm", 0x12, 0x17); sysinfo_tlv("wcdma", 0x13, 0x18); sysinfo_tlv("lte", 0x14, 0x19); sysinfo_tlv("nr5g", 0x4a, 0x4b);
    p = tlv(0x38, &l); if (p && l >= 4) { uint32_t v; memcpy(&v, p, 4); printf("nas sim_rej_info %u\n", v); } else printf("nas sim_rej_info absent\n");
}
static void dmsmode(void) { int e, l; int r = qmi(2, 0x2d, 0, 0, &e); const uint8_t *p = tlv(0x01, &l); printf("dms operating_mode r%d e%d mode %d\n", r, e, (!r && p && l) ? p[0] : -1); }
static void devid(void) {
    int e, l; int r = qmi(2, 0x25, 0, 0, &e); const uint8_t *p = r ? 0 : tlv(0x11, &l); int z = 1, num = 1;
    if (!p) { printf("dms devid r%d e%d present 0\n", r, e); memset(rsp, 0, sizeof rsp); return; }
    for (int i = 0; i < l; i++) { if (p[i] != 0x30) z = 0; if (p[i] < 0x30 || p[i] > 0x39) num = 0; }
    printf("dms devid r%d e%d present 1 len %d numeric %d allzero %d (value never printed)\n", r, e, l, num, z);
    memset(rsp, 0, sizeof rsp);
}
/* 2026-12-08 (SIM 2 / eSIM): UIM GET_SLOT_STATUS (0x47), read only. Prints per physical slot the card/slot state, the logical
 * slot, is_euicc and only the LENGTHS of the ICCID and EID (values never printed). */
static void slots(void) {
    int e, l, r = qmi(11, 0x47, 0, 0, &e); const uint8_t *p;
    printf("uim slot_status r%d e%d\n", r, e); if (r) return;
    p = tlv(0x10, &l);
    if (p && l >= 1) {
        int n = p[0], o = 1;
        for (int s = 0; s < n && o + 11 <= l; s++) {
            uint32_t cs, ss; memcpy(&cs, p + o, 4); memcpy(&ss, p + o + 4, 4);
            int lg = p[o + 8], il = p[o + 9];
            printf("uim phys_slot %d card %u (0 unk 1 absent 2 present) slot %u (0 inactive 1 active) logical %d iccid_len %d\n", s + 1, cs, ss, lg, il);
            o += 10 + il;
        }
    } else printf("uim slot_status: no tlv 0x10\n");
    p = tlv(0x11, &l);
    if (p && l >= 1) {
        int n = p[0], o = 1;
        for (int s = 0; s < n && o + 6 <= l; s++) {
            uint32_t proto; memcpy(&proto, p + o, 4); int napp = p[o + 4], al = p[o + 5];
            int eu = (o + 6 + al < l) ? p[o + 6 + al] : -1;
            printf("uim phys_slot %d protocol %u valid_apps %d atr_len %d is_euicc %d\n", s + 1, proto, napp, al, eu);
            o += 7 + al;
        }
    } else printf("uim slot_info: no tlv 0x11\n");
    p = tlv(0x12, &l);
    if (p && l >= 1) {
        int n = p[0], o = 1;
        for (int s = 0; s < n && o + 1 <= l; s++) { int el = p[o]; printf("uim phys_slot %d eid_len %d\n", s + 1, el); o += 1 + el; }
    } else printf("uim slot_eid: no tlv 0x12\n");
    memset(rsp, 0, sizeof rsp);
}
int main(int argc, char **argv) {
    struct timeval tv = { 3, 0 }; int e; const char *c = argc > 1 ? argv[1] : "status";
    fd = socket(AF_QIPCRTR, SOCK_DGRAM, 0); if (fd < 0) { perror("socket"); return 2; }
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    if (!strcmp(c, "status")) { dmsmode(); uim(); nas(); devid(); }
    else if (!strcmp(c, "nas")) nas();
    else if (!strcmp(c, "slots")) { uim(); slots(); }
    else if (!strcmp(c, "online") || !strcmp(c, "lpm")) {
        uint8_t t[4] = { 0x01, 1, 0, 0 }; int r; t[3] = (uint8_t)(c[0] == 0x6f ? 0 : 1);
        r = qmi(2, 0x2e, t, 4, &e); printf("dms set_operating_mode %s r%d e%d\n", c, r, e);
    } else if (!strcmp(c, "prov")) {
        uint8_t t[64]; int n = 0, r;
        uim(); if (aidlen < 0) { printf("prov: no USIM app found\n"); return 1; }
        t[n++] = 0x01; t[n++] = 2; t[n++] = 0; t[n++] = 0; t[n++] = 1;
        t[n++] = 0x10; t[n++] = (uint8_t)(2 + aidlen); t[n++] = 0; t[n++] = (uint8_t)aidslot; t[n++] = (uint8_t)aidlen; memcpy(t + n, aid, aidlen); n += aidlen;
        r = qmi(11, 0x38, t, n, &e); printf("uim change_provisioning_session primary-gw slot %d r%d e%d\n", aidslot, r, e);
    } else { printf("usage: status|nas|prov|online|lpm\n"); return 1; }
    return 0;
}
