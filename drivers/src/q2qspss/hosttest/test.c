// SPDX-License-Identifier: GPL-2.0-only
/* Host test of the sec_nvm server of q2qspss.c (2026-12-09. Plays the SPU side of a fresh NVM:
 * IsCommit, Open (absent), Create SKP, writes into the shared buffer, Commit, reopen with the new marker, a second commit
 * (bytemap merge), Abort, AsyncCommit + IsCommit, ScratchBuffer 13/14, InitDone, ARI partition with 2 sized segments.
 * Usage: test.exe <NT directory for the NVM files, e.g. \??\C:\...\nvmtest> <log path> */
#define Q2Q_HOST_TEST
#include <ntddk.h>
static void Reply(ULONG lcid, const UCHAR *msg, ULONG len);
static const char *ChName(ULONG cid);
static WCHAR TestDir[260];
#define SN_DIR TestDir
#include "../q2qspss.c"

static UCHAR LastRsp[128];
static ULONG LastLen;
static int Fails;
static void Reply(ULONG lcid, const UCHAR *msg, ULONG len) { (void)lcid; memcpy(LastRsp, msg, len); LastLen = len; }
static const char *ChName(ULONG cid) { (void)cid; return "sec_nvm_sp_nvm"; }
#define CHECK(c, what) do { if (!(c)) { printf("FAIL %s (line %d)\n", what, __LINE__); Fails++; } else printf("ok   %s\n", what); } while (0)

static UCHAR Q[0x100];
static void Req(ULONG len) { LastLen = 0; SecNvm(1, 7, Q, len); }
static UCHAR *R(void) { return LastRsp + 8; }

int main(int argc, char **argv)
{
    UCHAR uuid[16], arc1[32], arc2[32], arc3[32];
    ULONG i;
    SN_SEG *s;
    UCHAR *va;
    if (argc < 3) return 2;
    MultiByteToWideChar(CP_ACP, 0, argv[1], -1, TestDir, 260);
    LogFile = CreateFileA(argv[2], FILE_APPEND_DATA, FILE_SHARE_READ, NULL, CREATE_ALWAYS, 0, NULL);
    Bounce = malloc(BOUNCE);
    PoolPages = 4096; PoolVa = _aligned_malloc((SIZE_T)PoolPages * PAGE_SIZE, PAGE_SIZE); PoolPa = 0x90000000ULL; PoolShared = TRUE;
    Ch[1].Used = TRUE; strcpy(Ch[1].Name, "sec_nvm_sp_nvm");
    for (i = 0; i < 16; i++) uuid[i] = (UCHAR)(0xa0 + i);
    for (i = 0; i < 32; i++) { arc1[i] = (UCHAR)i; arc2[i] = (UCHAR)(0x40 + i); arc3[i] = (UCHAR)(0x80 + i); }

    memset(Q, 0, sizeof(Q)); Q[0] = 5; Q[1] = 3; Req(2);
    CHECK(LastLen == 8 + 0x15 && R()[0] == 0x69 && R()[0x13] == 1 && R()[0x14] == 0 && *(ULONG *)(LastRsp + 4) == 7, "IsCommit v3 -> 69 .. 01 00, txn echoed");
    Q[1] = 2; Req(2); CHECK(LastLen == 0, "IsCommit v2 not answered");

    memset(Q, 0, sizeof(Q)); Q[0] = 7; memcpy(Q + 1, uuid, 16); Q[0x11] = 1; memcpy(Q + 0x12, arc1, 32); Req(0x82);
    CHECK(LastLen == 8 + 0x2f && R()[0] == 0x65 && R()[0x2e] == 8 && *(ULONG64 *)(R() + 0x12) == 0, "Open SKP on empty NVM -> status 8, no address");

    Q[0] = 6; Req(0x82);
    CHECK(R()[0] == 0x64 && R()[0x2e] == 0 && *(ULONG64 *)(R() + 0x12) == PoolPa && *(ULONG *)(R() + 0x1a) == 0, "Create SKP -> status 0, pa of the pool, offset 0");
    CHECK(Mgr[1].NSeg == 1 && Mgr[1].Seg[0].N == 1024 && Mgr[1].Seg[0].Counter == 2, "1 segment of 1024 blocks, counter 2");
    CHECK(SnState == 1, "state 1 (SKP created)");
    s = &Mgr[1].Seg[0]; va = Mgr[1].Buf + s->BufOff;
    printf("     T %lu size %lu marker@%lu L1@%lu+%lu filebm@%lu ddrbm@%lu cnt@%lu\n", s->T, s->Size, s->MarkerOff, s->L1Off, s->L1Len, s->FileBm, s->DdrBm, s->CntOff);

    // SPU writes block 3 and the new marker, flags block 3, commits with the current marker (arc1) and SKP reqId 8
    memset(va + 3 * 1024, 0x33, 1024); memset(va + s->D + 3 * 48, 0x3a, 48); memcpy(va + s->MarkerOff, arc2, 32); va[s->DdrBm + 3] = 1;
    memset(Q, 0, sizeof(Q)); Q[0] = 8; memcpy(Q + 1, uuid, 16); Q[0x11] = 1; Q[0x12] = 0; memcpy(Q + 0x67, arc1, 32); Req(0x87);
    CHECK(LastLen == 8 + 0x12 && R()[0] == 0x66 && R()[0x11] == 0, "Commit SKP -> 66 .. status 0");
    CHECK(s->Counter == 3 && SnState == 3, "counter 3, state 3");

    // reboot: forget the manager, open SKP with the new marker
    MgrReset(&Mgr[1]); ClearUuid(&Mgr[1]);
    memset(Q, 0, sizeof(Q)); Q[0] = 7; memcpy(Q + 1, uuid, 16); Q[0x11] = 1; memcpy(Q + 0x12, arc2, 32); Req(0x82);
    s = &Mgr[1].Seg[0]; va = Mgr[1].Buf + s->BufOff;
    CHECK(R()[0x2e] == 0 && R()[0x11] == 1 && s->Counter == 3, "reopen with marker 2 -> copy 1, counter 3");
    CHECK(va[3 * 1024] == 0x33 && va[4 * 1024 - 1] == 0x33 && va[s->D + 3 * 48] == 0x3a && va[2 * 1024] == 0, "block 3 + hash back in the buffer");
    CHECK(memcmp(va + s->MarkerOff, arc2, 32) == 0, "marker 2 in the L1 block");
    CHECK(SnState == 2, "state 2 after the SKP open (Android sets it whatever the state)");

    // second commit: block 5, marker 3; must merge the previous bytemap (block 3) into copy 0
    memset(va + 5 * 1024, 0x55, 1024); memcpy(va + s->MarkerOff, arc3, 32); memset(va + s->DdrBm, 0, s->N); va[s->DdrBm + 5] = 1;
    memset(Q, 0, sizeof(Q)); Q[0] = 8; memcpy(Q + 1, uuid, 16); Q[0x11] = 1; memcpy(Q + 0x67, arc2, 32); Req(0x87);
    CHECK(R()[0x11] == 0 && s->Counter == 4, "Commit 2 -> status 0, counter 4");
    MgrReset(&Mgr[1]); ClearUuid(&Mgr[1]);
    memset(Q, 0, sizeof(Q)); Q[0] = 7; memcpy(Q + 1, uuid, 16); Q[0x11] = 1; memcpy(Q + 0x12, arc3, 32); Req(0x82);
    s = &Mgr[1].Seg[0]; va = Mgr[1].Buf + s->BufOff;
    CHECK(R()[0x2e] == 0 && s->Counter == 4 && va[3 * 1024] == 0x33 && va[5 * 1024] == 0x55, "reopen with marker 3 -> copy 0 has blocks 3 and 5");

    // stale marker
    MgrReset(&Mgr[1]); ClearUuid(&Mgr[1]);
    memcpy(Q + 0x12, arc1, 32); Req(0x82);
    CHECK(R()[0x2e] == 2 && *(ULONG64 *)(R() + 0x12) == 0, "open with an old marker -> status 2");
    memcpy(Q + 0x12, arc3, 32); Req(0x82);
    s = &Mgr[1].Seg[0]; va = Mgr[1].Buf + s->BufOff;

    // Abort: SPU scribbles block 5 and flags it; abort (reqId 3, ARI entry marker = 16 B of... SKP partitions use 32 B markers,
    // so test the abort on an ARI partition below)

    // AsyncCommit + IsCommit
    memset(va + 7 * 1024, 0x77, 1024); memcpy(va + s->MarkerOff, arc1, 32); memset(va + s->DdrBm, 0, s->N); va[s->DdrBm + 7] = 1;
    memset(Q, 0, sizeof(Q)); Q[0] = 4; memcpy(Q + 1, uuid, 16); Q[0x11] = 1; memcpy(Q + 0x13, arc3, 16); Req(0x87);
    CHECK(LastLen == 8 + 2 && R()[0] == 0x68 && R()[1] == 0, "AsyncCommit -> 68 00");
    CHECK(Mgr[1].AsyncHave && va[s->T - 1] == 1, "async done flag at T-1");
    printf("     async rsp status %u (ARI marker of an SKP partition: expected mismatch -> 9)\n", Mgr[1].AsyncRsp[0x11]);
    memset(Q, 0, sizeof(Q)); Q[0] = 5; Q[1] = 4; Req(2);
    CHECK(R()[1] == 0x66 && !Mgr[1].AsyncHave, "IsCommit delivers the async response");

    // ARI partition with 2 sized segments (reqId 9), commit (2) and abort (3)
    MgrReset(&Mgr[1]); ClearUuid(&Mgr[1]);
    for (i = 0; i < 16; i++) uuid[i] = (UCHAR)(0x10 + i);
    memset(Q, 0, sizeof(Q)); Q[0] = 9; memcpy(Q + 1, uuid, 16); Q[0x11] = 2;
    memset(Q + 0x32, 0xc1, 16); memset(Q + 0x42, 0xc2, 16); *(ULONG *)(Q + 0x82) = 64; *(ULONG *)(Q + 0x86) = 32; Req(0x96);
    CHECK(R()[0x2e] == 0 && Mgr[1].NSeg == 2 && Mgr[1].Seg[0].N == 64 && Mgr[1].Seg[1].N == 32, "Create ARI 2 sized segments");
    CHECK(*(ULONG *)(R() + 0x1e) == Mgr[1].Seg[0].Size, "offset of segment 1 = size of segment 0");
    s = &Mgr[1].Seg[1]; va = Mgr[1].Buf + s->BufOff;
    memset(va + 2 * 1024, 0x22, 1024); memset(va + s->MarkerOff, 0xd2, 16); va[s->DdrBm + 2] = 1;
    memset(Q, 0, sizeof(Q)); Q[0] = 2; memcpy(Q + 1, uuid, 16); Q[0x11] = 1; Q[0x12] = 1; memset(Q + 0x13, 0xc2, 16); Req(0x87);
    CHECK(R()[0x11] == 0 && s->Counter == 3, "Commit ARI segment 1");
    memset(va + 2 * 1024, 0xee, 1024); memset(va + s->DdrBm, 0, s->N); va[s->DdrBm + 2] = 1;
    memset(Q, 0, sizeof(Q)); Q[0] = 3; memcpy(Q + 1, uuid, 16); Q[0x11] = 1; Q[0x12] = 1; memset(Q + 0x13, 0xd2, 16); Req(0x67);
    CHECK(R()[0] == 0x67 && R()[0x11] == 0 && va[2 * 1024] == 0x22 && va[s->DdrBm + 2] == 0, "Abort restores block 2 from the committed copy");
    memset(Q, 0, sizeof(Q)); Q[0] = 2; memcpy(Q + 1, uuid, 16); Q[0x11] = 1; Q[0x12] = 4; Req(0x87);
    CHECK(R()[0x11] == 9, "Commit of a missing segment -> 9");
    memset(Q, 0, sizeof(Q)); Q[0] = 6; memset(Q + 1, 0x77, 16); Q[0x11] = 1; Req(0x82);
    CHECK(R()[0x2e] == 2, "another UUID on the same channel -> 2 (redefinition)");

    // Scratch
    memset(Q, 0, sizeof(Q)); Q[0] = 13; Req(0x20);
    CHECK(R()[0] == 0x6a && R()[1] == 3 && R()[0xa] == 1 && *(ULONG64 *)(R() + 2) == SbdbPa && *(ULONG *)(R() + 0x1b) == 4096, "GET_SBDB_ADDR");
    Req(0x20); CHECK(R()[0xa] == 0 && *(ULONG64 *)(R() + 2) == SbdbPa, "GET_SBDB_ADDR again: same, not created");
    memset(Q, 0, sizeof(Q)); Q[0] = 14; memset(Q + 0xb, 0x5a, 16); *(ULONG *)(Q + 0x1b) = 0x3000; Req(0x20);
    CHECK(R()[0x1f] == 0 && R()[0xa] == 1 && *(ULONG64 *)(R() + 2) == SbPa[0] && Sbdb[0x78] == 1, "LOOKUP_SBAPP creates");
    Req(0x20); CHECK(R()[0x1f] == 0 && R()[0xa] == 0 && *(ULONG64 *)(R() + 2) == SbPa[0], "LOOKUP_SBAPP finds");
    *(ULONG *)(Q + 0x1b) = 0x4000; Req(0x20); CHECK(R()[0x1f] == 4, "LOOKUP_SBAPP larger than existing -> 4");

    memset(Q, 0, sizeof(Q)); Q[0] = 15; Req(1); CHECK(R()[0] == 0x6b && R()[1] == 0, "InitDone -> 6b 00");
    Q[0] = 16; Req(4); CHECK(LastLen == 0, "reqId 16 not answered");
    printf(Fails ? "HOSTTEST FAIL (%d)\n" : "HOSTTEST PASS\n", Fails);
    return Fails != 0;
}
