/* SPDX-License-Identifier: GPL-2.0-only
 * wddm136port_h4r6e11 (2026-12-16): h4r6e10 + decoupled VidPnSourceId -> VidPnTargetId routing (Display.dll source compaction),
 * 1:1 DMA0 geometry restored with matching-size preference, CEA SVD VIC dedup against EDID DTDs, opt-in Q2qExtSim (scripts/derive/make_wddm136port_h4r6e11.py)
 * wddm136port_h4r6e10 (2026-12-16): h4r6e8 + non-identity scaling cofunc modes on target 2, deduplicated 1080p120 EDID mode,
 * nearest-Hz commit fallback, and ModeIdx link retrain for same-Khz rate changes (scripts/derive/make_wddm136port_h4r6e10.py)
 * wddm136port_h4r6e8 (2026-12-15): h4r6e7 + every external mode offered with the highest rate preferred (Q2qExtForceHz = the
 * preferred rate, Q2qExtOnlyHz = the old forced set), scaling support on target 2 (scripts/derive/make_wddm136port_h4r6e8.py)
 * wddm136port_h4r6e7 (2026-12-15): h4r6e6 + vsync lock without skipped panel vsyncs, fast source-2 present path without the
 * engine lock, q2q_ext_thread at priority 20 (scripts/derive/make_wddm136port_h4r6e7.py)
 * wddm136port_h4r6e6 (2026-12-15): h4r6e5 + highest external rate by default (Q2qExtForceHz absent; 1 = every mode), panels'
 * software vsync locked to the external frame start, source-2 vsync held until DMA0 latches (scripts/derive/make_wddm136port_h4r6e6.py)
 * wddm136port_h4r6e5 (2026-12-15): h4r6e4 + mode-change trace without caps (per plug), hot-plug timeline in Live, 50 ms state
 * poll while the alt mode comes up, MAINLINK_READY polled, 34 ms border check, present cadence counters
 * (scripts/derive/make_wddm136port_h4r6e5.py)
 * wddm136port_h4r6e4 (2026-12-15): h4r6e3 + source-2 period in 100 ns units, mode-change rows, Parameters Q2qExtForceHz,
 * DP branch / downstream-port capabilities (scripts/derive/make_wddm136port_h4r6e4.py)
 * wddm136port_h4r6e3 (2026-12-15): h4r6e2 + external modes from EDID block 0 and the CEA extension (DTDs, short video
 * descriptors, 1080p120), inside the EDID range limits; both EDID blocks served (scripts/derive/make_wddm136port_h4r6e3.py)
 * wddm136port_h4r6e2 (2026-12-15 night): h4r6e1 + external modes from the EDID (DTDs the link carries), source-2 vsync and
 * flip completion on the INTF0 frame counter / DMA0 flush (E4), q2q_ext_thread at priority 15 (E3) and per-second stats in
 * Services\Q2qA660Pnp\Live (scripts/derive/make_wddm136port_h4r6e2.py)
 * wddm136port_h4r6e1 (2026-12-15): h4r6cv + E1, direct scanout of the external monitor: a source-2 primary that is not
 * contiguous is adopted into one of 3 own scan pool entries and fetched by DMA0 directly (scripts/derive/make_wddm136port_h4r6e1.py)
 * wddm136port_h4r6cv (2026-12-06): h4r6it2 + Parameters Q2qFoldKeep = 1 keeps the inner child connected while folded, and the
 * cover commit / first flip stamped for the published fold state (scripts/derive/make_wddm136port_h4r6cv.py)
 * wddm136port_h4r6it2 (2026-12-03 night): h4r6it + Parameters Q2qItOff = 1 keeps the 0.5 ms tick (in-boot A/B; scripts/derive/make_wddm136port_h4r6it2.py)
 * wddm136port_h4r6it (2026-12-03, idle tick): after 100 ms with the vsync interrupt off and nothing pending the 0.5 ms display tick
 *   runs at the vsync period; any activity seen at a tick restores 0.5 ms (scripts/derive/make_wddm136port_h4r6it.py).
 * wddm136port_h4r6 (2026-12-02, h4 rev 6): + every cofunctional modality call with target 2 journalled at entry and exit, 64 calls per
 *   hot-plug of child 2 (scripts/derive/make_wddm136port_h4r6.py).
 * wddm136port_h4r5 (2026-12-02, h4 rev 5): + clone of VidPN source 0 (inner) to target 2 (external): IsSupportedVidPn, cofunctional
 *   modes, CommitVidPn flag, q2q_ext_thread presents source 0 with the DpxRot flips (scripts/derive/make_wddm136port_h4r5.py).
 * wddm136port_h4r4 (2026-12-02, h4 rev 4): + per-plug VidPN diagnostics of source / target 2 (own caps reset at each child 2 hot-plug, clone
 *   refusals counted apart, cofunctional failure step and pins, child status / monitor modes / recommend / commit rows) (scripts/derive/make_wddm136port_h4r4.py).
 * wddm136port_h4r3 (2026-12-02, h4 rev 3): + H4c, scanout of source 2 over the DP link (DMA0 -> LM4 -> PP4 -> INTF0 under CTL2) from
 *   q2q_ext_thread, and journal rows for every refused / new VidPN path list (scripts/derive/make_wddm136port_h4r3.py).
 * wddm136port_h4 (2026-12-01): + the external DisplayPort monitor as VidPN source / target / child 2 behind Parameters\DpxChild
 *   (1 = H4a, child always disconnected; 2 = H4b, HPD poll thread + EDID + hot-plug, no scanout) (scripts/derive/make_wddm136port_h4.py).
 * wddm136port_reclaim (2026-11-29): q2q_wddm_disp_w34_pool16.inc + q2q_scan_reclaim: when no inner pool entry is free, the
 *   least recently scanned inner entry idle for >= 2 s is given back to its buffer's original pages (copy + GPU remap) and
 *   reused; journal rows reclaim_* and the periodic reclaim_scan_reclaimed_refused_none. Lines added only.
 * wddm136port_pool16: q2q_wddm_disp_w34_gate3.inc with the inner scan pool entries sized for the primaries DWM really flips:
 *   pitch rounded to 256 bytes (8960 for 2208 px) and the buffer to 1 MiB (16 MiB), not the framebuffer pitch (8832, 15.6 MB). cpd1
 *   (2026-11-29): every adoption failed with wddm72_adopt_no_pool_entry (bo 16 MiB > entry), so 2148 of 2176 flips were whole-frame
 *   CPU copies. Nothing else changes.
 * wddm136port_gate3: q2q_wddm_disp_w34.inc + panel reason 2 set for the cover at display start (dxgkrnl commits only the source it
 *   uses at boot, so with "inner only" the cover never got reason 2 and its touch stayed live until the first fold, uf1 2026-11-29).
 * wddm133: q2q_wddm_disp_w33.inc + make-before-break hot-plug (disconnect only after the other monitor has a path) and a journal of committed source paths (scripts/derive/lid_swap_133.py).
 * wddm132: q2q_wddm_disp_w32.inc + path power transitions of CommitVidPn turn the panel off/on (reason 16) (scripts/derive/path_power_132.py).
 * wddm131: q2q_wddm_disp_w31.inc + fold/case off panel reported disconnected to dxgkrnl (hot-plug), the other screen becomes primary (scripts/derive/hpd_fold_131.py).
 * wddm124: q2q_wddm_disp_w30.inc with a read-only 5-pixel sample of every directly flipped inner primary (scripts/derive/flip_sample_124.py).
 * wddm118: q2q_wddm_disp_w26.inc with brightness 0 before display-off and the Windows level restored after display-on (scripts/derive/panel_black_118.py).
 * wddm117: q2q_wddm_disp_w25.inc with every SetPowerState call journalled (scripts/derive/setpower_117.py).
 * wddm115: q2q_wddm_disp_w20.inc with the panel power helpers (DCS display off/on when the monitor child leaves D0 or the source loses its path; scripts/derive/panel_power_115.py).
 * wddm88: q2q_wddm_disp_w19.inc with a 0.5 ms display tick and the cover's own refresh rate and vsync deadline (scripts/derive/disp_w20_88.py).
 * wddm87: q2q_wddm_disp_w18.inc with each source mode also in A8R8G8B8 (the GDI mode list; scripts/derive/modelist_87.py).
 * wddm83: q2q_wddm_disp_w17.inc with the cover EDID size of the DT (54 x 148 mm) and its own product code (scripts/derive/edid_cover_83.py).
 * wddm77: q2q_wddm_disp_w16.inc plus the CPU performance hooks (q2q_wddm_cpuperf.inc, scripts/derive/cpuperf_77.py).
 * wddm75: plus the GPU DCVS governor hooks (q2q_wddm_dcvs.inc, scripts/derive/dcvs_75.py).
 * wddm75: q2q_wddm_disp_w15.inc with flip completions only at the vsync tick (scripts/derive/vsync_flip_75.py).
 * wddm74: q2q_wddm_disp_w14.inc with the cover panel as VidPN source/target 1 scanned out by VIG2/VIG3 (scripts/derive/cover_disp_74.py).
 * wddm72: q2q_wddm_disp_w13.inc with pool adoption of flipped primaries at their GPU address and the adoption witness (scripts/derive/scan_adopt_72.py).
 * wddm71: q2q_wddm_disp_w12.inc with the contiguous scanout pool, engine->scan lock order and the flipped buffer's own fence instead of the GPU idle wait (scripts/derive/scan_pool_71.py).
 * wddm70: q2q_wddm_disp_w11.inc without the SSPP probe / cover experiment call (scripts/derive/scan_direct_70.py).
 * wddm69: q2q_wddm_disp_w10.inc with direct scanout of contiguous primaries (scripts/derive/scan_direct_69.py).
 * wddm67: q2q_wddm_disp_w9.inc with the SSPP probe and the bounded cover scanout experiment after the cover probe (scripts/derive/sspp_probe_67.py).
 * wddm65: q2q_wddm_disp_w8.inc with the read-only cover-panel probe after the DSI probe (scripts/derive/cover_probe_65.py).
 * wddm64: q2q_wddm_disp_w7.inc with 60 and 120 Hz target modes and the vsync period of the committed mode (scripts/derive/disp_w8_64.py).
 * wddm62: q2q_wddm_disp_w5.inc with framebuffer copies on the 4 copy workers (scripts/derive/disp_w7_62.py).
 * wddm58: q2q_wddm_disp_w3.inc with Q2Q_DISP_REFRESH set by the driver source and the brightness interface of the inner panel (scripts/derive/disp_w5_58.py).
 * wddm56: q2q_wddm_disp_w2.inc + the read-only display-controller probe after the framebuffer is taken over.
 * wddm55: q2q_wddm_disp.inc with the scanout copy after the submitted GPU work (scripts/derive/alloc_w10_55.py).
 * wddm16: the display side of the own adapter, in the model of the reference miniport of the
 * user-mode driver (build/q2q-topaz-render-source-bfe5c15/drivers/TopazGpuW/disp.c and the
 * display DDIs of its ddi.c): one VidPN source and one target, the internal panel.
 *
 * Scanout: no MDP or DSI register is touched. The panel keeps scanning the framebuffer the
 * firmware left running; its address, size, pitch and format are the ones dxgkrnl hands over
 * in DxgkCbAcquirePostDisplayOwnership (no constant of another platform). A flip to a primary
 * allocation is a CPU copy of that allocation into the framebuffer, done by the copy thread of
 * q2q_wddm_alloc_disp.inc; blts into the scanned-out primary copy their rectangles too.
 * VSync is a timer, reported as DXGK_INTERRUPT_CRTC_VSYNC through DxgkCbSynchronizeExecution;
 * a flip is reported done only after its copy reached the framebuffer.
 * No GPU register is read or written here.
 */
#ifndef Q2Q_DISP_REFRESH
#define Q2Q_DISP_REFRESH 60
#endif
#define Q2Q_DISP_PERIOD (10000000LL / Q2qDispRefreshNow) /* wddm64: committed mode */
#define Q2Q_DISP_REFRESH_ALT (Q2Q_DISP_REFRESH == 60 ? 120 : 60)
static volatile LONG Q2qDispCommitRows;
#define Q2Q_DISP_HBLANK 160U
#define Q2Q_DISP_VBLANK 32U
#define Q2Q_DISP_DETAIL 6

static DXGK_DISPLAY_INFORMATION Q2qDispPost;
static PUCHAR Q2qDispFb;
static SIZE_T Q2qDispFbBytes;
static volatile LONG Q2qDispOn;
static volatile LONG Q2qDispVisible = 1;
static Q2Q_WA_ALLOC *volatile Q2qDispScanCur;
static PHYSICAL_ADDRESS Q2qDispScanPa, Q2qDispShownPa;
static volatile LONG Q2qDispScanSeq, Q2qDispScanDone, Q2qDispKicked;
static volatile LONG Q2qDispFlipPending;
static PEX_TIMER Q2qDispTimer;
static volatile LONG Q2qDispIdleTicks, Q2qDispSlow, Q2qDispSlowEnters, Q2qDispSlowExits, Q2qDispSlowRows; /* h4r6it */
static LONG64 Q2qDispNextVsync, Q2qDispLastFlipDone, Q2qDispStatStart;
static volatile LONG64 Q2qDispLastVsync;
static volatile LONG Q2qDispFlips, Q2qDispCopies, Q2qDispRectCopies, Q2qDispNotifies, Q2qDispCopyUs;
static LONG Q2qDispStatRows;
static volatile LONG Q2qDispSeen[20];
/* wddm74: cover panel = VidPN source 1, target 1, child 1 */
#define Q2Q_COVER_FB_SPAN 0x2300000ULL /* splash_region of firmware/dt/live-twrp-bitj.dts: 0xE4000000 + 0x2300000 */
static volatile LONG Q2qCovOn, Q2qCovVisible = 1, Q2qCovFlips, Q2qCovDirect, Q2qCovStaged, Q2qCovEvents, Q2qCovGen;
static Q2Q_WA_ALLOC *volatile Q2qCovScanCur;
static PHYSICAL_ADDRESS Q2qCovScanPa, Q2qCovShownPa;
static volatile LONG Q2qCovScanSeq, Q2qCovScanDone, Q2qCovFlipPending;
static LONG64 Q2qCovLastFlipDone;
static PUCHAR Q2qCovStage;
static ULONG Q2qCovStagePa, Q2qCovStagePitch;
static volatile LONG Q2qCovRefreshNow = Q2Q_DISP_REFRESH; /* wddm88: the cover target's committed rate */
static LONG64 Q2qCovNextVsync;
static volatile LONG64 Q2qCovLastVsync;
#define Q2Q_COV_PERIOD (10000000LL / Q2qCovRefreshNow)
static VOID q2q_cov_event(const char *stage, NTSTATUS status, ULONGLONG value)
{
    if (InterlockedIncrement(&Q2qCovEvents) <= 64) q2q_wddm_event(stage, status, value);
}
/* h4 (2026-12-01): the external DisplayPort monitor (USB-C DP alt mode) as VidPN source / target / child 2, behind the persistent
 * Parameters\DpxChild (read once at display start, only with the cover as child 1): 1 = the child exists and is always disconnected
 * (H4a); 2 = + the poll thread q2q_ext_thread (HPD from q2qbatt's Q2qLive, AUX / DPCD / EDID, hot-plug; H4b). Nothing of the MDP or
 * the DP controller is written for source 2: its flips are recorded and completed at its own 60 Hz vsync tick. */
static volatile LONG Q2qExtOn, Q2qExtPath, Q2qExtFlipPending, Q2qExtFlips, Q2qExtEvents, Q2qExtEdidOk, Q2qExtVisible = 1;
static ULONG Q2qExtW = 1920, Q2qExtH = 1080;
static Q2Q_WA_ALLOC *volatile Q2qExtScanCur;
static PHYSICAL_ADDRESS Q2qExtScanPa, Q2qExtShownPa;
static LONG64 Q2qExtNextVsync;
static volatile LONG64 Q2qExtLastVsync;
static UCHAR Q2qExtEdid[256]; /* h4r6e3: block 0 + the CEA extension */
static ULONG Q2qExtEdidLen = 128;
static volatile LONG Q2qExtCommitFlips; /* h4 rev 2: flips at the path commit, and when (0 = no pending check) */
static volatile LONG64 Q2qExtCommitAt;
/* h4 rev 3 (H4c): scanout of source 2 through DMA0 -> LM4 -> PP4 -> INTF0 (CTL2) over the trained DP link. All DP / MDP register
 * access for source 2 is done by q2q_ext_thread; its MDP writes are made under the scan lock while Q2qExtMdpLive, so that
 * q2q_disp_alloc_destroyed can take a directly fetched primary out of LM4 before it is freed. */
static volatile LONG Q2qExtScanSeq, Q2qExtScanDone, Q2qExtKicked, Q2qExtKickReady, Q2qExtGen, Q2qExtStreaming, Q2qExtFlipWait;
static volatile LONG Q2qExtCEvents, Q2qExtPresentsDirect, Q2qExtPresentsStaged, Q2qExtPresentsSkipped, Q2qExtRefuseEvents, Q2qExtOkEvents;
static volatile LONG Q2qExtMdpLive, Q2qExtShown, Q2qExtThreadAlive;
static KEVENT Q2qExtKick, Q2qExtExited;
static Q2Q_DPX_MDP_CTX Q2qExtMdp;
static Q2Q_WA_ALLOC *volatile Q2qExtDirectAlloc; /* the primary DMA0 fetches itself (NULL = an own buffer or nothing) */
#define Q2Q_EXT_STAGE_BYTES (1920U * 1080U * 4U)
static PUCHAR Q2qExtStage[2];
static volatile LONG Q2qExtAdoptOff, Q2qExtAdopted, Q2qExtAdoptFails, Q2qExtAdoptEvents; /* h4r6e1 */
#define Q2Q_EXT_POOL_WANT 0x900000U /* h4r6e1: pool entries for source-2 primaries of up to 9 MiB (+ a quarter) */
static ULONG Q2qExtStagePa[2];
static VOID q2q_extc_event(const char *stage, NTSTATUS status, ULONGLONG value)
{
    if (InterlockedIncrement(&Q2qExtCEvents) <= 200) q2q_wddm_event(stage, status, value);
}
/* h4 rev 3: scan lock held, Q2qExtMdpLive. DMA0 out of LM4 (border only, as q2q_dpx_mdp_start_border left it); the next present
 * stages it again with q2q_dpx_mdp_show_dma0. */
static VOID q2q_ext_unstage(VOID)
{
    Q2Q_DPX_WR(Q2qExtMdp.Ctl2, Q2Q_DPX_CTL_LAYER_LM4, Q2Q_DPX_CTL_BORDER_OUT);
    Q2Q_DPX_WR(Q2qExtMdp.Ctl2, Q2Q_DPX_CTL_FETCH_ACTIVE, 0);
    Q2Q_DPX_WR(Q2qExtMdp.Ctl2, Q2Q_DPX_CTL_FLUSH, Q2Q_DPX_FLUSH_DMA0 | Q2Q_DPX_FLUSH_LM4 | Q2Q_DPX_FLUSH_CTL);
    InterlockedExchange(&Q2qExtShown, 0);
}
/* h4 rev 4: VidPN diagnostics of source / target 2 with their own caps, reset at every hot-plug indication of child 2. */
static volatile LONG Q2qExtRefSup, Q2qExtOkSup, Q2qExtRefCof, Q2qExtOkCof, Q2qExtRefCommit, Q2qExtCommitRows, Q2qExtChildRows;
static volatile LONG Q2qExtMonModeRows, Q2qExtRecFuncRows, Q2qExtRecTopoRows, Q2qExtClone01, Q2qExtClone21, Q2qExtCloneLogged, Q2qExtCloneRows;
static ULONGLONG Q2qExtLastSupOk = ~0ULL, Q2qExtLastCofOk = ~0ULL;
static volatile LONG Q2qExtCofTrace; /* h4 rev 6: cofunctional calls with target 2 journalled since the last hot-plug */
static VOID q2q_ext_clone_summary(VOID)
{
    LONG sum = Q2qExtClone01 + Q2qExtClone21;
    if (sum == Q2qExtCloneLogged) return;
    InterlockedExchange(&Q2qExtCloneLogged, sum);
    if (InterlockedIncrement(&Q2qExtCloneRows) <= 200)
        q2q_wddm_event("h4_ext_clone_refusals_01_21", STATUS_SUCCESS, ((ULONGLONG)(ULONG)Q2qExtClone01 << 32) | (ULONG)Q2qExtClone21);
}
/* h4r6e5: mode-change trace, hot-plug timeline and present cadence (Services\Q2qA660Pnp\Live; times in interrupt-time ms) */
static volatile LONG Q2qE5SupRows, Q2qE5PinRows, Q2qE5Sup22N, Q2qE5Sup22Ref, Q2qE5Pin22N, Q2qE5Commit2N, Q2qE5FastOff;
static volatile LONG Q2qE5Sup22Hz, Q2qE5Pin22Hz, Q2qE5Commit2Hz;
static volatile LONG Q2qE5TSup22, Q2qE5TPin22, Q2qE5TCommit2, Q2qE5THpd, Q2qE5TEdid, Q2qE5TLink, Q2qE5TTrained, Q2qE5TStream, Q2qE5TShown, Q2qE5TFlip;
static volatile ULONGLONG Q2qE5LastSup = ~0ULL, Q2qE5LastPin = ~0ULL;
static volatile LONG Q2qE5ExtPi[3], Q2qE5IntPi[3], Q2qE5ExtPh[4];
static volatile LONG64 Q2qE5ExtLastFlip, Q2qE5IntLastFlip;
static LONG q2q_e5_ms(VOID) { return (LONG)(KeQueryInterruptTime() / 10000ULL); }
/* q2q_hpd_indicate(2, ...), PASSIVE, before the indication: the rows of this plug / unplug start from zero. */
static VOID q2q_ext_diag_reset(BOOLEAN connected)
{
    q2q_ext_clone_summary();
    q2q_wddm_event("h4_ext_diag_reset_connected_counts", STATUS_SUCCESS, ((ULONGLONG)(connected ? 1U : 0U) << 60) |
        ((ULONGLONG)((ULONG)Q2qExtRefSup & 0xfffU) << 48) | ((ULONGLONG)((ULONG)Q2qExtOkSup & 0xfffU) << 36) |
        ((ULONGLONG)((ULONG)Q2qExtRefCof & 0xfffU) << 24) | ((ULONGLONG)((ULONG)Q2qExtOkCof & 0xfffU) << 12) | ((ULONG)Q2qExtRefCommit & 0xfffU));
    InterlockedExchange(&Q2qExtRefSup, 0); InterlockedExchange(&Q2qExtOkSup, 0);
    InterlockedExchange(&Q2qExtRefCof, 0); InterlockedExchange(&Q2qExtOkCof, 0);
    InterlockedExchange(&Q2qExtRefCommit, 0); InterlockedExchange(&Q2qExtCommitRows, 0); InterlockedExchange(&Q2qExtChildRows, 0);
    InterlockedExchange(&Q2qExtMonModeRows, 0); InterlockedExchange(&Q2qExtRecFuncRows, 0); InterlockedExchange(&Q2qExtRecTopoRows, 0);
    Q2qExtLastSupOk = ~0ULL;
    InterlockedExchange(&Q2qE5SupRows, 0); InterlockedExchange(&Q2qE5PinRows, 0); /* h4r6e5: rows of this plug */
    Q2qE5LastSup = ~0ULL; Q2qE5LastPin = ~0ULL;
    Q2qExtLastCofOk = ~0ULL;
    InterlockedExchange(&Q2qExtCofTrace, 0); /* h4 rev 6 */
}
/* h4 rev 5: clone of VidPN source 0 to target 2 (set by the CommitVidPn of source 0), and the topology test used for it. */
static volatile LONG Q2qExtClone, Q2qExtCloneRows5;
static BOOLEAN q2q_ext_topology_clone(const DXGK_VIDPNTOPOLOGY_INTERFACE *ti, D3DKMDT_HVIDPNTOPOLOGY topology)
{
    const D3DKMDT_VIDPN_PRESENT_PATH *path = NULL, *next = NULL;
    BOOLEAN has00 = FALSE, has02 = FALSE; /* h4r6e11: standalone 0->2 is external-only, not clone */
    NTSTATUS st = ti->pfnAcquireFirstPathInfo(topology, &path);
    while (st == STATUS_SUCCESS && path) {
        if (path->VidPnSourceId == 0 && path->VidPnTargetId == 0) has00 = TRUE;
        if (path->VidPnSourceId == 0 && path->VidPnTargetId == 2) has02 = TRUE;
        st = ti->pfnAcquireNextPathInfo(topology, path, &next);
        ti->pfnReleasePathInfo(topology, path);
        path = st == STATUS_SUCCESS ? next : NULL;
    }
    if (path) ti->pfnReleasePathInfo(topology, path);
    return (BOOLEAN)(has00 && has02);
}
/* h4 rev 6: path list of a topology (byte n = source << 4 | target of path n, at most 7) and whether target 2 is in it. */
static ULONGLONG q2q_ext_topology_list(const DXGK_VIDPNTOPOLOGY_INTERFACE *ti, D3DKMDT_HVIDPNTOPOLOGY topology, ULONG *n, BOOLEAN *t2)
{
    const D3DKMDT_VIDPN_PRESENT_PATH *path = NULL, *next = NULL;
    ULONGLONG list = 0;
    NTSTATUS st = ti->pfnAcquireFirstPathInfo(topology, &path);
    *n = 0; *t2 = FALSE;
    while (st == STATUS_SUCCESS && path) {
        if (*n < 7) list |= (ULONGLONG)(((path->VidPnSourceId & 0xfU) << 4) | (path->VidPnTargetId & 0xfU)) << (8 * *n);
        ++*n;
        if (path->VidPnTargetId == 2) *t2 = TRUE;
        st = ti->pfnAcquireNextPathInfo(topology, path, &next);
        ti->pfnReleasePathInfo(topology, path);
        path = st == STATUS_SUCCESS ? next : NULL;
    }
    if (path) ti->pfnReleasePathInfo(topology, path);
    return list;
}
static volatile LONG Q2qHpdOff[3]; /* wddm131: child reported disconnected; h4: 3 children */
static volatile LONG Q2qSrcTarget[3] = { 0, 1, 2 }; /* h4r6e11: active VidPnSourceId -> VidPnTargetId (-1 = unmapped) */
/* h4r6e2: source / target 2 modes = the sink's EDID DTDs the link carries (+ 640x480 fail-safe); default = the h4 modes */
typedef struct _Q2Q_EXT_MODE { Q2Q_DPX_MODE M; ULONG Khz, Ht, Vt; } Q2Q_EXT_MODE;
#define Q2Q_EXT_MODES_MAX 16 /* h4r6e3: was 6 */
static Q2Q_EXT_MODE Q2qExtTab[Q2Q_EXT_MODES_MAX] = {
    { { 1920, 1080, 88, 44, 148, 4, 5, 36, 0, 0 }, 148500U, 2200U, 1125U },   /* = Q2qDpx1080 */
    { { 640, 480, 16, 96, 48, 10, 2, 33, 0, 0 }, 25200U, 800U, 525U } };     /* = Q2qDpxFailSafe */
static LONG Q2qExtTabN = 2;
static KSPIN_LOCK Q2qExtTabLock;   /* zero = an initialised spin lock on ARM64 */
static volatile LONG Q2qExtModeIdx, Q2qExtKhzNow = 148500, Q2qExtRefNum = 60, Q2qExtRefDen = 1, Q2qExtEdidModesOff, Q2qExtHwOff;
static volatile LONG64 Q2qExtPeriod = 10000000LL / 60;
#define Q2Q_EXT_PERIOD ((LONG64)Q2qExtPeriod)
static volatile LONG Q2qExtRegUsers, Q2qExtHwFrames, Q2qExtEflips, Q2qExtForced, Q2qExtHwNow; /* h4r6e2 E4 */
static volatile LONG Q2qExtPinRows; /* h4r6e3 */
static volatile ULONG Q2qExtHwFrame, Q2qExtPointFrame;
static volatile LONG64 Q2qExtFlipAt, Q2qExtLatSum, Q2qExtLatMax, Q2qExtLatN, Q2qExtHwSeenAt;
static ULONG q2q_ext_gcd(ULONG a, ULONG b) { while (b) { ULONG t = a % b; a = b; b = t; } return a ? a : 1U; }
static ULONG q2q_ext_tab(Q2Q_EXT_MODE *out)   /* a consistent copy of the table, any IRQL <= DISPATCH_LEVEL */
{
    KIRQL irql;
    ULONG n;
    KeAcquireSpinLock(&Q2qExtTabLock, &irql);
    n = (ULONG)Q2qExtTabN;
    RtlCopyMemory(out, Q2qExtTab, sizeof(Q2qExtTab));
    KeReleaseSpinLock(&Q2qExtTabLock, irql);
    return n;
}
static ULONG q2q_ext_hz100(const Q2Q_EXT_MODE *e) { return (ULONG)(((ULONGLONG)e->Khz * 100000ULL + (ULONGLONG)e->Ht * e->Vt / 2) / ((ULONGLONG)e->Ht * e->Vt)); }
static VOID q2q_ext_event(const char *stage, NTSTATUS status, ULONGLONG value)
{
    if (InterlockedIncrement(&Q2qExtEvents) <= 96) q2q_wddm_event(stage, status, value);
}
static VOID q2q_ext_start(VOID);
static ULONG q2q_disp_w(ULONG id) { return id == 2 && Q2qExtOn ? Q2qExtW : id == 1 && Q2qCovOn ? Q2qCovWidth : Q2qDispPost.Width; }
static ULONG q2q_disp_h(ULONG id) { return id == 2 && Q2qExtOn ? Q2qExtH : id == 1 && Q2qCovOn ? Q2qCovHeight : Q2qDispPost.Height; }
/* wddm69: direct scanout */
static volatile LONG Q2qScanReady, Q2qScanActive, Q2qScanDirectFlips, Q2qScanFallbacks, Q2qScanEvents;
static volatile LONG64 Q2qScanWaitUs;
static volatile LONG Q2qScanDestroyGen; /* wddm71 */
static volatile LONG Q2qScanAdoptBroken, Q2qScanAdoptSkips, Q2qScanAdoptFails, Q2qScanWitnessOk, Q2qScanWitnessFlat; /* wddm72 */
static volatile LONG Q2qFlipSampleLit, Q2qFlipSampleBlack, Q2qFlipSampleEvents, Q2qFlipSampleLast = -1; /* wddm124 */
static volatile LONG Q2qScanReclaimed, Q2qScanReclaimRefused, Q2qScanReclaimNone, Q2qScanReclaimOff, Q2qScanReclaimEvents; /* reclaim */
static volatile ULONG Q2qScanCurPa; /* reclaim: inner address last given to the pipes */
static VOID q2q_scan_reclaim_event(const char *stage, NTSTATUS status, ULONGLONG value) /* reclaim */
{
    if (InterlockedIncrement(&Q2qScanReclaimEvents) <= 48) q2q_wddm_event(stage, status, value);
}

static VOID q2q_disp_event(ULONG kind, const char *stage, NTSTATUS status, ULONGLONG value)
{
    if (InterlockedIncrement(&Q2qDispSeen[kind]) <= Q2Q_DISP_DETAIL) q2q_wddm_event(stage, status, value);
}

/* ---- vsync ---- */

static KSYNCHRONIZE_ROUTINE q2q_disp_vsync_sync;
static BOOLEAN q2q_disp_vsync_sync(PVOID context)
{
    DXGKARGCB_NOTIFY_INTERRUPT_DATA data;
    ULONG mask = context ? *(const ULONG *)context : 3U; /* wddm88: bit 0 inner, bit 1 cover */
    if (!Q2qWddmStarted) return FALSE;
    RtlZeroMemory(&data, sizeof(data));
    data.InterruptType = DXGK_INTERRUPT_CRTC_VSYNC;
    data.CrtcVsync.VidPnTargetId = 0;
    data.CrtcVsync.PhysicalAddress = Q2qDispShownPa;
    if (mask & 1U) Q2qWddmDxgk.DxgkCbNotifyInterrupt(Q2qWddmDxgk.DeviceHandle, &data);
    if (Q2qCovOn && (mask & 2U)) { /* wddm74 */
        RtlZeroMemory(&data, sizeof(data));
        data.InterruptType = DXGK_INTERRUPT_CRTC_VSYNC;
        data.CrtcVsync.VidPnTargetId = 1;
        data.CrtcVsync.PhysicalAddress = Q2qCovShownPa;
        Q2qWddmDxgk.DxgkCbNotifyInterrupt(Q2qWddmDxgk.DeviceHandle, &data);
    }
    if (Q2qExtPath && (mask & 4U)) { /* h4: source / target 2 */
        RtlZeroMemory(&data, sizeof(data));
        data.InterruptType = DXGK_INTERRUPT_CRTC_VSYNC;
        data.CrtcVsync.VidPnTargetId = 2;
        data.CrtcVsync.PhysicalAddress = Q2qExtShownPa;
        Q2qWddmDxgk.DxgkCbNotifyInterrupt(Q2qWddmDxgk.DeviceHandle, &data);
    }
    Q2qWddmDxgk.DxgkCbQueueDpc(Q2qWddmDxgk.DeviceHandle);
    return TRUE;
}

/* h4r6e6: the panels' software vsync on the external's frame start (external period = 1-4 panel periods, +-0.5 %). */
static volatile LONG Q2qE6Off, Q2qE6AutoHz, Q2qE6Defer, Q2qE6Defers, Q2qE6Late, Q2qE6LockAdj;
static volatile LONG Q2qE7Fast, Q2qE7Miss; /* h4r6e7 */
static VOID q2q_e6_lock_one(LONG64 now, LONG64 ip, LONG64 ep, LONG64 *next)
{
    LONG64 k, d;
    if (ip <= 0 || ep <= 0) return;
    k = (ep + ip / 2) / ip;
    d = ep - k * ip;
    if (d < 0) d = -d;
    if (k < 1 || k > 4 || d * 200 > ep) return;
    d = *next - now;   /* h4r6e7: due within half a period = this frame's vsync, not fired yet: fire it at this tick */
    if (d <= ip / 2) { if (d > 5000) InterlockedIncrement(&Q2qE6LockAdj); *next = now; return; }
    if (d - ip < -5000 || d - ip > 5000) InterlockedIncrement(&Q2qE6LockAdj);
    *next = now + ip;
}
static VOID q2q_e6_lock(LONG64 now)
{
    if (Q2qE6Off & 1) return;
    q2q_e6_lock_one(now, Q2Q_DISP_PERIOD, Q2Q_EXT_PERIOD, &Q2qDispNextVsync);
    if (Q2qCovOn) q2q_e6_lock_one(now, Q2Q_COV_PERIOD, Q2Q_EXT_PERIOD, &Q2qCovNextVsync);
}
/* h4r6e6: the h4r6e2 completion rule of source 2 at a frame start (or at the held vsync of h4r6e6) */
static VOID q2q_e6_complete(LONG64 now, ULONG fl, ULONG fc, BOOLEAN *eflip)
{
    if (Q2qExtFlipPending && ((Q2qExtScanSeq == Q2qExtScanDone && !(fl & Q2Q_DPX_FLUSH_DMA0) && fc != Q2qExtPointFrame) ||
            ++Q2qExtFlipWait >= 6)) {
        LONG64 lat = now - Q2qExtFlipAt;
        if (Q2qExtFlipWait >= 6) InterlockedIncrement(&Q2qExtForced);
        InterlockedExchange(&Q2qExtFlipPending, 0);
        InterlockedExchange(&Q2qExtFlipWait, 0);
        Q2qExtShownPa = Q2qExtScanPa;
        *eflip = TRUE;
        if (Q2qE5TShown && !Q2qE5TFlip) InterlockedCompareExchange(&Q2qE5TFlip, (LONG)(now / 10000LL), 0); /* h4r6e5 */
        InterlockedIncrement(&Q2qExtEflips);
        if (lat >= 0 && lat < 10000000LL) { Q2qExtLatSum += lat; ++Q2qExtLatN; if (lat > Q2qExtLatMax) Q2qExtLatMax = lat; }
    }
}

/* DISPATCH_LEVEL, every 0.5 ms (wddm88). */
static volatile LONG Q2qItOff; /* h4r6it2: tentative definition, the same object as in the governor include */
static volatile LONG Q2qFoldKeep, Q2qCvCommitMs, Q2qCvFlipMs; /* h4r6cv: tentative definitions (governor / fold includes) */
static volatile LONG Q2qAvsChildOn, Q2qUdcMaskOn, Q2qUdcMaskApplied, Q2qUdcMaskSeq; /* h4r6e11cam */
static EXT_CALLBACK q2q_disp_tick;
static VOID q2q_disp_tick(PEX_TIMER timer, PVOID context)
{
    LONG64 now = (LONG64)KeQueryInterruptTime();
    BOOLEAN flip = FALSE, tick = FALSE, result = FALSE, ctick = FALSE, cflip = FALSE, etick = FALSE, eflip = FALSE; /* h4 */
    ULONG mask = 0;
    LONG seq;
    UNREFERENCED_PARAMETER(timer);
    UNREFERENCED_PARAMETER(context);
    if (!Q2qDispOn || !Q2qWddmStarted) return;
    q2q_dcvs_sample(*(volatile ULONG *)&Q2qMsmFence != *(volatile ULONG *)&Q2qMsmCompleted); /* wddm75 */
    /* wddm75: the vsync first; flips complete only at it */
    if (now >= Q2qDispNextVsync) {
        tick = TRUE;
        Q2qDispNextVsync += Q2Q_DISP_PERIOD;
        if (Q2qDispNextVsync <= now) Q2qDispNextVsync = now + Q2Q_DISP_PERIOD;
        Q2qDispLastVsync = now;
    }
    if (Q2qCovOn && now >= Q2qCovNextVsync) { /* wddm88: the cover's own deadline */
        ctick = TRUE;
        Q2qCovNextVsync += Q2Q_COV_PERIOD;
        if (Q2qCovNextVsync <= now) Q2qCovNextVsync = now + Q2Q_COV_PERIOD;
        Q2qCovLastVsync = now;
    }
    { /* h4r6e2 (E4): with the stream up, source 2's vsync is the INTF0 frame counter and a flip completes at the first frame
       * start after DMA0 latched it (CTL2 FLUSH_DMA0 cleared) and after the frame of its present; else the software deadline */
        BOOLEAN hw = FALSE;
        if (Q2qExtPath && !Q2qExtHwOff) {
            InterlockedIncrement(&Q2qExtRegUsers);
            if (Q2qExtMdpLive && Q2qExtShown && Q2qExtStreaming && Q2qExtMdp.Intf0 && Q2qExtMdp.Ctl2) {
                ULONG fc = Q2Q_DPX_RD(Q2qExtMdp.Intf0, 0x0ACU); /* INTF_FRAME_COUNT */
                ULONG fl = Q2Q_DPX_RD(Q2qExtMdp.Ctl2, Q2Q_DPX_CTL_FLUSH);
                if (fc != Q2qExtHwFrame) {
                    Q2qExtHwFrame = fc;
                    Q2qExtHwSeenAt = now;
                    Q2qExtLastVsync = now;
                    Q2qExtNextVsync = now + Q2Q_EXT_PERIOD;
                    InterlockedIncrement(&Q2qExtHwFrames);
                    q2q_e6_lock(now); /* h4r6e6 */
                    if (!(Q2qE6Off & 2) && Q2qExtFlipPending && Q2qExtScanSeq == Q2qExtScanDone && (fl & Q2Q_DPX_FLUSH_DMA0) &&
                            fc != Q2qExtPointFrame && Q2qExtFlipWait < 5) {
                        Q2qE6Defer = 1; /* h4r6e6: the vsync of this frame waits for the flush to clear (<= 2 ms) */
                        InterlockedIncrement(&Q2qE6Defers);
                    } else {
                        Q2qE6Defer = 0;
                        etick = TRUE;
                        q2q_e6_complete(now, fl, fc, &eflip);
                    }
                } else if (Q2qE6Defer && (!(fl & Q2Q_DPX_FLUSH_DMA0) || now - Q2qExtHwSeenAt >= 20000LL)) { /* h4r6e6 */
                    Q2qE6Defer = 0;
                    etick = TRUE;
                    if (!(fl & Q2Q_DPX_FLUSH_DMA0)) InterlockedIncrement(&Q2qE6Late);
                    q2q_e6_complete(now, fl, fc, &eflip);
                }
                /* a counter that does not move for 3 periods (not enabled, stalled timing engine): the software deadline */
                hw = (BOOLEAN)(now - Q2qExtHwSeenAt < 3 * Q2Q_EXT_PERIOD);
            }
            InterlockedDecrement(&Q2qExtRegUsers);
        }
        InterlockedExchange(&Q2qExtHwNow, hw ? 1 : 0);
        if (!tick && now >= Q2qDispNextVsync) { /* h4r6e7: a panel vsync the lock made due at this tick */
            tick = TRUE;
            Q2qDispNextVsync = now + Q2Q_DISP_PERIOD;
            Q2qDispLastVsync = now;
        }
        if (Q2qCovOn && !ctick && now >= Q2qCovNextVsync) {
            ctick = TRUE;
            Q2qCovNextVsync = now + Q2Q_COV_PERIOD;
            Q2qCovLastVsync = now;
        }
    if (!hw && Q2qExtPath && now >= Q2qExtNextVsync) { /* h4: source 2 at 60 Hz; its flip completes at its own tick */
        etick = TRUE;
        Q2qExtNextVsync += Q2Q_EXT_PERIOD;
        if (Q2qExtNextVsync <= now) Q2qExtNextVsync = now + Q2Q_EXT_PERIOD;
        Q2qExtLastVsync = now;
        if (Q2qExtFlipPending && (!Q2qExtStreaming || Q2qExtScanSeq == Q2qExtScanDone || ++Q2qExtFlipWait >= 3)) { /* h4 rev 3 */
            InterlockedExchange(&Q2qExtFlipPending, 0);
            InterlockedExchange(&Q2qExtFlipWait, 0);
            Q2qExtShownPa = Q2qExtScanPa;
            eflip = TRUE;
            InterlockedIncrement(&Q2qExtEflips); /* h4r6e2 */
        }
    }
    } /* h4r6e2 */
    seq = Q2qDispScanSeq;
    if (seq != Q2qDispScanDone && seq != Q2qDispKicked) {
        InterlockedExchange(&Q2qDispKicked, seq);
        KeSetEvent(&Q2qWaKick, IO_NO_INCREMENT, FALSE);
    }
    if (tick && Q2qDispFlipPending && seq == Q2qDispScanDone) {
        InterlockedExchange(&Q2qDispFlipPending, 0);
        Q2qDispShownPa = Q2qDispScanPa;
        Q2qDispLastFlipDone = now;
        flip = TRUE;
    }
    if (Q2qCovOn) { /* wddm74: cover flips, same rules */
        LONG cseq = Q2qCovScanSeq;
        if (cseq != Q2qCovScanDone) KeSetEvent(&Q2qWaKick, IO_NO_INCREMENT, FALSE);
        if (ctick && Q2qCovFlipPending && cseq == Q2qCovScanDone) { /* wddm88: at the cover's tick */
            InterlockedExchange(&Q2qCovFlipPending, 0);
            Q2qCovShownPa = Q2qCovScanPa;
            Q2qCovLastFlipDone = now;
            cflip = TRUE;
        }
    }
    if (Q2qExtKickReady) { /* h4 rev 3: a new flip of source 2 for q2q_ext_thread */
        LONG eseq = Q2qExtScanSeq;
        if (eseq != Q2qExtScanDone && eseq != Q2qExtKicked) {
            InterlockedExchange(&Q2qExtKicked, eseq);
            KeSetEvent(&Q2qExtKick, IO_NO_INCREMENT, FALSE);
        }
    }
    if (flip || (tick && Q2qDispVsyncOn)) mask |= 1U; /* wddm88 */
    if (cflip || (ctick && Q2qDispVsyncOn)) mask |= 2U;
    if (eflip || (etick && Q2qDispVsyncOn)) mask |= 4U; /* h4 */
    if (mask) {
        InterlockedIncrement(&Q2qDispNotifies);
        Q2qWddmDxgk.DxgkCbSynchronizeExecution(Q2qWddmDxgk.DeviceHandle, q2q_disp_vsync_sync, &mask, 0, &result);
    }
    { /* h4r6it: idle tick (0.5 ms while anything is happening, the vsync period after 100 ms of nothing) */
        BOOLEAN active = Q2qDispVsyncOn || Q2qDispFlipPending || Q2qExtPath || Q2qExtFlipPending ||
            Q2qDispScanSeq != Q2qDispScanDone || (Q2qCovOn && (Q2qCovFlipPending || Q2qCovScanSeq != Q2qCovScanDone)) ||
            *(volatile ULONG *)&Q2qMsmFence != *(volatile ULONG *)&Q2qMsmCompleted;
        LONG64 period = Q2Q_DISP_PERIOD;
        if (active || Q2qItOff) { /* h4r6it2: Q2qItOff = 1 behaves as always active */
            Q2qDispIdleTicks = 0;
            if (Q2qDispSlow) {
                InterlockedExchange(&Q2qDispSlow, 0);
                ExSetTimer(Q2qDispTimer, -5000LL, 5000LL, NULL);
                InterlockedIncrement(&Q2qDispSlowExits);
                if (InterlockedIncrement(&Q2qDispSlowRows) <= 32)
                    q2q_wddm_event("it_slow_enter_exit", STATUS_SUCCESS, ((ULONGLONG)(ULONG)Q2qDispSlowEnters << 32) | (ULONG)Q2qDispSlowExits);
            }
        } else if (!Q2qDispSlow && ++Q2qDispIdleTicks >= 200 && period >= 20000LL && period <= 400000LL) {
            InterlockedExchange(&Q2qDispSlow, 1);
            ExSetTimer(Q2qDispTimer, -period, period, NULL);
            InterlockedIncrement(&Q2qDispSlowEnters);
            if (InterlockedIncrement(&Q2qDispSlowRows) <= 32)
                q2q_wddm_event("it_slow_enter_exit", STATUS_SUCCESS, ((ULONGLONG)(ULONG)Q2qDispSlowEnters << 32) | (ULONG)Q2qDispSlowExits);
        }
    }
    if (!Q2qDispStatStart) Q2qDispStatStart = now;
    else if (now - Q2qDispStatStart >= 100000000LL) {
        Q2qDispStatStart = now;
        if (Q2qDispStatRows < 24) {
            ++Q2qDispStatRows;
            q2q_wddm_event("wddm16_display_flips_copies", STATUS_SUCCESS,
                ((ULONGLONG)(ULONG)Q2qDispFlips << 32) | (ULONG)Q2qDispCopies);
            q2q_wddm_event("wddm16_display_notifies_rect_copies", STATUS_SUCCESS,
                ((ULONGLONG)(ULONG)Q2qDispNotifies << 32) | (ULONG)Q2qDispRectCopies);
            q2q_wddm_event("wddm16_display_copy_microseconds_total", STATUS_SUCCESS, (ULONG)Q2qDispCopyUs);
            q2q_wddm_event("wddm69_scan_direct_flips_fallbacks", STATUS_SUCCESS,
                ((ULONGLONG)(ULONG)Q2qScanDirectFlips << 32) | (ULONG)Q2qScanFallbacks);
            q2q_wddm_event("wddm69_scan_fence_wait_us_total", STATUS_SUCCESS, (ULONGLONG)Q2qScanWaitUs);
            q2q_wddm_event("wddm74_cover_flips_direct_staged", STATUS_SUCCESS,
                ((ULONGLONG)(ULONG)Q2qCovFlips << 40) | ((ULONGLONG)((ULONG)Q2qCovDirect & 0xfffff) << 20) |
                ((ULONG)Q2qCovStaged & 0xfffff));
            q2q_wddm_event("wddm77_epss_perf_state_d2_d1_d0", STATUS_SUCCESS, q2q_cpuperf_row());
            q2q_wddm_event("wddm75_dcvs_level_votes_fails_on", STATUS_SUCCESS,
                ((ULONGLONG)(ULONG)Q2qDcvsLevel << 48) | ((ULONGLONG)((ULONG)Q2qDcvsVotes & 0xffff) << 32) |
                ((ULONGLONG)((ULONG)Q2qDcvsFails & 0xffff) << 16) | (ULONG)(Q2qDcvsOn & 0xffff));
            q2q_wddm_event("wddm75_dcvs_windows_l0_l1_l2_l3_l4", STATUS_SUCCESS,
                ((ULONGLONG)((ULONG)Q2qDcvsWindows[0] & 0xfff) << 48) | ((ULONGLONG)((ULONG)Q2qDcvsWindows[1] & 0xfff) << 36) |
                ((ULONGLONG)((ULONG)Q2qDcvsWindows[2] & 0xfff) << 24) | ((ULONGLONG)((ULONG)Q2qDcvsWindows[3] & 0xfff) << 12) |
                ((ULONG)Q2qDcvsWindows[4] & 0xfff));
            q2q_wddm_event("wddm72_adopt_skips_fails_witness_ok_flat_broken", STATUS_SUCCESS,
                ((ULONGLONG)(ULONG)Q2qScanAdoptSkips << 48) | ((ULONGLONG)((ULONG)Q2qScanAdoptFails & 0xffff) << 32) |
                ((ULONGLONG)((ULONG)Q2qScanWitnessOk & 0xffff) << 16) | ((ULONG)(Q2qScanWitnessFlat & 0xff) << 8) |
                (ULONG)(Q2qScanAdoptBroken & 0xff));
            q2q_wddm_event("wddm124_flip_sample_lit_black", STATUS_SUCCESS,
                ((ULONGLONG)(ULONG)Q2qFlipSampleLit << 32) | (ULONG)Q2qFlipSampleBlack);
            q2q_wddm_event("wddm71_scan_pool_taken_missed_released", STATUS_SUCCESS,
                ((ULONGLONG)(ULONG)Q2qScanContigMade << 40) | ((ULONGLONG)(ULONG)Q2qScanContigMiss << 20) |
                (ULONG)Q2qScanPoolReleased);
            q2q_wddm_event("it_slow_now_enters_exits", STATUS_SUCCESS, /* h4r6it */
                ((ULONGLONG)(Q2qDispSlow & 1) << 63) | ((ULONGLONG)((ULONG)Q2qDispSlowEnters & 0x7fffffff) << 32) | (ULONG)Q2qDispSlowExits);
            q2q_wddm_event("reclaim_scan_reclaimed_refused_none", STATUS_SUCCESS, /* reclaim */
                ((ULONGLONG)(ULONG)Q2qScanReclaimed << 40) | ((ULONGLONG)((ULONG)Q2qScanReclaimRefused & 0xfffff) << 20) |
                ((ULONG)Q2qScanReclaimNone & 0xfffff));
            if (Q2qExtOn) q2q_wddm_event("h4_ext_flips_path_hpdoff_w_h", STATUS_SUCCESS, /* h4 */
                ((ULONGLONG)(ULONG)Q2qExtFlips << 40) | ((ULONGLONG)(Q2qExtPath & 1) << 36) | ((ULONGLONG)(Q2qHpdOff[2] & 1) << 32) |
                ((Q2qExtW & 0xffffU) << 16) | (Q2qExtH & 0xffffU));
        }
    }
}

static NTSTATUS q2q_disp_get_scan_line(DXGKARG_GETSCANLINE *arguments)
{
    LONG64 since, period;
    ULONG height, total, line;
    if (!arguments) return STATUS_INVALID_PARAMETER;
    period = arguments->VidPnTargetId == 2 && Q2qExtOn ? Q2Q_EXT_PERIOD : arguments->VidPnTargetId == 1 && Q2qCovOn ? Q2Q_COV_PERIOD : Q2Q_DISP_PERIOD; /* wddm88; h4 */
    since = (LONG64)KeQueryInterruptTime() - (arguments->VidPnTargetId == 2 && Q2qExtOn ? Q2qExtLastVsync :
        arguments->VidPnTargetId == 1 && Q2qCovOn ? Q2qCovLastVsync : Q2qDispLastVsync);
    height = q2q_disp_h(arguments->VidPnTargetId); /* wddm74 */
    total = height + Q2Q_DISP_VBLANK;
    if (since < 0 || since >= period) since = 0;
    line = (ULONG)(since * total / period);
    arguments->InVerticalBlank = line >= height;
    arguments->ScanLine = line;
    return STATUS_SUCCESS;
}

/* ---- wddm69: direct scanout of contiguous primaries through VIG0/VIG1 (scripts/derive/scan_direct_69.py, 69b.py;
 * the register accesses are q2q_wddm_scan_mdp.inc) ---- */

static VOID q2q_scan_event(const char *stage, NTSTATUS status, ULONGLONG value)
{
    if (InterlockedIncrement(&Q2qScanEvents) <= 64) q2q_wddm_event(stage, status, value);
}

/* PASSIVE_LEVEL, display start, after the framebuffer was taken over. */
static VOID q2q_scan_setup(VOID)
{
    ULONG values[6] = { 0, 0, 0, 0, 0, 0 };
    BOOLEAN ok = q2q_mdp_scan_setup((ULONGLONG)Q2qDispPost.PhysicAddress.QuadPart, Q2qDispFbBytes, Q2qDispPost.Pitch, values);
    q2q_scan_event("wddm69_scan_vig0_addr_stride", STATUS_SUCCESS, ((ULONGLONG)values[0] << 32) | values[1]);
    q2q_scan_event("wddm69_scan_vig1_addr_stride", STATUS_SUCCESS, ((ULONGLONG)values[3] << 32) | values[4]);
    q2q_scan_event("wddm69_scan_vig_formats", STATUS_SUCCESS, ((ULONGLONG)values[2] << 32) | values[5]);
    if (!ok) {
        q2q_scan_event("wddm69_scan_preconditions_failed", STATUS_NOT_SUPPORTED, 0);
        return;
    }
    q2q_scan_pool_init(max(ROUND_TO_PAGES((SIZE_T)Q2qDispPost.Pitch * Q2qDispPost.Height), /* wddm71: before any primary */
        (((SIZE_T)((Q2qDispPost.Width * 4U + 255U) & ~255U) * Q2qDispPost.Height + 0xFFFFFU) & ~(SIZE_T)0xFFFFF))); /* pool16: DWM primaries are 256-byte pitch, 1 MiB rounded */
    Q2qScanWantBytes = ROUND_TO_PAGES((SIZE_T)Q2qDispPost.Pitch * Q2qDispPost.Height);
    InterlockedExchange(&Q2qScanReady, 1);
    q2q_scan_event("wddm69_scan_ready_primary_bytes", STATUS_SUCCESS, Q2qScanWantBytes);
}

/* wddm71: copy thread, PASSIVE_LEVEL, engine lock THEN scan lock held (the order of every other path). Reports the
 * buffer object's last fence (known: it is an msm buffer) and TRUE with its scanout address when the pipes can fetch it
 * directly (mode size, 32 bpp pitch within the 16-bit stride, one contiguous run below 4 GiB). */
static BOOLEAN q2q_scan_lookup(Q2Q_WA_ALLOC *alloc, ULONG *pa, ULONG *fence, BOOLEAN *known)
{
    Q2Q_MSM_BO *bo;
    SIZE_T need;
    ULONG address = 0;
    *pa = 0; *fence = 0; *known = FALSE;
    if (!alloc || !alloc->Desc.bo) return FALSE;
    bo = q2q_msm_bo(alloc->Desc.bo);
    if (!bo) return FALSE;
    *fence = bo->LastFence;
    *known = TRUE;
    if (!Q2qScanReady || alloc->Desc.width != Q2qDispPost.Width ||
            alloc->Desc.height != Q2qDispPost.Height || alloc->Desc.pitch < alloc->Desc.width * 4U ||
            (alloc->Desc.pitch & 63U) || alloc->Desc.pitch > 0xffffU || (alloc->Desc.bo_offset & 63U)) return FALSE;
    need = (SIZE_T)alloc->Desc.bo_offset + (SIZE_T)alloc->Desc.pitch * alloc->Desc.height;
    if (!bo->Mdl || bo->Bytes < need || !q2q_scan_mdl_contiguous(bo->Mdl, need, &address)) return FALSE;
    *pa = address + alloc->Desc.bo_offset;
    return TRUE;
}

/* The pipes back on the framebuffer (its content must already be the frame to show). */
static VOID q2q_scan_restore(VOID)
{
    if (!Q2qScanReady || !InterlockedExchange(&Q2qScanActive, 0)) return;
    q2q_mdp_scan_restore();
    if (InterlockedIncrement(&Q2qScanFallbacks) <= 4) q2q_scan_event("wddm69_scan_back_to_framebuffer", STATUS_SUCCESS, 0);
}

/* wddm70: whole-frame copy into the framebuffer on the CALLING thread (never the copy workers, which only the copy
 * thread may feed): for DestroyAllocation and the display stop. */
static VOID q2q_scan_copy_plain(Q2Q_WA_ALLOC *alloc, PUCHAR pixels)
{
    ULONG y, rows = alloc->Desc.height < Q2qDispPost.Height ? alloc->Desc.height : Q2qDispPost.Height;
    SIZE_T bytes = (SIZE_T)(alloc->Desc.width < Q2qDispPost.Width ? alloc->Desc.width : Q2qDispPost.Width) * 4;
    for (y = 0; y < rows; ++y)
        RtlCopyMemory(Q2qDispFb + (SIZE_T)y * Q2qDispPost.Pitch, pixels + (SIZE_T)y * alloc->Desc.pitch, bytes);
}

/* ---- scanout (copy thread, PASSIVE_LEVEL, scan lock held) ---- */

static VOID q2q_disp_copy_rect(PUCHAR source, ULONG pitch, ULONG width, ULONG height, const RECT *rect)
{
    LONG l = rect->left, t = rect->top, r = rect->right, b = rect->bottom, y;
    /* wddm122: a smaller (centered) source mode lands in the middle of the panel */
    SIZE_T dx = width < Q2qDispPost.Width ? (Q2qDispPost.Width - width) / 2 : 0;
    SIZE_T dy = height < Q2qDispPost.Height ? (Q2qDispPost.Height - height) / 2 : 0;
    if (l < 0) l = 0;
    if (t < 0) t = 0;
    if (r > (LONG)width) r = (LONG)width;
    if (b > (LONG)height) b = (LONG)height;
    if (r > (LONG)Q2qDispPost.Width) r = (LONG)Q2qDispPost.Width;
    if (b > (LONG)Q2qDispPost.Height) b = (LONG)Q2qDispPost.Height;
    if (r <= l || b <= t) return;
    /* wddm62: large copies in row bands on the copy workers (copy thread only, like every caller here) */
    if (q2q_pc_copy(Q2qDispFb + ((SIZE_T)t + dy) * Q2qDispPost.Pitch + ((SIZE_T)l + dx) * 4, Q2qDispPost.Pitch,
            source + (SIZE_T)t * pitch + (SIZE_T)l * 4, pitch, (ULONG)(r - l) * 4U, b - t)) return;
    for (y = t; y < b; ++y)
        RtlCopyMemory(Q2qDispFb + ((SIZE_T)y + dy) * Q2qDispPost.Pitch + ((SIZE_T)l + dx) * 4,
            source + (SIZE_T)y * pitch + (SIZE_T)l * 4, (SIZE_T)(r - l) * 4);
}

/* reclaim (2026-11-29): copy thread, engine lock THEN scan lock held, no free pool entry for a mode-size primary of
 * `bytes`. pool1/dpx0 measured that DWM never destroys the primaries of the boot after a fold/unfold or a rotation
 * (no >= 15 MiB allocation destroyed, pool "released" 0), so the 4 inner entries stay taken and the new primaries are
 * copied by the CPU (~5 ms each, 2 flips in 3). Here the inner entry that was scanned out least recently, and not for
 * at least 2 s, is given back: its buffer's last submission retired, no user view, not the address the pipes fetch now,
 * still adopted exactly as q2q_scan_adopt left it. Its contents go back to the buffer's ORIGINAL pages (kept since the
 * adoption) and Q2qGpuBoAdoptPages maps those pages again at the buffer's same GPU address (the adoption the other way
 * round); then the entry is free. Any refusal of the remap stops reclaiming for this boot. TRUE when an entry was freed. */
static BOOLEAN q2q_scan_reclaim(SIZE_T bytes, PVOID keep)
{
    LONG i, count = Q2qScanPoolCount, best = -1;
    LARGE_INTEGER now, frequency;
    Q2Q_SCAN_POOL_ENTRY *entry;
    Q2Q_MSM_BO *victim = NULL;
    PMDL poolMdl = NULL;
    PVOID poolCpu = NULL;
    NTSTATUS status;
    ULONG s, handle;
    LONG64 age;
    if (Q2qScanReclaimOff || !GpuBoOwner) return FALSE;
    now = KeQueryPerformanceCounter(&frequency);
    for (i = 0; i < count; ++i) {
        Q2Q_SCAN_POOL_ENTRY *e = &Q2qScanPool[i];
        Q2Q_MSM_BO *m;
        PVOID b = e->Bo;
        if (!e->Va || e->Kind != 1 || !b || b == Q2Q_SCAN_RESERVED || b == keep || bytes > e->Bytes ||
                !e->OldMdl || !e->OldCpu || !e->Mdl || e->Checked == 2) continue;
        if (now.QuadPart - e->LastScanQpc < 2 * frequency.QuadPart) continue;
        if (Q2qScanActive && Q2qScanCurPa >= e->Pa && (ULONGLONG)Q2qScanCurPa < (ULONGLONG)e->Pa + e->Bytes) continue;
        m = q2q_msm_bo(e->Handle);
        if (!m || m->Bo != (Q2Q_MMUI_BO *)b || m->Cpu != (PVOID)e->Va || m->Mdl != e->Mdl || !m->Bytes || m->Bytes > e->Bytes ||
                (m->Bytes & (PAGE_SIZE - 1))) continue;
        if (m->LastFence && !q2q_msm_done(m->LastFence)) continue;
        for (s = 0; s < Q2Q_MSM_SHARES; ++s) if (m->Share[s].Va) break;
        if (s < Q2Q_MSM_SHARES) continue;
        if (best < 0 || e->LastScanQpc < Q2qScanPool[best].LastScanQpc) { best = i; victim = m; }
    }
    if (best < 0 || !victim) {
        if (InterlockedIncrement(&Q2qScanReclaimNone) <= 8) q2q_scan_reclaim_event("reclaim_no_idle_entry", STATUS_NO_MEMORY, bytes);
        return FALSE;
    }
    entry = &Q2qScanPool[best];
    handle = entry->Handle;
    age = (now.QuadPart - entry->LastScanQpc) * 1000LL / frequency.QuadPart;
    if (!q2q_pc_copy((PUCHAR)entry->OldCpu, PAGE_SIZE, entry->Va, PAGE_SIZE, PAGE_SIZE, (LONG)(victim->Bytes >> PAGE_SHIFT)))
        RtlCopyMemory(entry->OldCpu, entry->Va, victim->Bytes);
    KeMemoryBarrier();
    status = Q2qGpuBoAdoptPages(GpuBoOwner, (Q2Q_MMUI_BO *)entry->Bo, entry->OldMdl, entry->OldCpu, &poolMdl, &poolCpu);
    if (!NT_SUCCESS(status)) { /* the buffer keeps the entry's pages (Q2qGpuBoAdoptPages maps them back on a failed map) */
        InterlockedExchange(&Q2qScanReclaimOff, 1);
        InterlockedIncrement(&Q2qScanReclaimRefused);
        q2q_scan_reclaim_event("reclaim_remap_refused_off_index", status, ((ULONGLONG)best << 32) | handle);
        return FALSE;
    }
    if (poolMdl != entry->Mdl || poolCpu != (PVOID)entry->Va) {
        /* not expected: the buffer maps its original pages again, the entry is left taken and never reused */
        victim->Cpu = entry->OldCpu;
        victim->Mdl = entry->OldMdl;
        entry->Kind = 0;
        InterlockedExchange(&Q2qScanReclaimOff, 1);
        InterlockedIncrement(&Q2qScanReclaimRefused);
        q2q_scan_reclaim_event("reclaim_remap_unexpected_pool_view_off_index", STATUS_UNSUCCESSFUL, ((ULONGLONG)best << 32) | handle);
        return FALSE;
    }
    victim->Cpu = entry->OldCpu;
    victim->Mdl = entry->OldMdl;
    entry->OldMdl = NULL;
    entry->OldCpu = NULL;
    MmUnlockPages(entry->Mdl);
    IoFreeMdl(entry->Mdl);
    entry->Mdl = NULL;
    entry->Kind = 0;
    entry->Handle = 0;
    InterlockedExchangePointer((PVOID volatile *)&entry->Bo, NULL);
    InterlockedIncrement(&Q2qScanReclaimed);
    q2q_scan_reclaim_event("reclaim_entry_index_handle_age_ms", STATUS_SUCCESS,
        ((ULONGLONG)best << 56) | ((ULONGLONG)(handle & 0xffffffU) << 32) | (ULONG)(age > 0xffffffffLL ? 0xffffffffLL : age));
    return TRUE;
}

/* reclaim: scan lock held, direct inner flip to `pa`: the entry holding it was just scanned out. */
static VOID q2q_scan_touch(ULONG pa)
{
    LONG i, count = Q2qScanPoolCount;
    LONG64 now = KeQueryPerformanceCounter(NULL).QuadPart;
    InterlockedExchange((volatile LONG *)&Q2qScanCurPa, (LONG)pa);
    for (i = 0; i < count; ++i)
        if (Q2qScanPool[i].Va && pa >= Q2qScanPool[i].Pa && (ULONGLONG)pa < (ULONGLONG)Q2qScanPool[i].Pa + Q2qScanPool[i].Bytes)
            Q2qScanPool[i].LastScanQpc = now;
}

/* wddm72: copy thread, engine lock THEN scan lock held, the flipped primary unchanged since the lookup. Gives a
 * mode-size primary that is not contiguous a pool entry at its GPU address; TRUE with its scanout address. */
static BOOLEAN q2q_scan_adopt(Q2Q_WA_ALLOC *alloc, ULONG *pa)
{
    Q2Q_MSM_BO *bo;
    Q2Q_SCAN_POOL_ENTRY *entry;
    SIZE_T need;
    ULONG i, address = 0;
    NTSTATUS status;
    LARGE_INTEGER now;
    *pa = 0;
    if (!Q2qScanReady || Q2qScanAdoptBroken || !alloc || !alloc->Desc.bo || alloc->Desc.width != Q2qDispPost.Width ||
            alloc->Desc.height != Q2qDispPost.Height || alloc->Desc.pitch < alloc->Desc.width * 4U ||
            (alloc->Desc.pitch & 63U) || alloc->Desc.pitch > 0xffffU || (alloc->Desc.bo_offset & 63U)) return FALSE;
    need = (SIZE_T)alloc->Desc.bo_offset + (SIZE_T)alloc->Desc.pitch * alloc->Desc.height;
    bo = q2q_msm_bo(alloc->Desc.bo);
    if (!bo || bo->Zombie || !bo->Bo || !bo->Cpu || !bo->Mdl || bo->Bytes < need) return FALSE;
    if (bo->LastFence && !q2q_msm_done(bo->LastFence)) {
        if (InterlockedIncrement(&Q2qScanAdoptSkips) <= 8) q2q_scan_event("wddm72_adopt_skipped_busy", STATUS_DEVICE_BUSY, bo->LastFence);
        return FALSE;
    }
    for (i = 0; i < Q2Q_MSM_SHARES; ++i)
        if (bo->Share[i].Va) {
            if (InterlockedIncrement(&Q2qScanAdoptSkips) <= 8)
                q2q_scan_event("wddm72_adopt_skipped_user_view", STATUS_SHARING_VIOLATION, alloc->Desc.bo);
            return FALSE;
        }
    entry = q2q_scan_pool_reserve(bo->Bytes);
    if (!entry && q2q_scan_reclaim(bo->Bytes, bo->Bo)) entry = q2q_scan_pool_reserve(bo->Bytes); /* reclaim */
    if (!entry) {
        if (InterlockedIncrement(&Q2qScanAdoptFails) <= 8)
            q2q_scan_event("wddm72_adopt_no_pool_entry", STATUS_NO_MEMORY, ((ULONGLONG)alloc->Desc.bo << 32) | (ULONG)bo->Bytes);
        return FALSE;
    }
    if (!q2q_pc_copy(entry->Va + alloc->Desc.bo_offset, alloc->Desc.pitch, (PUCHAR)bo->Cpu + alloc->Desc.bo_offset,
            alloc->Desc.pitch, alloc->Desc.pitch, (LONG)alloc->Desc.height))
        RtlCopyMemory(entry->Va + alloc->Desc.bo_offset, (PUCHAR)bo->Cpu + alloc->Desc.bo_offset,
            (SIZE_T)alloc->Desc.pitch * alloc->Desc.height);
    status = q2q_scan_pool_commit(entry, GpuBoOwner, bo->Bo);
    if (!NT_SUCCESS(status)) {
        if (InterlockedIncrement(&Q2qScanAdoptFails) <= 8) q2q_scan_event("wddm72_adopt_remap_failed", status, alloc->Desc.bo);
        return FALSE;
    }
    entry->WitnessOld = q2q_scan_witness((PUCHAR)entry->OldCpu + alloc->Desc.bo_offset, alloc->Desc.pitch,
        alloc->Desc.height, alloc->Desc.width * 4U);
    entry->WitnessNew = entry->WitnessOld;
    now = KeQueryPerformanceCounter(NULL);
    entry->AdoptQpc = now.QuadPart;
    entry->LastScanQpc = now.QuadPart; entry->Handle = alloc->Desc.bo; entry->Kind = 1; /* reclaim */
    bo->Cpu = entry->Va;
    bo->Mdl = entry->Mdl;
    q2q_scan_event("wddm72_adopted_bo_pa", STATUS_SUCCESS, ((ULONGLONG)alloc->Desc.bo << 32) | entry->Pa);
    if (!q2q_scan_mdl_contiguous(bo->Mdl, need, &address)) return FALSE;
    *pa = address + alloc->Desc.bo_offset;
    return TRUE;
}

/* wddm72: scan lock held, before a direct flip of `alloc`. FALSE when adoption is now known broken (the buffer's CPU
 * view was moved back to the pages the GPU still writes). */
static BOOLEAN q2q_scan_witness_check(Q2Q_WA_ALLOC *alloc)
{
    Q2Q_MSM_BO *bo = alloc ? q2q_msm_bo(alloc->Desc.bo) : NULL;
    LONG i, count = Q2qScanPoolCount;
    LARGE_INTEGER now, frequency;
    if (!bo || !bo->Bo) return TRUE;
    for (i = 0; i < count; ++i) {
        Q2Q_SCAN_POOL_ENTRY *entry = &Q2qScanPool[i];
        ULONG oldNow, newNow;
        if (entry->Bo != (PVOID)bo->Bo || entry->Checked || !entry->OldCpu) continue;
        now = KeQueryPerformanceCounter(&frequency);
        if (now.QuadPart - entry->AdoptQpc < 2 * frequency.QuadPart) return TRUE;
        oldNow = q2q_scan_witness((PUCHAR)entry->OldCpu + alloc->Desc.bo_offset, alloc->Desc.pitch,
            alloc->Desc.height, alloc->Desc.width * 4U);
        newNow = q2q_scan_witness(entry->Va + alloc->Desc.bo_offset, alloc->Desc.pitch,
            alloc->Desc.height, alloc->Desc.width * 4U);
        if (oldNow != entry->WitnessOld) {
            InterlockedExchange(&Q2qScanAdoptBroken, 1);
            bo->Cpu = entry->OldCpu;
            bo->Mdl = entry->OldMdl;
            entry->Checked = 2;
            q2q_scan_event("wddm72_witness_original_pages_written_adoption_off", STATUS_UNSUCCESSFUL,
                ((ULONGLONG)oldNow << 32) | entry->WitnessOld);
            return FALSE;
        }
        if (newNow != entry->WitnessOld) {
            entry->Checked = 1;
            InterlockedIncrement(&Q2qScanWitnessOk);
            q2q_scan_event("wddm72_witness_ok_new_pages_written", STATUS_SUCCESS, ((ULONGLONG)newNow << 32) | entry->WitnessOld);
        } else if (InterlockedIncrement(&Q2qScanWitnessFlat) <= 8) {
            q2q_scan_event("wddm72_witness_inconclusive_unchanged", STATUS_SUCCESS, entry->WitnessOld);
        }
        return TRUE;
    }
    return TRUE;
}

/* wddm124: scan lock held, direct path. Read-only sample of the flipped primary (diagnostic). */
static VOID q2q_flip_sample(Q2Q_WA_ALLOC *alloc)
{
    static const UCHAR fx[5] = { 2, 2, 2, 1, 3 }, fy[5] = { 2, 1, 3, 2, 2 };
    Q2Q_MSM_BO *bo = alloc ? q2q_msm_bo(alloc->Desc.bo) : NULL;
    PUCHAR cpu;
    ULONG w, h, p, i, v[5], lit = 0;
    if (!bo || !bo->Cpu) return;
    w = alloc->Desc.width; h = alloc->Desc.height; p = alloc->Desc.pitch;
    cpu = (PUCHAR)bo->Cpu + alloc->Desc.bo_offset;
    for (i = 0; i < 5; ++i) {
        v[i] = *(volatile ULONG *)(cpu + (SIZE_T)(h * fy[i] / 4) * p + (SIZE_T)(w * fx[i] / 4) * 4);
        if ((v[i] & 0xffU) > 12 || ((v[i] >> 8) & 0xffU) > 12 || ((v[i] >> 16) & 0xffU) > 12) lit = 1;
    }
    if (lit) InterlockedIncrement(&Q2qFlipSampleLit); else InterlockedIncrement(&Q2qFlipSampleBlack);
    if ((LONG)lit != Q2qFlipSampleLast && InterlockedIncrement(&Q2qFlipSampleEvents) <= 96)
        q2q_wddm_event("wddm124_flip_sample_bo_lit_up_center", STATUS_SUCCESS,
            ((ULONGLONG)(alloc->Desc.bo & 0xffffU) << 48) | ((ULONGLONG)lit << 47) |
            (((ULONGLONG)(KeQueryInterruptTime() / 10000000ULL) & 0x7fffULL) << 32) | v[0]);
    InterlockedExchange(&Q2qFlipSampleLast, (LONG)lit);
}

static VOID q2q_disp_scanout(VOID)
{
    Q2Q_WA_ALLOC *alloc;
    PUCHAR pixels;
    LARGE_INTEGER frequency, before, after;
    ULONG pa = 0, fence = 0;
    BOOLEAN direct = FALSE, known = FALSE;
    LONG generation;
    /* wddm71: engine lock, then scan lock; nothing waits while holding either */
    KeWaitForSingleObject(&Q2qEngineLock, Executive, KernelMode, FALSE, NULL);
    KeWaitForSingleObject(&Q2qDispScanLock, Executive, KernelMode, FALSE, NULL);
    alloc = Q2qDispScanCur;
    generation = Q2qScanDestroyGen;
    if (alloc && Q2qDispVisible) direct = q2q_scan_lookup(alloc, &pa, &fence, &known);
    KeReleaseMutex(&Q2qDispScanLock, FALSE);
    KeReleaseMutex(&Q2qEngineLock, FALSE);
    if (!alloc) return;
    before = KeQueryPerformanceCounter(&frequency);
    if (known) {
        if (fence) (void)q2q_msm_wait_seqno(fence, q2q_msm_after_ms(100)); /* wddm71: this buffer's own work only */
    } else {
        q2q_msm_wait_idle(); /* wddm55: a primary without an msm buffer object */
    }
    after = KeQueryPerformanceCounter(NULL);
    InterlockedAdd64(&Q2qScanWaitUs, (after.QuadPart - before.QuadPart) * 1000000LL / frequency.QuadPart);
    if (!direct && known && Q2qScanReady && !Q2qScanAdoptBroken && Q2qDispVisible) {
        /* wddm72: adoption, engine lock then scan lock like every other path */
        KeWaitForSingleObject(&Q2qEngineLock, Executive, KernelMode, FALSE, NULL);
        KeWaitForSingleObject(&Q2qDispScanLock, Executive, KernelMode, FALSE, NULL);
        if (Q2qDispScanCur == alloc && Q2qScanDestroyGen == generation) direct = q2q_scan_adopt(alloc, &pa);
        KeReleaseMutex(&Q2qDispScanLock, FALSE);
        KeReleaseMutex(&Q2qEngineLock, FALSE);
    }
    KeWaitForSingleObject(&Q2qDispScanLock, Executive, KernelMode, FALSE, NULL);
    if (Q2qDispScanCur != alloc || Q2qScanDestroyGen != generation) {
        KeReleaseMutex(&Q2qDispScanLock, FALSE); /* replaced or destroyed meanwhile: its own path handles it */
        return;
    }
    if (direct && Q2qDispVisible && !q2q_scan_witness_check(alloc)) direct = FALSE; /* wddm72 */
    if (direct && Q2qDispVisible) {
        q2q_flip_sample(alloc); /* wddm124 */
        q2q_scan_touch(pa); /* reclaim */
        q2q_mdp_scan_point(pa, alloc->Desc.pitch);
        InterlockedExchange(&Q2qScanActive, 1);
        if (InterlockedIncrement(&Q2qScanDirectFlips) <= 4)
            q2q_scan_event("wddm69_scan_direct_flip_pa_pitch", STATUS_SUCCESS, ((ULONGLONG)pa << 32) | alloc->Desc.pitch);
        KeReleaseMutex(&Q2qDispScanLock, FALSE);
        return;
    }
    if (Q2qDispFb && Q2qDispVisible && (pixels = q2q_wa_pixels(alloc)) != NULL &&
            alloc->Desc.pitch >= alloc->Desc.width * 4) {
        RECT all;
        all.left = all.top = 0;
        all.right = (LONG)alloc->Desc.width;
        all.bottom = (LONG)alloc->Desc.height;
        before = KeQueryPerformanceCounter(&frequency);
        q2q_disp_copy_rect(pixels, alloc->Desc.pitch, alloc->Desc.width, alloc->Desc.height, &all);
        after = KeQueryPerformanceCounter(NULL);
        InterlockedExchangeAdd(&Q2qDispCopyUs, (LONG)((after.QuadPart - before.QuadPart) * 1000000 / frequency.QuadPart));
        InterlockedIncrement(&Q2qDispCopies);
        q2q_disp_event(0, "wddm16_scanout_copy", STATUS_SUCCESS,
            ((ULONGLONG)alloc->Desc.bo << 48) | ((ULONGLONG)(alloc->Desc.pitch & 0xffff) << 32) |
            ((ULONGLONG)(alloc->Desc.width & 0xffff) << 16) | (alloc->Desc.height & 0xffff));
        q2q_scan_restore(); /* wddm69: the framebuffer holds this frame now */
    } else {
        q2q_disp_event(1, "wddm16_scanout_without_pixels", STATUS_UNSUCCESSFUL, alloc->Desc.bo);
    }
    KeReleaseMutex(&Q2qDispScanLock, FALSE);
}

/* ---- wddm74: the cover source ---- */

/* PASSIVE_LEVEL, display start, after the inner scanout setup. TRUE: the cover is VidPN source/target 1. */
static BOOLEAN q2q_cov_start(VOID)
{
    ULONG values[6] = { 0, 0, 0, 0, 0, 0 }, pa = 0;
    SIZE_T bytes;
    BOOLEAN ok;
    if (!Q2qScanReady) return FALSE;
    ok = q2q_cov_setup((ULONGLONG)Q2qDispPost.PhysicAddress.QuadPart, (SIZE_T)Q2Q_COVER_FB_SPAN, Q2qDispPost.Pitch, values);
    q2q_cov_event("wddm74_cover_vig2_size_xy", STATUS_SUCCESS, ((ULONGLONG)values[0] << 32) | values[1]);
    q2q_cov_event("wddm74_cover_vig3_size_xy", STATUS_SUCCESS, ((ULONGLONG)values[3] << 32) | values[4]);
    q2q_cov_event("wddm74_cover_vig2_vig3_addr", STATUS_SUCCESS, ((ULONGLONG)values[2] << 32) | values[5]);
    if (!ok || Q2qCovWidth > 4096 || Q2qCovHeight > 4096 || (Q2qCovWidth * 4U) & 63U) {
        q2q_cov_event("wddm74_cover_preconditions_failed", STATUS_NOT_SUPPORTED, ((ULONGLONG)Q2qCovWidth << 32) | Q2qCovHeight);
        return FALSE;
    }
    Q2qCovStagePitch = Q2qCovWidth * 4U;
    bytes = ROUND_TO_PAGES((SIZE_T)Q2qCovStagePitch * Q2qCovHeight);
    Q2qCovStage = q2q_scan_contig_alloc(bytes, &pa);
    if (!Q2qCovStage || pa < Q2qCovRow * Q2qCovStagePitch) {
        q2q_cov_event("wddm74_cover_staging_refused", STATUS_INSUFFICIENT_RESOURCES, bytes);
        return FALSE;
    }
    Q2qCovStagePa = pa;
    RtlZeroMemory(Q2qCovStage, bytes);
    q2q_scan_pool_add(bytes, 3);
    q2q_cov_event("wddm74_cover_ready_width_height", STATUS_SUCCESS, ((ULONGLONG)Q2qCovWidth << 32) | Q2qCovHeight);
    return TRUE;
}

static BOOLEAN q2q_cov_geometry(Q2Q_WA_ALLOC *alloc)
{
    return alloc && alloc->Desc.bo && alloc->Desc.width == Q2qCovWidth && alloc->Desc.height == Q2qCovHeight &&
        alloc->Desc.pitch >= alloc->Desc.width * 4U && !(alloc->Desc.pitch & 63U) && alloc->Desc.pitch <= 0xffffU &&
        !(alloc->Desc.bo_offset & 63U);
}

/* Copy thread, engine lock then scan lock held. Like q2q_scan_lookup/q2q_scan_adopt for the cover size. */
static BOOLEAN q2q_cov_lookup(Q2Q_WA_ALLOC *alloc, BOOLEAN adopt, ULONG *pa, ULONG *fence, BOOLEAN *known)
{
    Q2Q_MSM_BO *bo;
    Q2Q_SCAN_POOL_ENTRY *entry;
    SIZE_T need;
    ULONG i, address = 0;
    *pa = 0; *fence = 0; *known = FALSE;
    if (!alloc || !alloc->Desc.bo) return FALSE;
    bo = q2q_msm_bo(alloc->Desc.bo);
    if (!bo) return FALSE;
    *fence = bo->LastFence;
    *known = TRUE;
    if (!q2q_cov_geometry(alloc)) return FALSE;
    need = (SIZE_T)alloc->Desc.bo_offset + (SIZE_T)alloc->Desc.pitch * alloc->Desc.height;
    if (!bo->Mdl || bo->Bytes < need) return FALSE;
    if (!q2q_scan_mdl_contiguous(bo->Mdl, need, &address)) {
        if (!adopt || Q2qScanAdoptBroken || bo->Zombie || !bo->Bo || !bo->Cpu || (bo->LastFence && !q2q_msm_done(bo->LastFence)))
            return FALSE;
        for (i = 0; i < Q2Q_MSM_SHARES; ++i) if (bo->Share[i].Va) return FALSE;
        entry = q2q_scan_pool_reserve(bo->Bytes);
        if (!entry) return FALSE;
        RtlCopyMemory(entry->Va + alloc->Desc.bo_offset, (PUCHAR)bo->Cpu + alloc->Desc.bo_offset,
            (SIZE_T)alloc->Desc.pitch * alloc->Desc.height);
        if (!NT_SUCCESS(q2q_scan_pool_commit(entry, GpuBoOwner, bo->Bo))) return FALSE;
        entry->WitnessOld = q2q_scan_witness((PUCHAR)entry->OldCpu + alloc->Desc.bo_offset, alloc->Desc.pitch,
            alloc->Desc.height, alloc->Desc.width * 4U);
        entry->WitnessNew = entry->WitnessOld;
        entry->AdoptQpc = KeQueryPerformanceCounter(NULL).QuadPart;
        bo->Cpu = entry->Va;
        bo->Mdl = entry->Mdl;
        q2q_cov_event("wddm74_cover_adopted_bo_pa", STATUS_SUCCESS, ((ULONGLONG)alloc->Desc.bo << 32) | entry->Pa);
        if (!q2q_scan_mdl_contiguous(bo->Mdl, need, &address)) return FALSE;
    }
    if (address + alloc->Desc.bo_offset < Q2qCovRow * alloc->Desc.pitch) return FALSE;
    *pa = address + alloc->Desc.bo_offset;
    return TRUE;
}

/* Copy thread. */
static VOID q2q_cov_scanout(VOID)
{
    Q2Q_WA_ALLOC *alloc;
    PUCHAR pixels;
    ULONG pa = 0, fence = 0, y;
    BOOLEAN direct = FALSE, known = FALSE;
    LONG generation;
    KeWaitForSingleObject(&Q2qEngineLock, Executive, KernelMode, FALSE, NULL);
    KeWaitForSingleObject(&Q2qDispScanLock, Executive, KernelMode, FALSE, NULL);
    alloc = Q2qCovScanCur;
    generation = Q2qCovGen;
    if (alloc && Q2qCovVisible) direct = q2q_cov_lookup(alloc, FALSE, &pa, &fence, &known);
    KeReleaseMutex(&Q2qDispScanLock, FALSE);
    KeReleaseMutex(&Q2qEngineLock, FALSE);
    if (!alloc) return;
    if (known) { if (fence) (void)q2q_msm_wait_seqno(fence, q2q_msm_after_ms(100)); }
    else q2q_msm_wait_idle();
    if (!direct && known && Q2qCovVisible) {
        KeWaitForSingleObject(&Q2qEngineLock, Executive, KernelMode, FALSE, NULL);
        KeWaitForSingleObject(&Q2qDispScanLock, Executive, KernelMode, FALSE, NULL);
        if (Q2qCovScanCur == alloc && Q2qCovGen == generation) direct = q2q_cov_lookup(alloc, TRUE, &pa, &fence, &known);
        KeReleaseMutex(&Q2qDispScanLock, FALSE);
        KeReleaseMutex(&Q2qEngineLock, FALSE);
    }
    KeWaitForSingleObject(&Q2qDispScanLock, Executive, KernelMode, FALSE, NULL);
    if (Q2qCovScanCur != alloc || Q2qCovGen != generation || !Q2qCovVisible) {
        KeReleaseMutex(&Q2qDispScanLock, FALSE);
        return;
    }
    if (direct && !q2q_scan_witness_check(alloc)) direct = FALSE;
    if (direct) {
        q2q_cov_point(pa, alloc->Desc.pitch);
        if (InterlockedIncrement(&Q2qCovDirect) <= 4)
            q2q_cov_event("wddm74_cover_direct_flip_pa_pitch", STATUS_SUCCESS, ((ULONGLONG)pa << 32) | alloc->Desc.pitch);
    } else if (q2q_cov_geometry(alloc) && (pixels = q2q_wa_pixels(alloc)) != NULL) {
        for (y = 0; y < Q2qCovHeight; ++y)
            RtlCopyMemory(Q2qCovStage + (SIZE_T)y * Q2qCovStagePitch, pixels + (SIZE_T)y * alloc->Desc.pitch,
                (SIZE_T)Q2qCovStagePitch);
        KeMemoryBarrier();
        q2q_cov_point(Q2qCovStagePa, Q2qCovStagePitch);
        if (InterlockedIncrement(&Q2qCovStaged) <= 4)
            q2q_cov_event("wddm74_cover_staged_flip", STATUS_SUCCESS, alloc->Desc.bo);
    } else {
        q2q_cov_event("wddm74_cover_flip_without_pixels", STATUS_UNSUCCESSFUL,
            ((ULONGLONG)alloc->Desc.width << 32) | alloc->Desc.height);
    }
    KeReleaseMutex(&Q2qDispScanLock, FALSE);
}

/* Copy thread, between two queue items. */
static VOID q2q_disp_thread_work(VOID)
{
    LONG seq;
    if (!Q2qDispOn) return;
    seq = Q2qDispScanSeq;
    if (seq != Q2qDispScanDone) {
        q2q_disp_scanout();
        InterlockedExchange(&Q2qDispScanDone, seq);
    }
    if (Q2qCovOn) { /* wddm74 */
        seq = Q2qCovScanSeq;
        if (seq != Q2qCovScanDone) {
            q2q_cov_scanout();
            InterlockedExchange(&Q2qCovScanDone, seq);
        }
    }
}

/* Copy thread, after a blt or a fill into dst. */
static VOID q2q_disp_present_rects(Q2Q_WA_ALLOC *dst, const RECT *rects, ULONG count)
{
    PUCHAR pixels;
    ULONG i;
    if (!Q2qDispOn || dst != Q2qDispScanCur || !Q2qDispFb || !Q2qDispVisible) return;
    if (Q2qScanActive) return; /* wddm69: the pipes fetch this primary itself */
    KeWaitForSingleObject(&Q2qDispScanLock, Executive, KernelMode, FALSE, NULL);
    if (dst == Q2qDispScanCur && (pixels = q2q_wa_pixels(dst)) != NULL && dst->Desc.pitch >= dst->Desc.width * 4) {
        for (i = 0; i < count; ++i)
            q2q_disp_copy_rect(pixels, dst->Desc.pitch, dst->Desc.width, dst->Desc.height, &rects[i]);
        InterlockedIncrement(&Q2qDispRectCopies);
    }
    KeReleaseMutex(&Q2qDispScanLock, FALSE);
}

/* DxgkDdiDestroyAllocation, before the allocation is freed. */
static VOID q2q_disp_alloc_destroyed(Q2Q_WA_ALLOC *alloc)
{
    BOOLEAN extWait = FALSE; /* h4 rev 3 */
    if (!Q2qWddmInitialised) return;
    KeWaitForSingleObject(&Q2qDispScanLock, Executive, KernelMode, FALSE, NULL);
    if (Q2qDispScanCur == alloc) {
        PUCHAR pixels;
        if (Q2qScanActive && Q2qDispFb && (pixels = q2q_wa_pixels(alloc)) != NULL && alloc->Desc.pitch >= alloc->Desc.width * 4) {
            q2q_scan_copy_plain(alloc, pixels); /* wddm70: its last frame, on this thread */
        }
        q2q_scan_restore();
        Q2qDispScanCur = NULL;
        InterlockedIncrement(&Q2qScanDestroyGen); /* wddm71 */
        q2q_disp_event(2, "wddm16_scanned_primary_destroyed", STATUS_SUCCESS, 0);
    }
    if (Q2qCovOn && Q2qCovScanCur == alloc) { /* wddm74: its last frame stays in the staging buffer */
        PUCHAR pixels = q2q_cov_geometry(alloc) ? q2q_wa_pixels(alloc) : NULL;
        ULONG y;
        if (pixels) {
            for (y = 0; y < Q2qCovHeight; ++y)
                RtlCopyMemory(Q2qCovStage + (SIZE_T)y * Q2qCovStagePitch, pixels + (SIZE_T)y * alloc->Desc.pitch,
                    (SIZE_T)Q2qCovStagePitch);
            KeMemoryBarrier();
            q2q_cov_point(Q2qCovStagePa, Q2qCovStagePitch);
        }
        Q2qCovScanCur = NULL;
        InterlockedIncrement(&Q2qCovGen);
    }
    if (Q2qExtScanCur == alloc) { /* h4; h4 rev 3: a copy of it stops at its next band */
        Q2qExtScanCur = NULL;
        InterlockedIncrement(&Q2qExtGen);
        q2q_ext_event("h4_ext_primary_destroyed", STATUS_SUCCESS, 0);
    }
    if (Q2qExtDirectAlloc == alloc) { /* h4 rev 3: DMA0 fetches this primary itself: LM4 back to its border, the frame waited out */
        Q2qExtDirectAlloc = NULL;
        if (Q2qExtMdpLive) {
            q2q_ext_unstage();
            extWait = TRUE;
        }
        q2q_extc_event("h4c_direct_primary_destroyed_unstaged", STATUS_SUCCESS, extWait);
    }
    KeReleaseMutex(&Q2qDispScanLock, FALSE);
    if (extWait) q2q_dpx_sleep_us(25000);
}

/* ---- start / stop ---- */

/* DxgkDdiStartDevice, after the adapter was offered to the port. Leaves 0 sources and 0
 * children when the firmware framebuffer cannot be taken over. */
static NTSTATUS q2q_disp_start(PULONG sources, PULONG children)
{
    NTSTATUS status;
    if (Q2qWddmDxgk.Size < FIELD_OFFSET(DXGKRNL_INTERFACE, DxgkCbAcquirePostDisplayOwnership) +
            sizeof(Q2qWddmDxgk.DxgkCbAcquirePostDisplayOwnership) || !Q2qWddmDxgk.DxgkCbAcquirePostDisplayOwnership ||
            !Q2qWddmDxgk.DxgkCbQueryVidPnInterface)
        return STATUS_REVISION_MISMATCH;
    RtlZeroMemory(&Q2qDispPost, sizeof(Q2qDispPost));
    status = Q2qWddmDxgk.DxgkCbAcquirePostDisplayOwnership(Q2qWddmDxgk.DeviceHandle, &Q2qDispPost);
    q2q_wddm_event("wddm16_acquire_post_width_height", status,
        ((ULONGLONG)Q2qDispPost.Width << 32) | Q2qDispPost.Height);
    q2q_wddm_event("wddm16_acquire_post_pitch_format", status,
        ((ULONGLONG)Q2qDispPost.Pitch << 32) | (ULONG)Q2qDispPost.ColorFormat);
    q2q_wddm_event("wddm16_acquire_post_physical_address", status, (ULONGLONG)Q2qDispPost.PhysicAddress.QuadPart);
    q2q_wddm_event("wddm16_acquire_post_target_acpi", status,
        ((ULONGLONG)Q2qDispPost.TargetId << 32) | Q2qDispPost.AcpiId);
    if (!NT_SUCCESS(status)) return status;
    if (!Q2qDispPost.Width || !Q2qDispPost.Height || !Q2qDispPost.PhysicAddress.QuadPart ||
            Q2qDispPost.Width > 8192 || Q2qDispPost.Height > 8192 || Q2qDispPost.Pitch < Q2qDispPost.Width * 4 ||
            (Q2qDispPost.ColorFormat != D3DDDIFMT_X8R8G8B8 && Q2qDispPost.ColorFormat != D3DDDIFMT_A8R8G8B8))
        return STATUS_GRAPHICS_INVALID_DISPLAY_ADAPTER;
    Q2qDispFbBytes = (SIZE_T)Q2qDispPost.Pitch * Q2qDispPost.Height;
    Q2qDispFb = MmMapIoSpaceEx(Q2qDispPost.PhysicAddress, Q2qDispFbBytes, PAGE_READWRITE | PAGE_WRITECOMBINE);
    if (!Q2qDispFb) return STATUS_INSUFFICIENT_RESOURCES;
    Q2qDispNextVsync = (LONG64)KeQueryInterruptTime() + Q2Q_DISP_PERIOD;
    Q2qCovNextVsync = Q2qDispNextVsync; /* wddm88 */
    Q2qDispTimer = ExAllocateTimer(q2q_disp_tick, NULL, EX_TIMER_HIGH_RESOLUTION);
    if (!Q2qDispTimer) {
        MmUnmapIoSpace(Q2qDispFb, Q2qDispFbBytes);
        Q2qDispFb = NULL;
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    q2q_dsi_probe(); /* wddm56: q2q_wddm_dsi_probe.inc */
    q2q_cover_probe(); /* wddm65: q2q_wddm_cover_probe.inc (read-only) */
    q2q_scan_setup(); /* wddm69: direct scanout */
    if (q2q_cov_start()) InterlockedExchange(&Q2qCovOn, 1); /* wddm74: the cover as source/target 1 */
    if (Q2qCovOn) InterlockedOr(&Q2qPanelWantOff[1], 2); /* gate3: the cover has no path until a CommitVidPn gives it one (touch gate; panel power acts at the next reason change) */
    if (Q2qCovOn) { Q2qSrcTarget[1] = -1; Q2qSrcTarget[2] = -1; } /* h4r6e11: only source 0 -> target 0 exists at POST */
    if (Q2qCovOn) { /* h4: the external DisplayPort child 2 (persistent Parameters\DpxChild, read once) */
        ULONG child = q2q_dpx_param(L"DpxChild");
        if (child == 1 || child == 2) {
            InterlockedExchange(&Q2qHpdOff[2], 1);
            InterlockedExchange(&Q2qExtOn, (LONG)child);
        }
        q2q_ext_event("h4_ext_child_gate", STATUS_SUCCESS, child);
    }
    q2q_dsi_cmd_trial(); /* wddm56: DCS reads only (q2q_wddm_dsi_cmd.inc) */
    q2q_br_init(); /* wddm58: brightness interface (q2q_wddm_brightness.inc) */
    q2q_dcvs_start(); /* wddm75: GPU DCVS governor (q2q_wddm_dcvs.inc) */
    q2q_cpuperf_start(); /* wddm77: CPU clusters at the top EPSS level (q2q_wddm_cpuperf.inc) */
    InterlockedExchange(&Q2qDispOn, 1);
    InterlockedExchange(&Q2qDispSlow, 0); /* h4r6it: the start always arms 0.5 ms */
    Q2qDispIdleTicks = 0;
    ExSetTimer(Q2qDispTimer, -5000LL, 5000LL, NULL); /* wddm88: 0.5 ms */
    if (Q2qExtOn == 2) q2q_ext_start(); /* h4b */
    { /* h4r6e11cam: opt-in VIDEO\QCOM_AVStream_8350 TypeOther child & Inner OLED UDC DSI0 self-mask */
        ULONG avs = q2q_dpx_param(L"Q2qAvsChild");
        ULONG udc = q2q_dpx_param(L"Q2qUdcMask");
        InterlockedExchange(&Q2qAvsChildOn, (avs == 1U) ? 1 : 0);
        InterlockedExchange(&Q2qUdcMaskOn, (udc == 1U) ? 1 : 0);
        InterlockedExchange(&Q2qUdcMaskApplied, 0);
        q2q_ext_event("h4_cam_avs_udc_gate", STATUS_SUCCESS, ((ULONGLONG)udc << 32) | avs);
    }
    *sources = Q2qExtOn ? 3 : Q2qCovOn ? 2 : 1; /* h4 */
    *children = (Q2qExtOn ? 3U : Q2qCovOn ? 2U : 1U) + (Q2qAvsChildOn ? 1U : 0U); /* h4r6e11cam */
    return STATUS_SUCCESS;
}

/* PASSIVE_LEVEL. The framebuffer stays mapped for DxgkDdiSystemDisplayWrite. */
static VOID q2q_disp_stop(VOID)
{
    q2q_dcvs_stop(); /* wddm75 */
    q2q_cpuperf_stop(); /* wddm77 */
    if (!InterlockedExchange(&Q2qDispOn, 0)) return;
    if (Q2qDispTimer) {
        EXT_DELETE_PARAMETERS parameters;
        ExInitializeDeleteTimerParameters(&parameters);
        ExDeleteTimer(Q2qDispTimer, TRUE, TRUE, &parameters);
        Q2qDispTimer = NULL;
    }
    KeFlushQueuedDpcs();
    if (Q2qExtThreadAlive) { /* h4 rev 3: q2q_ext_thread takes the link and the MDP down (at most 3 s) */
        LARGE_INTEGER extWait;
        extWait.QuadPart = -30000000LL;
        KeSetEvent(&Q2qExtKick, IO_NO_INCREMENT, FALSE);
        (VOID)KeWaitForSingleObject(&Q2qExtExited, Executive, KernelMode, FALSE, &extWait);
    }
    KeWaitForSingleObject(&Q2qDispScanLock, Executive, KernelMode, FALSE, NULL);
    if (Q2qScanActive && Q2qDispScanCur) {
        PUCHAR pixels = q2q_wa_pixels(Q2qDispScanCur);
        if (pixels && Q2qDispFb && Q2qDispScanCur->Desc.pitch >= Q2qDispScanCur->Desc.width * 4) {
            q2q_scan_copy_plain(Q2qDispScanCur, pixels); /* wddm70: on this thread */
        }
    }
    q2q_scan_restore();
    Q2qDispScanCur = NULL;
    InterlockedIncrement(&Q2qScanDestroyGen); /* wddm71 */
    if (Q2qCovOn) { /* wddm74: the cover pipes back on the framebuffer rows */
        q2q_cov_restore();
        Q2qCovScanCur = NULL;
        InterlockedIncrement(&Q2qCovGen);
    }
    Q2qExtScanCur = NULL; /* h4 */
    InterlockedIncrement(&Q2qExtGen); /* h4 rev 3 */
    InterlockedExchange(&Q2qExtPath, 0);
    KeReleaseMutex(&Q2qDispScanLock, FALSE);
}

/* ---- children / EDID ---- */

static NTSTATUS q2q_disp_child_relations(PDXGK_CHILD_DESCRIPTOR relations, ULONG bytes)
{
    q2q_disp_event(3, "wddm16_query_child_relations", STATUS_SUCCESS, bytes);
    if (!Q2qDispOn) return STATUS_NOT_SUPPORTED;
    { ULONG nvid = Q2qExtOn ? 3U : Q2qCovOn ? 2U : 1U;
      ULONG ntot = nvid + (Q2qAvsChildOn ? 1U : 0U);
      if (!relations || bytes < (ntot + 1U) * sizeof(*relations)) return STATUS_BUFFER_TOO_SMALL;
      RtlZeroMemory(relations, (ntot + 1U) * sizeof(*relations));
      if (Q2qAvsChildOn) {
          relations[nvid].ChildDeviceType = TypeOther;
          relations[nvid].ChildCapabilities.HpdAwareness = HpdAwarenessAlwaysConnected;
          relations[nvid].AcpiUid = 0;
          relations[nvid].ChildUid = 3;
      }
    }
    if (Q2qExtOn) { /* h4: the external DisplayPort monitor (USB-C DP alt mode) */
        relations[2].ChildDeviceType = TypeVideoOutput;
        relations[2].ChildCapabilities.HpdAwareness = HpdAwarenessInterruptible;
        relations[2].ChildCapabilities.Type.VideoOutput.InterfaceTechnology = D3DKMDT_VOT_DISPLAYPORT_EXTERNAL;
        relations[2].ChildCapabilities.Type.VideoOutput.MonitorOrientationAwareness = D3DKMDT_MOA_NONE;
        relations[2].ChildCapabilities.Type.VideoOutput.SupportsSdtvModes = FALSE;
        relations[2].AcpiUid = 2;
        relations[2].ChildUid = 2;
    }
    if (Q2qCovOn) { /* wddm74: the cover panel */
        relations[1].ChildDeviceType = TypeVideoOutput;
        relations[1].ChildCapabilities.HpdAwareness = HpdAwarenessInterruptible; /* wddm131 */
        relations[1].ChildCapabilities.Type.VideoOutput.InterfaceTechnology = D3DKMDT_VOT_INTERNAL;
        relations[1].ChildCapabilities.Type.VideoOutput.MonitorOrientationAwareness = D3DKMDT_MOA_NONE;
        relations[1].ChildCapabilities.Type.VideoOutput.SupportsSdtvModes = FALSE;
        relations[1].AcpiUid = 1;
        relations[1].ChildUid = 1;
    }
    relations[0].ChildDeviceType = TypeVideoOutput;
    relations[0].ChildCapabilities.HpdAwareness = HpdAwarenessInterruptible; /* wddm131 */
    relations[0].ChildCapabilities.Type.VideoOutput.InterfaceTechnology = D3DKMDT_VOT_INTERNAL;
    relations[0].ChildCapabilities.Type.VideoOutput.MonitorOrientationAwareness = D3DKMDT_MOA_NONE;
    relations[0].ChildCapabilities.Type.VideoOutput.SupportsSdtvModes = FALSE;
    relations[0].AcpiUid = 0;
    relations[0].ChildUid = 0;
    return STATUS_SUCCESS;
}

/* wddm131: Q2qHpdOff (child reported disconnected) is declared above (h4: 3 children) */
static NTSTATUS q2q_disp_child_status(PDXGK_CHILD_STATUS status)
{
    if (!Q2qDispOn || !status) return STATUS_NOT_SUPPORTED;
    q2q_disp_event(4, "wddm16_query_child_status", STATUS_SUCCESS, (ULONG)status->Type);
    switch (status->Type) {
    case StatusConnection:
        if (status->ChildUid == 3 && Q2qAvsChildOn) { status->HotPlug.Connected = TRUE; return STATUS_SUCCESS; }
        status->HotPlug.Connected = (status->ChildUid <= 2 && Q2qHpdOff[status->ChildUid]) ? FALSE : TRUE; /* wddm131; h4: child 2 */
        if (status->ChildUid == 2 && Q2qExtOn && InterlockedIncrement(&Q2qExtChildRows) <= 16) /* h4 rev 4 */
            q2q_wddm_event("h4_ext_query_child_status_connected", STATUS_SUCCESS, status->HotPlug.Connected ? 1U : 0U);
        return STATUS_SUCCESS;
    case StatusRotation:
        status->Rotation.Angle = 0;
        return STATUS_SUCCESS;
    default:
        return STATUS_NOT_SUPPORTED;
    }
}

/* EDID 1.4 with the one mode of the firmware framebuffer: a DSI panel has no DDC. */
static VOID q2q_disp_edid(UCHAR *e, ULONG child)
{
    static const UCHAR header[8] = { 0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x00 };
    static const UCHAR chroma[10] = { 0xEE, 0x91, 0xA3, 0x54, 0x4C, 0x99, 0x26, 0x0F, 0x50, 0x54 };
    static const char name[13] = { 'q','2','q',' ','P','a','n','e','l','\n',' ',' ',' ' };
    static const char coverName[13] = { 'q','2','q',' ','C','o','v','e','r','\n',' ',' ',' ' }; /* wddm74 */
    const ULONG hActive = q2q_disp_w(child), hFp = 64, hSync = 32, hBp = Q2Q_DISP_HBLANK - 96;
    const ULONG vActive = q2q_disp_h(child), vFp = 16, vSync = 2, vBp = Q2Q_DISP_VBLANK - 18;
    const ULONG hBlank = Q2Q_DISP_HBLANK, vBlank = Q2Q_DISP_VBLANK;
    const ULONG clk10k = (hActive + hBlank) * (vActive + vBlank) * Q2Q_DISP_REFRESH / 10000;
    /* 7.6 inch diagonal with the aspect of the mode */
    /* wddm83: the cover panel S6E3FAB is 54 x 148 mm (qcom,mdss-pan-physical-*-dimension of the DT) */
    const ULONG wMm = child == 1 ? 54 : hActive >= vActive ? 150 : 120;
    const ULONG hMm = child == 1 ? 148 : hActive >= vActive ? 120 : 150;
    UCHAR *d;
    ULONG i, sum = 0;
    UNREFERENCED_PARAMETER(hBp);
    UNREFERENCED_PARAMETER(vBp);
    RtlZeroMemory(e, 128);
    RtlCopyMemory(e, header, sizeof(header));
    e[8] = 0x45; e[9] = 0x51;                       /* "QJQ" */
    e[10] = child == 1 ? 0x61 : 0x60; e[11] = 0x06; /* wddm83: the cover's own product code (0x0661) */
    e[16] = 1; e[17] = 2026 - 1990;
    e[18] = 1; e[19] = 4;
    e[20] = 0xA0;
    e[21] = (UCHAR)((wMm + 5) / 10);
    e[22] = (UCHAR)((hMm + 5) / 10);
    e[23] = 0x78;
    e[24] = 0x02;
    RtlCopyMemory(&e[25], chroma, sizeof(chroma));
    for (i = 38; i < 54; ++i) e[i] = 0x01;
    d = &e[54];
    d[0] = (UCHAR)(clk10k & 0xFF);
    d[1] = (UCHAR)(clk10k >> 8);
    d[2] = (UCHAR)(hActive & 0xFF);
    d[3] = (UCHAR)(hBlank & 0xFF);
    d[4] = (UCHAR)(((hActive >> 8) << 4) | (hBlank >> 8));
    d[5] = (UCHAR)(vActive & 0xFF);
    d[6] = (UCHAR)(vBlank & 0xFF);
    d[7] = (UCHAR)(((vActive >> 8) << 4) | (vBlank >> 8));
    d[8] = (UCHAR)(hFp & 0xFF);
    d[9] = (UCHAR)(hSync & 0xFF);
    d[10] = (UCHAR)(((vFp & 0xF) << 4) | (vSync & 0xF));
    d[11] = (UCHAR)(((hFp >> 8) << 6) | ((hSync >> 8) << 4) | ((vFp >> 4) << 2) | (vSync >> 4));
    d[12] = (UCHAR)(wMm & 0xFF);
    d[13] = (UCHAR)(hMm & 0xFF);
    d[14] = (UCHAR)(((wMm >> 8) << 4) | (hMm >> 8));
    d[17] = 0x1E;
    d = &e[72];
    d[3] = 0xFC;
    RtlCopyMemory(&d[5], child == 1 ? coverName : name, sizeof(name));
    e[90 + 3] = 0x10;
    e[108 + 3] = 0x10;
    for (i = 0; i < 127; ++i) sum += e[i];
    e[127] = (UCHAR)(256 - (sum & 0xFF));
}

static NTSTATUS q2q_disp_device_descriptor(ULONG child, PDXGK_DEVICE_DESCRIPTOR descriptor)
{
    UCHAR edid[128];
    ULONG count;
    if (!Q2qDispOn || !descriptor) return STATUS_NOT_SUPPORTED;
    if (child == 3 && Q2qAvsChildOn) { /* h4r6e11cam: VIDEO\QCOM_AVStream_8350 child PDO */
        PDXGK_GENERIC_DESCRIPTOR gd;
        if (descriptor->DescriptorOffset != 0 || descriptor->DescriptorLength < sizeof(DXGK_GENERIC_DESCRIPTOR))
            return STATUS_BUFFER_TOO_SMALL;
        gd = (PDXGK_GENERIC_DESCRIPTOR)descriptor->DescriptorBuffer;
        RtlZeroMemory(gd, sizeof(*gd));
        RtlCopyMemory(gd->HardwareId, L"QCOM_AVStream_8350\0", sizeof(L"QCOM_AVStream_8350\0"));
        RtlCopyMemory(gd->InstanceId, L"VEN_QCOM&DEV__AVSTREAM", sizeof(L"VEN_QCOM&DEV__AVSTREAM"));
        RtlCopyMemory(gd->CompatibleId, L"QCOM_AVSTREAM\0", sizeof(L"QCOM_AVSTREAM\0"));
        RtlCopyMemory(gd->DeviceText, L"Qualcomm Camera AVStream Mini Driver", sizeof(L"Qualcomm Camera AVStream Mini Driver"));
        return STATUS_SUCCESS;
    }
    if (child == 2 && Q2qExtOn) { /* h4: the sink's own EDID block 0, only while child 2 is connected */
        if (Q2qHpdOff[2] || !Q2qExtEdidOk || descriptor->DescriptorOffset >= Q2qExtEdidLen) return STATUS_MONITOR_NO_MORE_DESCRIPTOR_DATA;
        count = Q2qExtEdidLen - descriptor->DescriptorOffset; /* h4r6e3: 128 or 256 */
        if (count > descriptor->DescriptorLength) count = descriptor->DescriptorLength;
        RtlCopyMemory(descriptor->DescriptorBuffer, Q2qExtEdid + descriptor->DescriptorOffset, count);
        q2q_ext_event("h4_ext_descriptor_offset_count", STATUS_SUCCESS, ((ULONGLONG)descriptor->DescriptorOffset << 32) | count);
        return STATUS_SUCCESS;
    }
    if ((child != 0 && !(child == 1 && Q2qCovOn)) || descriptor->DescriptorOffset >= sizeof(edid))
        return STATUS_MONITOR_NO_MORE_DESCRIPTOR_DATA;
    q2q_disp_edid(edid, child);
    count = sizeof(edid) - descriptor->DescriptorOffset;
    if (count > descriptor->DescriptorLength) count = descriptor->DescriptorLength;
    RtlCopyMemory(descriptor->DescriptorBuffer, edid + descriptor->DescriptorOffset, count);
    q2q_disp_event(5, "wddm16_query_device_descriptor", STATUS_SUCCESS,
        ((ULONGLONG)descriptor->DescriptorOffset << 32) | count);
    return STATUS_SUCCESS;
}

/* ---- VidPN ---- */

static VOID q2q_disp_signal(D3DKMDT_VIDEO_SIGNAL_INFO *signal, ULONG refresh, ULONG target)
{
    ULONG htotal = q2q_disp_w(target) + Q2Q_DISP_HBLANK, vtotal = q2q_disp_h(target) + Q2Q_DISP_VBLANK;
    signal->VideoStandard = D3DKMDT_VSS_OTHER;
    signal->TotalSize.cx = htotal;
    signal->TotalSize.cy = vtotal;
    signal->ActiveSize.cx = q2q_disp_w(target);
    signal->ActiveSize.cy = q2q_disp_h(target);
    signal->VSyncFreq.Numerator = refresh;
    signal->VSyncFreq.Denominator = 1;
    signal->HSyncFreq.Numerator = vtotal * refresh;
    signal->HSyncFreq.Denominator = 1;
    signal->PixelRate = (SIZE_T)htotal * vtotal * refresh;
    signal->ScanLineOrdering = D3DDDI_VSSLO_PROGRESSIVE;
}

static NTSTATUS q2q_disp_add_source_mode(const DXGK_VIDPNSOURCEMODESET_INTERFACE *interface,
    D3DKMDT_HVIDPNSOURCEMODESET set, ULONG source)
{
    /* wddm87: X8R8G8B8 (bring-up) and A8R8G8B8 (the only format of the KMDOD reference; GDI's mode list);
     * wddm119: + A8B8G8R8 = DXGI R8G8B8A8_UNORM, whose mode list was empty (Unity Screen.resolutions -> 1x1) */
    static const D3DDDIFORMAT formats[3] = { D3DDDIFMT_X8R8G8B8, D3DDDIFMT_A8R8G8B8, D3DDDIFMT_A8B8G8R8 };
    /* wddm122: centered smaller sizes for the inner panel (CPU copy with an offset, q2q_disp_copy_rect) */
    static const USHORT listed[11][2] = { { 0, 0 }, { 1920, 1080 }, { 1600, 900 }, { 1366, 768 }, { 1280, 720 },
        { 1680, 1050 }, { 1440, 900 }, { 1280, 800 }, { 1600, 1200 }, { 1280, 1024 }, { 1024, 768 } };
    ULONG i, s;
    for (s = 0; s < 11; ++s)
    for (i = 0; i < 3; ++i) {
        D3DKMDT_VIDPN_SOURCE_MODE *mode = NULL;
        ULONG w = s ? listed[s][0] : q2q_disp_w(source), h = s ? listed[s][1] : q2q_disp_h(source);
        NTSTATUS status;
        if (s && (source != 0 || w >= q2q_disp_w(source) || h >= q2q_disp_h(source))) break;
        status = interface->pfnCreateNewModeInfo(set, &mode);
        if (!NT_SUCCESS(status)) return status;
        mode->Type = D3DKMDT_RMT_GRAPHICS;
        mode->Format.Graphics.PrimSurfSize.cx = w;
        mode->Format.Graphics.PrimSurfSize.cy = h;
        mode->Format.Graphics.VisibleRegionSize = mode->Format.Graphics.PrimSurfSize;
        mode->Format.Graphics.Stride = w * 4;
        mode->Format.Graphics.PixelFormat = formats[i];
        mode->Format.Graphics.ColorBasis = D3DKMDT_CB_SCRGB;
        mode->Format.Graphics.PixelValueAccessMode = D3DKMDT_PVAM_DIRECT;
        status = interface->pfnAddMode(set, mode);
        if (!NT_SUCCESS(status)) {
            interface->pfnReleaseModeInfo(set, mode);
            if (status != STATUS_GRAPHICS_MODE_ALREADY_IN_MODESET) return status;
        }
    }
    return STATUS_SUCCESS;
}

static NTSTATUS q2q_disp_add_target_mode(const DXGK_VIDPNTARGETMODESET_INTERFACE *interface,
    D3DKMDT_HVIDPNTARGETMODESET set, ULONG target)
{
    static const ULONG rates[2] = { Q2Q_DISP_REFRESH, Q2Q_DISP_REFRESH_ALT }; /* wddm64 */
    ULONG i;
    for (i = 0; i < ((target & 0x100U) ? 1U : 2U); ++i) { /* h4 rev 5: 0x100 = clone to the external, target 0 at 60 Hz only */
        D3DKMDT_VIDPN_TARGET_MODE *mode = NULL;
        NTSTATUS status = interface->pfnCreateNewModeInfo(set, &mode);
        if (!NT_SUCCESS(status)) return status;
        q2q_disp_signal(&mode->VideoSignalInfo, (target & 0x100U) ? 60U : rates[i], target & 0xffU);
        mode->Preference = i ? D3DKMDT_MP_NOTPREFERRED : D3DKMDT_MP_PREFERRED;
        status = interface->pfnAddMode(set, mode);
        if (!NT_SUCCESS(status)) {
            interface->pfnReleaseModeInfo(set, mode);
            if (status != STATUS_GRAPHICS_MODE_ALREADY_IN_MODESET) return status;
        }
    }
    return STATUS_SUCCESS;
}

/* ---- h4: source / target 2 modes. 0 = 1920x1080@60 (the sink's EDID DTD, 148.5 MHz, 2200 x 1125), 1 = 640x480@60 (25.2 MHz, 800 x 525) ---- */
static VOID q2q_ext_signal(D3DKMDT_VIDEO_SIGNAL_INFO *signal, const Q2Q_EXT_MODE *e) /* h4r6e2: one table entry, exact rates */
{
    ULONG g = q2q_ext_gcd(e->Khz * 1000U, e->Ht * e->Vt), gh = q2q_ext_gcd(e->Khz * 1000U, e->Ht);
    signal->VideoStandard = D3DKMDT_VSS_OTHER;
    signal->TotalSize.cx = e->Ht;
    signal->TotalSize.cy = e->Vt;
    signal->ActiveSize.cx = e->M.Width;
    signal->ActiveSize.cy = e->M.Height;
    signal->VSyncFreq.Numerator = e->Khz * 1000U / g;   /* = the DescribeAllocation rate of the committed source-2 primary */
    signal->VSyncFreq.Denominator = e->Ht * e->Vt / g;
    signal->HSyncFreq.Numerator = e->Khz * 1000U / gh;
    signal->HSyncFreq.Denominator = e->Ht / gh;
    signal->PixelRate = (SIZE_T)e->Khz * 1000U;
    signal->ScanLineOrdering = D3DDDI_VSSLO_PROGRESSIVE;
}

/* The size pinned on the other side of path 2 in this VidPN (0 x 0 = none), so that source and target sizes match (identity only). */
static VOID q2q_ext_pinned(const DXGK_VIDPN_INTERFACE *vidpn, D3DKMDT_HVIDPN h, BOOLEAN target, ULONG source, ULONG *w, ULONG *hh) /* h4 rev 5: source id */
{
    *w = *hh = 0;
    if (target) {
        D3DKMDT_HVIDPNTARGETMODESET set = 0;
        const DXGK_VIDPNTARGETMODESET_INTERFACE *i = NULL;
        const D3DKMDT_VIDPN_TARGET_MODE *m = NULL;
        if (!NT_SUCCESS(vidpn->pfnAcquireTargetModeSet(h, 2, &set, &i))) return;
        if (NT_SUCCESS(i->pfnAcquirePinnedModeInfo(set, &m)) && m) {
            *w = (ULONG)m->VideoSignalInfo.ActiveSize.cx; *hh = (ULONG)m->VideoSignalInfo.ActiveSize.cy;
            i->pfnReleaseModeInfo(set, m);
        }
        vidpn->pfnReleaseTargetModeSet(h, set);
    } else {
        D3DKMDT_HVIDPNSOURCEMODESET set = 0;
        const DXGK_VIDPNSOURCEMODESET_INTERFACE *i = NULL;
        const D3DKMDT_VIDPN_SOURCE_MODE *m = NULL;
        if (!NT_SUCCESS(vidpn->pfnAcquireSourceModeSet(h, source, &set, &i))) return;
        if (NT_SUCCESS(i->pfnAcquirePinnedModeInfo(set, &m)) && m) {
            *w = (ULONG)m->Format.Graphics.PrimSurfSize.cx; *hh = (ULONG)m->Format.Graphics.PrimSurfSize.cy;
            i->pfnReleaseModeInfo(set, m);
        }
        vidpn->pfnReleaseSourceModeSet(h, set);
    }
}

static NTSTATUS q2q_ext_add_source_modes(const DXGK_VIDPN_INTERFACE *vidpn, D3DKMDT_HVIDPN h,
    const DXGK_VIDPNSOURCEMODESET_INTERFACE *interface, D3DKMDT_HVIDPNSOURCEMODESET set) /* h4r6e11: 1:1 DMA0 geometry */
{
    static const D3DDDIFORMAT formats[3] = { D3DDDIFMT_X8R8G8B8, D3DDDIFMT_A8R8G8B8, D3DDDIFMT_A8B8G8R8 };
    Q2Q_EXT_MODE t[Q2Q_EXT_MODES_MAX];
    ULONG i, f, pw, ph, n = q2q_ext_tab(t), j, seen; /* h4r6e2 */
    q2q_ext_pinned(vidpn, h, TRUE, 2, &pw, &ph);
    for (i = 0; i < n; ++i) {
        for (seen = 0, j = 0; j < i; ++j) if (t[j].M.Width == t[i].M.Width && t[j].M.Height == t[i].M.Height) seen = 1;
        if (seen) continue; /* h4r6e2: one source mode per size */
        if (pw && (pw != t[i].M.Width || ph != t[i].M.Height)) continue;
        for (f = 0; f < 3; ++f) {
            D3DKMDT_VIDPN_SOURCE_MODE *mode = NULL;
            NTSTATUS status = interface->pfnCreateNewModeInfo(set, &mode);
            if (!NT_SUCCESS(status)) return status;
            mode->Type = D3DKMDT_RMT_GRAPHICS;
            mode->Format.Graphics.PrimSurfSize.cx = t[i].M.Width;
            mode->Format.Graphics.PrimSurfSize.cy = t[i].M.Height;
            mode->Format.Graphics.VisibleRegionSize = mode->Format.Graphics.PrimSurfSize;
            mode->Format.Graphics.Stride = t[i].M.Width * 4U;
            mode->Format.Graphics.PixelFormat = formats[f];
            mode->Format.Graphics.ColorBasis = D3DKMDT_CB_SCRGB;
            mode->Format.Graphics.PixelValueAccessMode = D3DKMDT_PVAM_DIRECT;
            status = interface->pfnAddMode(set, mode);
            if (!NT_SUCCESS(status)) {
                interface->pfnReleaseModeInfo(set, mode);
                if (status != STATUS_GRAPHICS_MODE_ALREADY_IN_MODESET) return status;
            }
        }
    }
    return STATUS_SUCCESS;
}

static NTSTATUS q2q_ext_add_target_modes(const DXGK_VIDPN_INTERFACE *vidpn, D3DKMDT_HVIDPN h,
    const DXGK_VIDPNTARGETMODESET_INTERFACE *interface, D3DKMDT_HVIDPNTARGETMODESET set, ULONG source) /* h4r6e11: 1:1 DMA0 geometry, 0x100 = clone */
{
    Q2Q_EXT_MODE t[Q2Q_EXT_MODES_MAX];
    ULONG i, pw, ph, n = q2q_ext_tab(t); /* h4r6e2 */
    BOOLEAN prefSet = FALSE; /* h4r6e10: first matching mode of (pw, ph) preferred */
    q2q_ext_pinned(vidpn, h, FALSE, source & 0xffU, &pw, &ph);
    for (i = 0; i < n; ++i) {
        D3DKMDT_VIDPN_TARGET_MODE *mode = NULL;
        NTSTATUS status;
        if (pw && (pw != t[i].M.Width || ph != t[i].M.Height)) continue;
        if ((source & 0x100U) && q2q_ext_hz100(&t[i]) != 6000U) continue; /* h4r6e11: 60 Hz clamp applies to clone only, not standalone 0->2 */
        status = interface->pfnCreateNewModeInfo(set, &mode);
        if (!NT_SUCCESS(status)) return status;
        q2q_ext_signal(&mode->VideoSignalInfo, &t[i]);
        if (!prefSet && (!pw || (t[i].M.Width == pw && t[i].M.Height == ph))) { mode->Preference = D3DKMDT_MP_PREFERRED; prefSet = TRUE; }
        else mode->Preference = D3DKMDT_MP_NOTPREFERRED;
        status = interface->pfnAddMode(set, mode);
        if (!NT_SUCCESS(status)) {
            interface->pfnReleaseModeInfo(set, mode);
            if (status != STATUS_GRAPHICS_MODE_ALREADY_IN_MODESET) return status;
        }
    }
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY q2q_disp_recommend_monitor_modes(IN_CONST_HANDLE adapter,
    IN_CONST_PDXGKARG_RECOMMENDMONITORMODES_CONST arguments)
{
    static const ULONG rates[2] = { Q2Q_DISP_REFRESH, Q2Q_DISP_REFRESH_ALT }; /* wddm64 */
    D3DKMDT_MONITOR_SOURCE_MODE *mode = NULL;
    NTSTATUS status = STATUS_SUCCESS;
    ULONG i;
    Q2Q_EXT_MODE t[Q2Q_EXT_MODES_MAX];
    ULONG n = (arguments->VideoPresentTargetId == 2 && Q2qExtOn) ? q2q_ext_tab(t) : 2U; /* h4r6e2: the external table */
    UNREFERENCED_PARAMETER(adapter);
    for (i = 0; i < n && NT_SUCCESS(status); ++i) {
    mode = NULL;
    status = arguments->pMonitorSourceModeSetInterface->pfnCreateNewModeInfo(arguments->hMonitorSourceModeSet, &mode);
    if (NT_SUCCESS(status)) {
        if (arguments->VideoPresentTargetId == 2 && Q2qExtOn) q2q_ext_signal(&mode->VideoSignalInfo, &t[i]); /* h4r6e2 */
        else q2q_disp_signal(&mode->VideoSignalInfo, rates[i], arguments->VideoPresentTargetId);
        mode->Origin = D3DKMDT_MCO_DRIVER;
        mode->Preference = i ? D3DKMDT_MP_NOTPREFERRED : D3DKMDT_MP_PREFERRED;
        mode->ColorBasis = D3DKMDT_CB_SRGB;
        mode->ColorCoeffDynamicRanges.FirstChannel = 8;
        mode->ColorCoeffDynamicRanges.SecondChannel = 8;
        mode->ColorCoeffDynamicRanges.ThirdChannel = 8;
        mode->ColorCoeffDynamicRanges.FourthChannel = 8;
        status = arguments->pMonitorSourceModeSetInterface->pfnAddMode(arguments->hMonitorSourceModeSet, mode);
        if (!NT_SUCCESS(status)) {
            arguments->pMonitorSourceModeSetInterface->pfnReleaseModeInfo(arguments->hMonitorSourceModeSet, mode);
            if (status == STATUS_GRAPHICS_MODE_ALREADY_IN_MODESET) status = STATUS_SUCCESS;
        }
    }
    }
    q2q_disp_event(6, "wddm16_recommend_monitor_modes", status, arguments->VideoPresentTargetId);
    if (arguments->VideoPresentTargetId == 2 && Q2qExtOn && InterlockedIncrement(&Q2qExtMonModeRows) <= 16) /* h4 rev 4 */
        q2q_wddm_event("h4_ext_recommend_monitor_modes_added", status, i);
    return status;
}

static NTSTATUS APIENTRY q2q_disp_enum_cofunc_modality(IN_CONST_HANDLE adapter,
    IN_CONST_PDXGKARG_ENUMVIDPNCOFUNCMODALITY_CONST arguments)
{
    const DXGK_VIDPN_INTERFACE *vidpn = NULL;
    const DXGK_VIDPNTOPOLOGY_INTERFACE *topologyInterface = NULL;
    D3DKMDT_HVIDPNTOPOLOGY topology = 0;
    const D3DKMDT_VIDPN_PRESENT_PATH *path = NULL, *next = NULL;
    NTSTATUS status;
    ULONGLONG plist = 0; /* h4 rev 3: byte n = source << 4 | target of path n */
    ULONG npaths = 0, step = 0, curPath = 0xffU; /* h4 rev 4: the step that failed and its path */
    BOOLEAN clone = FALSE; /* h4 rev 5: the topology holds 0->2 */
    BOOLEAN etrace = FALSE, et2 = FALSE; /* h4 rev 6 */
    ULONG en = 0;
    ULONGLONG elist = 0;
    UNREFERENCED_PARAMETER(adapter);
    status = Q2qWddmDxgk.DxgkCbQueryVidPnInterface(arguments->hConstrainingVidPn, DXGK_VIDPN_INTERFACE_VERSION_V1, &vidpn);
    if (NT_SUCCESS(status)) status = vidpn->pfnGetTopology(arguments->hConstrainingVidPn, &topology, &topologyInterface);
    if (NT_SUCCESS(status) && Q2qExtOn == 2) clone = q2q_ext_topology_clone(topologyInterface, topology); /* h4 rev 5 */
    if (NT_SUCCESS(status) && Q2qExtOn == 2) { /* h4 rev 6: entry of every call whose topology includes target 2 */
        elist = q2q_ext_topology_list(topologyInterface, topology, &en, &et2);
        if (et2 && InterlockedIncrement(&Q2qExtCofTrace) <= 64) {
            ULONG pid = arguments->EnumPivotType == D3DKMDT_EPT_VIDPNSOURCE ? arguments->EnumPivot.VidPnSourceId :
                arguments->EnumPivotType == D3DKMDT_EPT_VIDPNTARGET ? arguments->EnumPivot.VidPnTargetId :
                (arguments->EnumPivotType == D3DKMDT_EPT_SCALING || arguments->EnumPivotType == D3DKMDT_EPT_ROTATION) ?
                ((arguments->EnumPivot.VidPnSourceId & 0xffffU) << 16) | (arguments->EnumPivot.VidPnTargetId & 0xffffU) : 0xffffffffU;
            etrace = TRUE;
            q2q_wddm_event("h4_ext_cofunc_enter_pivot_n_paths", (NTSTATUS)pid, ((ULONGLONG)((ULONG)arguments->EnumPivotType & 0xfU) << 60) |
                ((ULONGLONG)(en & 0xfU) << 56) | (elist & 0xffffffffffffffULL));
        }
    }
    if (NT_SUCCESS(status)) {
        status = topologyInterface->pfnAcquireFirstPathInfo(topology, &path);
        if (status == STATUS_GRAPHICS_DATASET_IS_EMPTY) {
            path = NULL;
            status = STATUS_SUCCESS;
        }
    }
    while (NT_SUCCESS(status) && path) {
        D3DKMDT_HVIDPNSOURCEMODESET sourceSet = 0;
        D3DKMDT_HVIDPNTARGETMODESET targetSet = 0;
        const DXGK_VIDPNSOURCEMODESET_INTERFACE *sourceInterface = NULL;
        const DXGK_VIDPNTARGETMODESET_INTERFACE *targetInterface = NULL;
        const D3DKMDT_VIDPN_SOURCE_MODE *sourcePinned = NULL;
        const D3DKMDT_VIDPN_TARGET_MODE *targetPinned = NULL;
        D3DKMDT_VIDPN_PRESENT_PATH local;
        BOOLEAN modified = FALSE;
        if (npaths < 7) plist |= (ULONGLONG)(((path->VidPnSourceId & 0xfU) << 4) | (path->VidPnTargetId & 0xfU)) << (8 * npaths); /* h4 rev 3 */
        ++npaths;
        curPath = ((path->VidPnSourceId & 0xfU) << 4) | (path->VidPnTargetId & 0xfU); /* h4 rev 4 */
        if (!(arguments->EnumPivotType == D3DKMDT_EPT_VIDPNSOURCE &&
              arguments->EnumPivot.VidPnSourceId == path->VidPnSourceId)) {
            step = 1; /* h4 rev 4 */
            status = vidpn->pfnAcquireSourceModeSet(arguments->hConstrainingVidPn, path->VidPnSourceId,
                &sourceSet, &sourceInterface);
            if (!NT_SUCCESS(status)) break;
            step = 2; /* h4 rev 4 */
            status = sourceInterface->pfnAcquirePinnedModeInfo(sourceSet, &sourcePinned);
            if (NT_SUCCESS(status) && !sourcePinned) {
                vidpn->pfnReleaseSourceModeSet(arguments->hConstrainingVidPn, sourceSet);
                sourceSet = 0;
                step = 3; /* h4 rev 4 */
                status = vidpn->pfnCreateNewSourceModeSet(arguments->hConstrainingVidPn, path->VidPnSourceId,
                    &sourceSet, &sourceInterface);
                if (NT_SUCCESS(status)) step = 4; /* h4 rev 4 */
                if (NT_SUCCESS(status)) status = (path->VidPnTargetId == 2 || (path->VidPnSourceId == 0 && clone)) && Q2qExtOn ? /* h4r6e11: match by target id */
                    q2q_ext_add_source_modes(vidpn, arguments->hConstrainingVidPn, sourceInterface, sourceSet) :
                    q2q_disp_add_source_mode(sourceInterface, sourceSet, path->VidPnTargetId);
                if (NT_SUCCESS(status)) {
                    step = 5; /* h4 rev 4 */
                    status = vidpn->pfnAssignSourceModeSet(arguments->hConstrainingVidPn, path->VidPnSourceId, sourceSet);
                    if (NT_SUCCESS(status)) sourceSet = 0;
                }
            } else if (sourcePinned) sourceInterface->pfnReleaseModeInfo(sourceSet, sourcePinned);
            if (sourceSet) vidpn->pfnReleaseSourceModeSet(arguments->hConstrainingVidPn, sourceSet);
            if (!NT_SUCCESS(status)) break;
        }
        if (!(arguments->EnumPivotType == D3DKMDT_EPT_VIDPNTARGET &&
              arguments->EnumPivot.VidPnTargetId == path->VidPnTargetId)) {
            step = 6; /* h4 rev 4 */
            status = vidpn->pfnAcquireTargetModeSet(arguments->hConstrainingVidPn, path->VidPnTargetId,
                &targetSet, &targetInterface);
            if (!NT_SUCCESS(status)) break;
            step = 7; /* h4 rev 4 */
            status = targetInterface->pfnAcquirePinnedModeInfo(targetSet, &targetPinned);
            if (NT_SUCCESS(status) && !targetPinned) {
                vidpn->pfnReleaseTargetModeSet(arguments->hConstrainingVidPn, targetSet);
                targetSet = 0;
                step = 8; /* h4 rev 4 */
                status = vidpn->pfnCreateNewTargetModeSet(arguments->hConstrainingVidPn, path->VidPnTargetId,
                    &targetSet, &targetInterface);
                if (NT_SUCCESS(status)) step = 9; /* h4 rev 4 */
                if (NT_SUCCESS(status)) status = path->VidPnTargetId == 2 && Q2qExtOn ? /* h4r6e11: 0x100 marks clone only */
                    q2q_ext_add_target_modes(vidpn, arguments->hConstrainingVidPn, targetInterface, targetSet, path->VidPnSourceId | (clone ? 0x100U : 0U)) :
                    q2q_disp_add_target_mode(targetInterface, targetSet, path->VidPnTargetId | (clone && path->VidPnTargetId == 0 ? 0x100U : 0U)); /* h4 rev 5 */
                if (NT_SUCCESS(status)) {
                    step = 10; /* h4 rev 4 */
                    status = vidpn->pfnAssignTargetModeSet(arguments->hConstrainingVidPn, path->VidPnTargetId, targetSet);
                    if (NT_SUCCESS(status)) targetSet = 0;
                }
            } else if (targetPinned) {
                if (path->VidPnTargetId == 2 && Q2qExtOn) { /* h4r6e3; h4r6e5: counted, published, a row per change of value (2000 per plug) */
                    ULONG pvn = targetPinned->VideoSignalInfo.VSyncFreq.Numerator, pvd = targetPinned->VideoSignalInfo.VSyncFreq.Denominator;
                    ULONGLONG row = ((ULONGLONG)pvn << 32) | ((ULONGLONG)(pvd & 0xffffffU) << 8) | (ULONGLONG)((targetPinned->VideoSignalInfo.PixelRate / 1000000U) & 0xffU);
                    InterlockedIncrement(&Q2qE5Pin22N);
                    InterlockedExchange(&Q2qE5Pin22Hz, pvd ? (LONG)(((ULONGLONG)pvn * 100ULL + pvd / 2) / pvd) : 0);
                    InterlockedExchange(&Q2qE5TPin22, q2q_e5_ms());
                    if (row != Q2qE5LastPin && InterlockedIncrement(&Q2qE5PinRows) <= 2000) {
                        Q2qE5LastPin = row;
                        q2q_wddm_event("h4e3_cofunc_target2_pinned_vnum_vden_mhz", STATUS_SUCCESS, row);
                    }
                }
                targetInterface->pfnReleaseModeInfo(targetSet, targetPinned);
            }
            if (targetSet) vidpn->pfnReleaseTargetModeSet(arguments->hConstrainingVidPn, targetSet);
            if (!NT_SUCCESS(status)) break;
        }
        local = *path;
        if (!(arguments->EnumPivotType == D3DKMDT_EPT_SCALING &&
              arguments->EnumPivot.VidPnSourceId == path->VidPnSourceId &&
              arguments->EnumPivot.VidPnTargetId == path->VidPnTargetId) &&
                path->ContentTransformation.Scaling == D3DKMDT_VPPS_UNPINNED) {
            RtlZeroMemory(&local.ContentTransformation.ScalingSupport, sizeof(local.ContentTransformation.ScalingSupport));
            local.ContentTransformation.ScalingSupport.Identity = 1;
            if (path->VidPnTargetId == 0 && !clone) local.ContentTransformation.ScalingSupport.Centered = 1; /* wddm122; h4r6e11: any source -> target 0 (not clone) */
            if (path->VidPnTargetId == 2 && Q2qExtOn && !(Q2qE6Off & 16)) { /* h4r6e8: what Windows' CCD database pins (aspect-ratio-centred-max) */
                local.ContentTransformation.ScalingSupport.Centered = 1;
                local.ContentTransformation.ScalingSupport.Stretched = 1;
                local.ContentTransformation.ScalingSupport.AspectRatioCenteredMax = 1;
            }
            modified = TRUE;
        }
        if (!(arguments->EnumPivotType == D3DKMDT_EPT_ROTATION &&
              arguments->EnumPivot.VidPnSourceId == path->VidPnSourceId &&
              arguments->EnumPivot.VidPnTargetId == path->VidPnTargetId) &&
                path->ContentTransformation.Rotation == D3DKMDT_VPPR_UNPINNED) {
            RtlZeroMemory(&local.ContentTransformation.RotationSupport, sizeof(local.ContentTransformation.RotationSupport));
            local.ContentTransformation.RotationSupport.Identity = 1;
            local.ContentTransformation.RotationSupport.Offset0 = 1;
            modified = TRUE;
        }
        if (modified) {
            step = 11; /* h4 rev 4 */
            status = topologyInterface->pfnUpdatePathSupportInfo(topology, &local);
            if (!NT_SUCCESS(status)) break;
        }
        step = 12; /* h4 rev 4 */
        status = topologyInterface->pfnAcquireNextPathInfo(topology, path, &next);
        topologyInterface->pfnReleasePathInfo(topology, path);
        path = NULL;
        if (status == STATUS_GRAPHICS_NO_MORE_ELEMENTS_IN_DATASET) {
            status = STATUS_SUCCESS;
            break;
        }
        if (!NT_SUCCESS(status)) break;
        path = next;
    }
    if (path) topologyInterface->pfnReleasePathInfo(topology, path);
    q2q_disp_event(NT_SUCCESS(status) ? 7 : 8, "wddm16_enum_vidpn_cofunc_modality", status, (ULONG)arguments->EnumPivotType);
    if (etrace) q2q_wddm_event("h4_ext_cofunc_exit_step_n", status, ((ULONGLONG)step << 32) | npaths); /* h4 rev 6 */
    if (Q2qExtOn) { /* h4 rev 3: every failure, and every new path list that succeeded (pivot type in bits 63:60, count in 59:56) */
        ULONGLONG v = ((ULONGLONG)((ULONG)arguments->EnumPivotType & 0xfU) << 60) | ((ULONGLONG)(npaths & 0xfU) << 56) | (plist & 0xffffffffffffffULL);
        if (!NT_SUCCESS(status)) {
            if (InterlockedIncrement(&Q2qExtRefCof) <= 400 /* h4r6e5: 64 -> 400 */) { /* h4 rev 4: + the step, the failing path and the pins of source / target 2 */
                ULONG sw = 0, sh = 0, tw = 0, th = 0;
                q2q_wddm_event("h4_ext_cofunc_failed_pivot_n_paths", status, v);
                q2q_wddm_event("h4_ext_cofunc_fail_step_path", status, ((ULONGLONG)step << 32) | curPath);
                if (vidpn) {
                    q2q_ext_pinned(vidpn, arguments->hConstrainingVidPn, FALSE, (curPath >> 4) & 0xfU, &sw, &sh); /* h4 rev 5: the failing path's source */
                    q2q_ext_pinned(vidpn, arguments->hConstrainingVidPn, TRUE, 2, &tw, &th);
                }
                q2q_wddm_event("h4_ext_cofunc_fail_pinned_src_tgt", status,
                    ((ULONGLONG)(sw & 0xffffU) << 48) | ((ULONGLONG)(sh & 0xffffU) << 32) | ((tw & 0xffffU) << 16) | (th & 0xffffU));
            }
        } else if ((v & 0x0fffffffffffffffULL) != Q2qExtLastCofOk && InterlockedIncrement(&Q2qExtOkCof) <= 400 /* h4r6e5: 64 -> 400 */) {
            Q2qExtLastCofOk = v & 0x0fffffffffffffffULL;
            q2q_wddm_event("h4_ext_cofunc_ok_pivot_n_paths", STATUS_SUCCESS, v);
        }
    }
    return status;
}

/* wddm115 panel power (scripts/q2q_wddm_panel_power.py): a panel is off while any reason is set for its target
 * (1 = its monitor child is not in D0 by set_power_state, 2 = CommitVidPn left its source without a path). The change is
 * a MIPI DCS short write without parameter (0x05): 0x28 display off / 0x29 display on, over DSI0 (inner) or DSI1 (cover),
 * only when that DSI controller is enabled, serialised with the brightness calls (Q2qBrLock), PASSIVE_LEVEL only. */
static volatile LONG Q2qPanelWantOff[2]; /* wddm133: Q2qPanelIsOff[2] is declared in q2q_wddm_brightness3.inc */

/* wddm118: WRDISBV 0 with the panel's brightness command set (inner S6E3XA2 over DSI0, cover S6E3FAB over DSI1), as
 * q2q_br_set_level / q2q_br_set_cover send it, the value 0 (black) instead of the >= 1 % clamp. Caller holds Q2qBrLock and
 * has mapped Q2qDsiCmdRegs for that target with DSI_CTRL enabled. Returns the number of commands acknowledged. */
static ULONG q2q_panel_black(ULONG target)
{
    ULONG sent = 0;
    static const UCHAR z51[] = { 0x51, 0x00, 0x00 };
    if (!target) {
        static const UCHAR c00[] = { 0xf0, 0x5a, 0x5a };
        static const UCHAR c01[] = { 0xb0, 0x00, 0x0d, 0x66 };
        static const UCHAR c02[] = { 0x66, 0x60 };
        static const UCHAR c03[] = { 0x53, 0x28 };
        static const UCHAR c04[] = { 0xb0, 0x00, 0x09, 0xb1 };
        static const UCHAR c05[] = { 0xb1, 0x19 };
        static const UCHAR c06[] = { 0xb0, 0x00, 0x0e, 0x66 };
        static const UCHAR c07[] = { 0x66, 0x18 };
        static const UCHAR c09[] = { 0xf0, 0xa5, 0xa5 };
        if (q2q_dsi_write(c00, sizeof(c00))) ++sent;
        if (sent == 1 && q2q_dsi_write(c01, sizeof(c01))) ++sent;
        if (sent == 2 && q2q_dsi_write(c02, sizeof(c02))) ++sent;
        if (sent == 3 && q2q_dsi_write(c03, sizeof(c03))) ++sent;
        if (sent == 4 && q2q_dsi_write(c04, sizeof(c04))) ++sent;
        if (sent == 5 && q2q_dsi_write(c05, sizeof(c05))) ++sent;
        if (sent == 6 && q2q_dsi_write(c06, sizeof(c06))) ++sent;
        if (sent == 7 && q2q_dsi_write(c07, sizeof(c07))) ++sent;
        if (sent == 8 && q2q_dsi_write(z51, sizeof(z51))) ++sent;
        q2q_dsi_write(c09, sizeof(c09));
    } else {
        static const UCHAR k00[] = { 0xf0, 0x5a, 0x5a };
        static const UCHAR k01[] = { 0x53, 0x28 };
        static const UCHAR k02[] = { 0xb0, 0x05, 0xc6 };
        static const UCHAR k03[] = { 0xc6, 0x16, 0x00 };
        static const UCHAR k04[] = { 0xb0, 0x0b, 0x92 };
        static const UCHAR k05[] = { 0x92, 0x6f };
        static const UCHAR k06[] = { 0xb0, 0x2d, 0xc6 };
        static const UCHAR k07[] = { 0xc6, 0x19 };
        static const UCHAR k09[] = { 0xf7, 0x0f };
        static const UCHAR k10[] = { 0xf0, 0xa5, 0xa5 };
        if (q2q_dsi_write(k00, sizeof(k00))) ++sent;
        if (sent == 1 && q2q_dsi_write(k01, sizeof(k01))) ++sent;
        if (sent == 2 && q2q_dsi_write(k02, sizeof(k02))) ++sent;
        if (sent == 3 && q2q_dsi_write(k03, sizeof(k03))) ++sent;
        if (sent == 4 && q2q_dsi_write(k04, sizeof(k04))) ++sent;
        if (sent == 5 && q2q_dsi_write(k05, sizeof(k05))) ++sent;
        if (sent == 6 && q2q_dsi_write(k06, sizeof(k06))) ++sent;
        if (sent == 7 && q2q_dsi_write(k07, sizeof(k07))) ++sent;
        if (sent == 8 && q2q_dsi_write(z51, sizeof(z51))) ++sent;
        if (sent == 9 && q2q_dsi_write(k09, sizeof(k09))) ++sent;
        q2q_dsi_write(k10, sizeof(k10));
    }
    return sent;
}

static ULONG q2q_panel_dcs(ULONG target, UCHAR dcs)
{
    PHYSICAL_ADDRESS pa;
    ULONG done = 0;
    pa.QuadPart = target ? 0x0AE96000LL : 0x0AE94000LL;
    Q2qDsiCmdRegs = MmMapIoSpaceEx(pa, 0x400, PAGE_READWRITE | PAGE_NOCACHE);
    if (!Q2qDsiCmdRegs) return 0;
    if (Q2Q_DSI_R(0x004) & 1U) {
        ULONG black = dcs == 0x28 ? q2q_panel_black(target) : 0; /* wddm118: brightness 0 first */
        done = q2q_dsi_send(0x05, dcs, 0, NULL, 0, FALSE);
        q2q_wddm_event("wddm118_panel_black_sent", STATUS_SUCCESS, ((ULONGLONG)target << 32) | black);
    }
    MmUnmapIoSpace(Q2qDsiCmdRegs, 0x400);
    Q2qDsiCmdRegs = NULL;
    if (done && dcs == 0x29) { /* wddm118: the Windows level again */
        if (target) q2q_br_set_cover(Q2qBrLevel);
        else q2q_br_set_level(Q2qBrLevel);
    }
    return done;
}

static VOID q2q_panel_apply(ULONG target)
{
    LONG want;
    ULONG done = 0;
    BOOLEAN off;
    if (target > 1 || KeGetCurrentIrql() != PASSIVE_LEVEL || !Q2qBrInit) return;
    if (target == 1 && !Q2qCovOn) return;
    KeWaitForSingleObject(&Q2qBrLock, Executive, KernelMode, FALSE, NULL);
    want = Q2qPanelWantOff[target];
    off = want != 0;
    if (off != (Q2qPanelIsOff[target] != 0)) {
        done = q2q_panel_dcs(target, off ? 0x28 : 0x29);
        if (done) InterlockedExchange(&Q2qPanelIsOff[target], off ? 1 : 0);
        q2q_wddm_event("wddm115_panel_power", done ? STATUS_SUCCESS : STATUS_UNSUCCESSFUL,
            ((ULONGLONG)(KeQueryInterruptTime() / 10000000ULL) << 48) | ((ULONGLONG)target << 40) |
            ((ULONGLONG)(ULONG)want << 8) | (off ? 0U : 1U)); /* wddm118: uptime s in bits 48+ */
    }
    KeReleaseMutex(&Q2qBrLock, FALSE);
}

/* h4r6e11cam: opt-in Inner OLED UDC Self-Mask controller (Parameters\Q2qUdcMask == 1)
 * Serialised with brightness/panel power via Q2qBrLock at PASSIVE_LEVEL (~128 ms poll from q2q_dcvs_thread). */

static ULONG q2q_udc_read_live_active(VOID)
{
    UNICODE_STRING kp = RTL_CONSTANT_STRING(L"\\Registry\\Machine\\SYSTEM\\CurrentControlSet\\Services\\Q2qA660Pnp\\Live");
    UNICODE_STRING vn = RTL_CONSTANT_STRING(L"UdcMaskActive");
    OBJECT_ATTRIBUTES oa;
    HANDLE h = NULL;
    UCHAR buf[sizeof(KEY_VALUE_PARTIAL_INFORMATION) + sizeof(ULONG)];
    ULONG retLen = 0, val = 0;
    InitializeObjectAttributes(&oa, &kp, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    if (NT_SUCCESS(ZwOpenKey(&h, KEY_QUERY_VALUE, &oa))) {
        if (NT_SUCCESS(ZwQueryValueKey(h, &vn, KeyValuePartialInformation, buf, sizeof(buf), &retLen))) {
            PKEY_VALUE_PARTIAL_INFORMATION info = (PKEY_VALUE_PARTIAL_INFORMATION)buf;
            if (info->Type == REG_DWORD && info->DataLength >= sizeof(ULONG)) {
                RtlCopyMemory(&val, info->Data, sizeof(ULONG));
            }
        }
        ZwClose(h);
    }
    return val;
}

static VOID q2q_udc_publish_live(ULONG applied, ULONG seq)
{
    UNICODE_STRING kp = RTL_CONSTANT_STRING(L"\\Registry\\Machine\\SYSTEM\\CurrentControlSet\\Services\\Q2qA660Pnp\\Live");
    UNICODE_STRING v1 = RTL_CONSTANT_STRING(L"UdcMaskApplied");
    UNICODE_STRING v2 = RTL_CONSTANT_STRING(L"UdcMaskSeq");
    OBJECT_ATTRIBUTES oa;
    HANDLE h = NULL;
    ULONG disp = 0;
    InitializeObjectAttributes(&oa, &kp, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    if (NT_SUCCESS(ZwCreateKey(&h, KEY_SET_VALUE, &oa, 0, NULL, REG_OPTION_VOLATILE, &disp))) {
        (VOID)ZwSetValueKey(h, &v1, 0, REG_DWORD, &applied, sizeof(applied));
        (VOID)ZwSetValueKey(h, &v2, 0, REG_DWORD, &seq, sizeof(seq));
        ZwClose(h);
    }
}

static VOID q2q_udc_mask_poll(VOID)
{
    LONG want;
    ULONG sent = 0;
    if (!Q2qUdcMaskOn || !Q2qDispOn || !Q2qBrInit || KeGetCurrentIrql() != PASSIVE_LEVEL) return;
    if (Q2qPanelIsOff[0] != 0 || Q2qFoldState == 1) {
        if (InterlockedExchange(&Q2qUdcMaskApplied, 0) != 0) {
            q2q_udc_publish_live(0U, (ULONG)Q2qUdcMaskSeq);
        }
        return;
    }
    want = q2q_udc_read_live_active() ? 1 : 0;
    if (want == Q2qUdcMaskApplied) return;
    KeWaitForSingleObject(&Q2qBrLock, Executive, KernelMode, FALSE, NULL);
    if (Q2qPanelIsOff[0] == 0 && Q2qFoldState != 1 && want != Q2qUdcMaskApplied) {
        PHYSICAL_ADDRESS pa;
        pa.QuadPart = 0x0AE94000LL;
        Q2qDsiCmdRegs = MmMapIoSpaceEx(pa, 0x400, PAGE_READWRITE | PAGE_NOCACHE);
        if (Q2qDsiCmdRegs) {
            if (Q2Q_DSI_R(0x004) & 1U) {
                static const UCHAR kUnlock[] = { 0xF0, 0x5A, 0x5A };
                UCHAR kMask[5] = { 0x7A, 0x05, 0x00, 0x00, (UCHAR)(want ? 0x00 : 0x02) };
                static const UCHAR kLock[] = { 0xF0, 0xA5, 0xA5 };
                if (q2q_dsi_write(kUnlock, sizeof(kUnlock))) ++sent;
                if (sent == 1 && q2q_dsi_write(kMask, sizeof(kMask))) ++sent;
                if (q2q_dsi_write(kLock, sizeof(kLock)) && sent == 2) ++sent;
            }
            MmUnmapIoSpace(Q2qDsiCmdRegs, 0x400);
            Q2qDsiCmdRegs = NULL;
        }
        if (sent == 3) {
            LONG seq = InterlockedIncrement(&Q2qUdcMaskSeq);
            InterlockedExchange(&Q2qUdcMaskApplied, want);
            q2q_wddm_event("cam_udc_self_mask", STATUS_SUCCESS, ((ULONGLONG)(ULONG)seq << 8) | (ULONG)want);
            q2q_udc_publish_live((ULONG)want, (ULONG)seq);
        }
    }
    KeReleaseMutex(&Q2qBrLock, FALSE);
}

/* h4r6e11cam v2: Qualcomm SCB_DXM_INTERFACE {93042446-D274-44F5-A8CB-2A28263B6A48} for qccamavs8350.sys
 * CCaptureDevice::Start sends IRP_MN_QUERY_INTERFACE (Size=0xC0, Version=0x0103) with +0x68 (KSDEVICE*) and
 * +0x80..+0xA8 (6 callbacks) pre-populated by AVStream; MUST NOT zero query->Interface, only populate KMD
 * header fields +0x00..+0x48 (AdapterLuid=0 -> system-memory MDL path via SMMU VCM; DxMiniportHandle!=NULL). */
static const GUID Q2qAvsDxmGuid = { 0x93042446, 0xd274, 0x44f5, { 0xa8, 0xcb, 0x2a, 0x28, 0x26, 0x3b, 0x6a, 0x48 } };

typedef struct _Q2Q_SCB_DXM_INTERFACE_HDR {
    USHORT Size;                                        /* +0x00 */
    USHORT Version;                                     /* +0x02 */
    ULONG  Reserved04;                                  /* +0x04 */
    PVOID  Context;                                     /* +0x08 */
    PINTERFACE_REFERENCE   InterfaceReference;          /* +0x10 */
    PINTERFACE_DEREFERENCE InterfaceDereference;        /* +0x18 */
    ULONGLONG AdapterLuid;                              /* +0x20 */
    PVOID  DxMiniportHandle;                            /* +0x28 */
    PVOID  Reserved30;                                  /* +0x30 */
    PVOID  Reserved38;                                  /* +0x38 */
    NTSTATUS (*GetStoredHandle)(PVOID, ULONG, PVOID *); /* +0x40 */
    NTSTATUS (*PowerVote)(PVOID, BOOLEAN);              /* +0x48 */
} Q2Q_SCB_DXM_INTERFACE_HDR;

C_ASSERT(sizeof(Q2Q_SCB_DXM_INTERFACE_HDR) == 0x50);
C_ASSERT(FIELD_OFFSET(Q2Q_SCB_DXM_INTERFACE_HDR, PowerVote) == 0x48);

static VOID q2q_avs_if_ref(PVOID ctx) { UNREFERENCED_PARAMETER(ctx); }
static VOID q2q_avs_if_deref(PVOID ctx) { UNREFERENCED_PARAMETER(ctx); }

static NTSTATUS q2q_avs_get_stored_handle(PVOID hDxMiniport, ULONG id, PVOID *ppOut)
{
    UNREFERENCED_PARAMETER(hDxMiniport);
    UNREFERENCED_PARAMETER(id);
    if (ppOut) *ppOut = NULL;
    return STATUS_NOT_SUPPORTED;
}

static NTSTATUS q2q_avs_power_vote(PVOID hDxMiniport, BOOLEAN on)
{
    UNREFERENCED_PARAMETER(hDxMiniport);
    UNREFERENCED_PARAMETER(on);
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY q2q_cam_query_interface(IN_CONST_PVOID adapter, IN_PQUERY_INTERFACE query)
{
    if (Q2qAvsChildOn && query && query->InterfaceType && IsEqualGUID(query->InterfaceType, &Q2qAvsDxmGuid)) {
        Q2Q_SCB_DXM_INTERFACE_HDR *out;
        USHORT ver;
        if (!query->Interface || query->Size < sizeof(Q2Q_SCB_DXM_INTERFACE_HDR)) {
            q2q_wddm_event("cam_scb_dxm_interface_small", STATUS_BUFFER_TOO_SMALL,
                ((ULONGLONG)query->Version << 32) | query->Size);
            return STATUS_BUFFER_TOO_SMALL;
        }
        out = (Q2Q_SCB_DXM_INTERFACE_HDR *)query->Interface;
        ver = (query->Version <= 0x0103U) ? query->Version : 0x0103U;
        out->Size = (query->Size < 0x00C0U) ? query->Size : 0x00C0U;
        out->Version = ver;
        out->Context = (PVOID)(ULONG_PTR)0x51324156ULL;
        out->InterfaceReference = q2q_avs_if_ref;
        out->InterfaceDereference = q2q_avs_if_deref;
        out->AdapterLuid = 0ULL;
        out->DxMiniportHandle = (PVOID)(ULONG_PTR)0x51324156ULL;
        out->GetStoredHandle = q2q_avs_get_stored_handle;
        if ((ver & 0xFFU) >= 2U) {
            out->PowerVote = q2q_avs_power_vote;
        }
        q2q_wddm_event("cam_scb_dxm_interface_given", STATUS_SUCCESS,
            ((ULONGLONG)query->Version << 32) | query->Size);
        return STATUS_SUCCESS;
    }
    return q2q_br_query_interface(adapter, query);
}

/* wddm131: hot-plug style disconnect of a panel that the fold (8) or the cover case (4) turned off. */
static volatile LONG Q2qHpdEvents; /* reasons 4 and 8 come only from the DCVS thread: no lock needed */
static VOID q2q_hpd_indicate(ULONG child, BOOLEAN connected)
{
    DXGK_CHILD_STATUS s;
    NTSTATUS status = STATUS_NOT_SUPPORTED;
    RtlZeroMemory(&s, sizeof(s));
    s.Type = StatusConnection;
    s.ChildUid = child;
    s.HotPlug.Connected = connected;
    InterlockedExchange(&Q2qHpdOff[child], connected ? 0 : 1);
    if (child == 2) q2q_ext_diag_reset(connected); /* h4 rev 4 */
    if (Q2qWddmDxgk.DxgkCbIndicateChildStatus) status = Q2qWddmDxgk.DxgkCbIndicateChildStatus(Q2qWddmDxgk.DeviceHandle, &s);
    if (InterlockedIncrement(&Q2qHpdEvents) <= 256) /* wddm133: was 64 */
        q2q_wddm_event("wddm131_hpd_child_connected", status,
            ((ULONGLONG)(KeQueryInterruptTime() / 10000000ULL) << 32) | (child << 8) | (connected ? 1U : 0U));
}

/* wddm133: make before break. wddm131/132 connected the screen being opened and disconnected the only monitor with a path
 * in the same call; Windows then left the new monitor without a path (user feedback 3: case closed, folded, case opened ->
 * cover black). A disconnect now waits until the other monitor is connected AND has a committed path (panel reason 2
 * clear), or Q2Q_HPD_SWAP_100NS (the old behaviour as the fallback); q2q_hpd_poll (DCVS thread, ~128 ms) re-evaluates
 * while one is pending. Only the DCVS thread calls these. */
#define Q2Q_HPD_SWAP_100NS 40000000LL /* 4 s */
static volatile LONG Q2qHpdPending, Q2qHpdWaitEvents;
static LONGLONG Q2qHpdWaitSince[2];
static VOID q2q_hpd_disconnect_after_other(ULONG child)
{
    ULONG other = child ^ 1U;
    LONGLONG now = (LONGLONG)KeQueryInterruptTime();
    BOOLEAN ready = !Q2qHpdOff[other] && (Q2qPanelWantOff[other] & 2) == 0 && (other == 0 || Q2qCovOn);
    BOOLEAN late;
    if (!Q2qHpdWaitSince[child]) Q2qHpdWaitSince[child] = now ? now : 1;
    late = now - Q2qHpdWaitSince[child] >= Q2Q_HPD_SWAP_100NS;
    if (!ready && !late) {
        InterlockedExchange(&Q2qHpdPending, 1);
        return;
    }
    if (InterlockedIncrement(&Q2qHpdWaitEvents) <= 64)
        q2q_wddm_event("wddm133_hpd_disconnect_child_late_ms", STATUS_SUCCESS,
            ((ULONGLONG)child << 48) | ((ULONGLONG)(late ? 1U : 0U) << 32) | (ULONG)((now - Q2qHpdWaitSince[child]) / 10000));
    Q2qHpdWaitSince[child] = 0;
    q2q_hpd_indicate(child, FALSE);
}

static VOID q2q_hpd_apply(VOID)
{
    BOOLEAN want0, want1;
    if (KeGetCurrentIrql() != PASSIVE_LEVEL || !Q2qDispOn) return;
    InterlockedExchange(&Q2qHpdPending, 0); /* wddm133 */
    want0 = (Q2qPanelWantOff[0] & 8) == 0 || Q2qFoldKeep; /* h4r6cv: Q2qFoldKeep = 1, the inner child stays connected folded */
    want1 = !Q2qCovOn || (Q2qPanelWantOff[1] & 4) == 0;
    if (!want0 && !want1) { /* never zero monitors: keep the one that is connected (the inner if both are) */
        if (!Q2qHpdOff[0]) want0 = TRUE;
        else want1 = TRUE;
    }
    if (!Q2qCovOn) want1 = TRUE; /* no cover child: nothing to report for it */
    if (want0) Q2qHpdWaitSince[0] = 0; /* wddm133: a pending disconnect no longer wanted */
    if (want1) Q2qHpdWaitSince[1] = 0;
    if (want0 && Q2qHpdOff[0]) q2q_hpd_indicate(0, TRUE);   /* connects first */
    if (want1 && Q2qHpdOff[1] && Q2qCovOn) q2q_hpd_indicate(1, TRUE);
    if (!want0 && !Q2qHpdOff[0]) q2q_hpd_disconnect_after_other(0); /* wddm133: after the other has a path */
    if (!want1 && !Q2qHpdOff[1] && Q2qCovOn) q2q_hpd_disconnect_after_other(1);
}

/* wddm133: DCVS thread, ~128 ms. */
static VOID q2q_hpd_poll(VOID)
{
    if (Q2qHpdPending) q2q_hpd_apply();
}

/* h4b + h4 rev 3 (H4c): PASSIVE thread (Parameters\DpxChild = 2). HPD = q2qbatt's volatile Enum\ACPI\Q2QC0B02\1\Device Parameters\Q2qLive:
 * AltState 8 and AltHpd 1, orientation CcStatus0 bits 7:6 (1 = CC1, 2 = CC2), lanes from AltPin (8 = pin D, 2 lanes; 4 / 16 = 4).
 * Preconditions are the trial thread's levels 1-3 in this boot: clock snapshot, dp_aux clock, first DP read, DpxIn\DpxRails = 1
 * (the hook's PMIC read), first QMP read. On HPD high: AUX on, DPCD, EDID block 0 (aux2), AUX off, up to 3 tries 2 s apart; a
 * valid EDID -> child 2 connected. HPD low -> child 2 disconnected. The dp_aux clock stays on until the thread ends.
 * H4c: while child 2 is connected and source 2 has a path, the link and the stream run at the committed mode and DMA0 shows the
 * flipped primary (q2q_ext_link_up / q2q_ext_present / q2q_ext_link_down below). The live state is polled every 250 ms; between
 * polls the thread waits for the tick's kick (a new flip of source 2). */
#define Q2Q_LIVE_KEY L"\\Registry\\Machine\\System\\CurrentControlSet\\Enum\\ACPI\\Q2QC0B02\\1\\Device Parameters\\Q2qLive"
typedef struct _Q2Q_EXT_LINK {
    Q2Q_DPX_AUX_CTX Aux;
    Q2Q_DPX_LINK_CTX L;
    volatile ULONG *P0;
    const Q2Q_DPX_MODE *Mode;
    ULONG Khz, W, H, Stage, Next, ModeIdx; /* h4r6e10: same-Khz rate change detection */
    BOOLEAN AuxOn, Streamed, Up, Force;
    BOOLEAN Clone;                                      /* h4 rev 5: this present shows source 0 (clone) */
    ULONG WantFlips, Flips;                             /* h4 rev 5: DMA0 FLIP_LR | FLIP_UD wanted / written */
    Q2Q_DPX_MODE ModeCopy;                              /* h4r6e2: the table entry the stream runs */
} Q2Q_EXT_LINK;
static Q2Q_EXT_LINK Q2qExtLk;
/* h4r6e3: CTA-861 timings of the short video descriptors the table may take (progressive, <= 1920x1080). pos: bit 0 hsync +, bit 1 vsync + */
typedef struct _Q2Q_CEA_VIC { UCHAR Vic, Pos; USHORT W, H, Hf, Hs, Hb, Vf, Vs, Vb; ULONG Khz; } Q2Q_CEA_VIC;
static const Q2Q_CEA_VIC Q2qCeaVics[] = {
    { 1, 0, 640, 480, 16, 96, 48, 10, 2, 33, 25175 },     { 2, 0, 720, 480, 16, 62, 60, 9, 6, 30, 27000 },
    { 3, 0, 720, 480, 16, 62, 60, 9, 6, 30, 27000 },      { 4, 3, 1280, 720, 110, 40, 220, 5, 5, 20, 74250 },
    { 16, 3, 1920, 1080, 88, 44, 148, 4, 5, 36, 148500 }, { 17, 0, 720, 576, 12, 64, 68, 5, 5, 39, 27000 },
    { 18, 0, 720, 576, 12, 64, 68, 5, 5, 39, 27000 },     { 19, 3, 1280, 720, 440, 40, 220, 5, 5, 20, 74250 },
    { 31, 3, 1920, 1080, 528, 44, 148, 4, 5, 36, 148500 }, { 32, 3, 1920, 1080, 638, 44, 148, 4, 5, 36, 74250 },
    { 33, 3, 1920, 1080, 528, 44, 148, 4, 5, 36, 74250 }, { 34, 3, 1920, 1080, 88, 44, 148, 4, 5, 36, 74250 },
    { 41, 3, 1280, 720, 440, 40, 220, 5, 5, 20, 148500 }, { 47, 3, 1280, 720, 110, 40, 220, 5, 5, 20, 148500 },
    { 63, 3, 1920, 1080, 88, 44, 148, 4, 5, 36, 297000 }, { 64, 3, 1920, 1080, 528, 44, 148, 4, 5, 36, 297000 } };
static volatile LONG Q2qExtRangeOff, Q2qExtSynthOff;
static volatile LONG Q2qExtSupRows, Q2qExtCommitIn; /* h4r6e4 */
typedef struct _Q2Q_EXT_LIM { ULONG Cap, Have, Vmin, Vmax, Hmin, Hmax, MaxKhz, Refused[5]; } Q2Q_EXT_LIM;

/* one candidate into t[*n]: 0 taken, 1 duplicate, 2 size / pitch, 3 link or DT maximum, 4 EDID range limits, 5 table full */
static ULONG q2q_ext_take(Q2Q_EXT_MODE *t, ULONG *n, Q2Q_EXT_LIM *l, const Q2Q_DPX_MODE *m, ULONG khz)
{
    ULONG ht = m->Width + m->HFront + m->HSync + m->HBack, vt = m->Height + m->VFront + m->VSync + m->VBack, j, why = 0;
    ULONG hz100 = (ULONG)(((ULONGLONG)khz * 100000ULL + (ULONGLONG)ht * vt / 2) / ((ULONGLONG)ht * vt)), hkhz = khz / ht;
    for (j = 0; j < *n; ++j) if (t[j].M.Width == m->Width && t[j].M.Height == m->Height && t[j].Khz == khz && t[j].Ht == ht && t[j].Vt == vt) return 1;
    if (!m->Width || !m->Height || m->Width > 1920U || m->Width * m->Height > 1920U * 1080U || ((m->Width * 4U) & 63U)) why = 2;
    else if (khz < 20000U || khz > l->Cap) why = 3;
    else if (l->Have && !Q2qExtRangeOff && (hz100 + 50U < l->Vmin * 100U || hz100 > l->Vmax * 100U + 50U || hkhz + 1U < l->Hmin ||
            hkhz > l->Hmax || (l->MaxKhz && khz > l->MaxKhz))) why = 4;
    else if (*n >= Q2Q_EXT_MODES_MAX - 1) why = 5;
    if (why) { if (why < 6) ++l->Refused[why - 1]; return why; }
    t[*n].M = *m; t[*n].Khz = khz; t[*n].Ht = ht; t[*n].Vt = vt;
    q2q_ext_event("h4e3_mode_w_h_khz_hz100", STATUS_SUCCESS, ((ULONGLONG)m->Width << 48) | ((ULONGLONG)m->Height << 36) | ((ULONGLONG)khz << 14) | (hz100 & 0x3fffU));
    ++*n;
    return 0;
}

static ULONG q2q_ext_dtd(const UCHAR *d, Q2Q_DPX_MODE *m)   /* an 18-byte detailed timing -> pixel clock kHz (0 = not usable) */
{
    ULONG khz = ((ULONG)d[0] | ((ULONG)d[1] << 8)) * 10U, ha, hb, va, vb, hf, hs, vf, vs;
    if (khz == 0) return 0;
    ha = d[2] | ((ULONG)(d[4] & 0xF0) << 4); hb = d[3] | ((ULONG)(d[4] & 0x0F) << 8);
    va = d[5] | ((ULONG)(d[7] & 0xF0) << 4); vb = d[6] | ((ULONG)(d[7] & 0x0F) << 8);
    hf = d[8] | ((ULONG)(d[11] & 0xC0) << 2); hs = d[9] | ((ULONG)(d[11] & 0x30) << 4);
    vf = (d[10] >> 4) | ((ULONG)(d[11] & 0x0C) << 2); vs = (d[10] & 0x0F) | ((ULONG)(d[11] & 0x03) << 4);
    if ((d[17] & 0x80) || (d[17] & 0x18) != 0x18) return 0;          /* interlaced / not digital separate sync */
    if (!ha || !va || !hs || !vs || hf + hs >= hb || vf + vs >= vb) return 0;
    m->Width = ha; m->Height = va; m->HFront = hf; m->HSync = hs; m->HBack = hb - hf - hs;
    m->VFront = vf; m->VSync = vs; m->VBack = vb - vf - vs;
    m->HSyncNeg = (d[17] & 0x02) ? 0U : 1U; m->VSyncNeg = (d[17] & 0x04) ? 0U : 1U;
    return khz;
}

static VOID q2q_ext_vic(UCHAR code, Q2Q_EXT_MODE *t, ULONG *n, Q2Q_EXT_LIM *l)
{
    ULONG v = (code >= 129 && code <= 192) ? code - 128U : code, i, j;
    for (i = 0; i < sizeof(Q2qCeaVics) / sizeof(Q2qCeaVics[0]); ++i)
        if (Q2qCeaVics[i].Vic == v) {
            const Q2Q_CEA_VIC *c = &Q2qCeaVics[i];
            Q2Q_DPX_MODE m;
            ULONG ht = c->W + c->Hf + c->Hs + c->Hb, vt = c->H + c->Vf + c->Vs + c->Vb;
            ULONG vhz = (ULONG)((((ULONGLONG)c->Khz * 100000ULL + (ULONGLONG)ht * vt / 2) / ((ULONGLONG)ht * vt) + 50U) / 100U);
            for (j = 0; j < *n; ++j) /* h4r6e11: prefer EDID DTD over same-size same-integer-Hz CEA SVD (e.g. AOC 27G2G4 VIC 63) */
                if (t[j].M.Width == c->W && t[j].M.Height == c->H && (q2q_ext_hz100(&t[j]) + 50U) / 100U == vhz) return;
            m.Width = c->W; m.Height = c->H; m.HFront = c->Hf; m.HSync = c->Hs; m.HBack = c->Hb; m.VFront = c->Vf; m.VSync = c->Vs; m.VBack = c->Vb;
            m.HSyncNeg = (c->Pos & 1) ? 0U : 1U; m.VSyncNeg = (c->Pos & 2) ? 0U : 1U;
            (VOID)q2q_ext_take(t, n, l, &m, c->Khz);
            return;
        }
}

/* h4r6e3: q2q_ext_thread, a valid EDID block 0, its CEA extension (block 1) or NULL, and the sink's DPCD caps: the mode table. */
static VOID q2q_ext_modes_from_edid(const UCHAR *e, const UCHAR *e1, const UCHAR *dpcd, ULONG lanes)
{
    Q2Q_EXT_MODE t[Q2Q_EXT_MODES_MAX];
    Q2Q_EXT_LIM l;
    Q2Q_DPX_MODE m;
    ULONG n = 0, k, rate, sinkLanes = dpcd[2] & 0x1FU, khz, have120 = 0;
    KIRQL irql;
    RtlZeroMemory(t, sizeof(t));
    RtlZeroMemory(&l, sizeof(l));
    rate = dpcd[1] >= 0x14 ? 540U : dpcd[1] >= 0x0A ? 270U : dpcd[1] == 0x06 ? 162U : 0U;
    if (sinkLanes < lanes) lanes = sinkLanes;
    l.Cap = rate * 8U * lanes * 1000U / 24U;            /* kHz of 24-bit pixels the 8b/10b payload carries */
    if (l.Cap > 675000U) l.Cap = 675000U;               /* DT qcom,max-pclk-frequency-khz */
    for (k = 0; k < 4; ++k) {                           /* the range limits descriptor (0xFD) */
        const UCHAR *d = e + 54 + 18 * k;
        if (d[0] || d[1] || d[2] || d[3] != 0xFD) continue;
        l.Have = 1;
        l.Vmin = d[5] + (((d[4] & 3U) == 3U) ? 255U : 0U); l.Vmax = d[6] + ((d[4] & 2U) ? 255U : 0U);
        l.Hmin = d[7] + (((d[4] & 0xCU) == 0xCU) ? 255U : 0U); l.Hmax = d[8] + ((d[4] & 8U) ? 255U : 0U);
        l.MaxKhz = d[9] * 10000U;
    }
    if (!Q2qExtEdidModesOff) {
        for (k = 0; k < 4; ++k) if ((khz = q2q_ext_dtd(e + 54 + 18 * k, &m)) != 0) (VOID)q2q_ext_take(t, &n, &l, &m, khz);
        if (e1 && e1[0] == 0x02 && e1[2] >= 4 && e1[2] <= 127) {
            ULONG p = 4, end = e1[2];
            for (k = e1[2]; k + 18 <= 127; k += 18) if ((khz = q2q_ext_dtd(e1 + k, &m)) != 0) (VOID)q2q_ext_take(t, &n, &l, &m, khz);
            while (p < end) {                           /* data block collection: the video data blocks (tag 2) */
                ULONG tag = e1[p] >> 5, len = e1[p] & 0x1FU, j;
                if (p + 1 + len > end) break;
                if (tag == 2) for (j = 0; j < len; ++j) { if ((e1[p + 1 + j] & 0x7FU) == 63) have120 = 1; q2q_ext_vic(e1[p + 1 + j], t, &n, &l); }
                p += 1 + len;
            }
        }
        for (k = 0; !have120 && k < n; ++k) { /* h4r6e10: avoid duplicate VIC 63 when EDID already provides 1080p ~120 Hz */
            ULONG hz = (q2q_ext_hz100(&t[k]) + 50U) / 100U;
            if (t[k].M.Width == 1920U && t[k].M.Height == 1080U && hz >= 119U && hz <= 121U) have120 = 1;
        }
        if (!have120 && !Q2qExtSynthOff) q2q_ext_vic(63, t, &n, &l);   /* 1080p120 (CTA timing) when the range limits and the link allow it */
    }
    {   /* h4r6e4: Parameters Q2qExtForceHz = N: for a size with a mode at N Hz (+-1), only that mode */
        ULONG force = q2q_dpx_param(L"Q2qExtOnlyHz"), pref = q2q_dpx_param(L"Q2qExtForceHz"), j, k2, keep, un = 0; /* h4r6e8 */
        Q2Q_EXT_MODE u[Q2Q_EXT_MODES_MAX];
        if (pref == 0 && n) { /* h4r6e6/e8: absent = the highest rate (<= 144 Hz) of the largest size; 1 = EDID order */
            ULONG area = 0, best = 0;
            for (j = 0; j < n; ++j) if (t[j].M.Width * t[j].M.Height > area) area = t[j].M.Width * t[j].M.Height;
            for (j = 0; j < n; ++j)
                if (t[j].M.Width * t[j].M.Height == area) { ULONG hz = (q2q_ext_hz100(&t[j]) + 50U) / 100U; if (hz <= 144U && hz > best) best = hz; }
            pref = best;
        } else if (pref == 1) pref = 0;
        InterlockedExchange(&Q2qE6AutoHz, (LONG)(force ? force : pref));
        if (!force && pref && n) { /* h4r6e8: every mode; the largest size at the preferred rate first */
            ULONG area = 0;
            for (j = 0; j < n; ++j) if (t[j].M.Width * t[j].M.Height > area) area = t[j].M.Width * t[j].M.Height;
            RtlZeroMemory(u, sizeof(u));
            for (j = 0; j < n; ++j) { ULONG hz = (q2q_ext_hz100(&t[j]) + 50U) / 100U; if (t[j].M.Width * t[j].M.Height == area && hz + 1U >= pref && hz <= pref + 1U) u[un++] = t[j]; }
            for (j = 0; j < n; ++j) { ULONG hz = (q2q_ext_hz100(&t[j]) + 50U) / 100U; if (!(t[j].M.Width * t[j].M.Height == area && hz + 1U >= pref && hz <= pref + 1U)) u[un++] = t[j]; }
            RtlCopyMemory(t, u, sizeof(u));
            q2q_ext_event("h4e8_preferred_hz_n", STATUS_SUCCESS, ((ULONGLONG)pref << 32) | n);
            un = 0;
        }
        if (force && n) {
            RtlZeroMemory(u, sizeof(u));
            for (j = 0; j < n; ++j) { ULONG hz = (q2q_ext_hz100(&t[j]) + 50U) / 100U; if (hz + 1U >= force && hz <= force + 1U) u[un++] = t[j]; }
            for (j = 0; j < n; ++j) {
                ULONG hz = (q2q_ext_hz100(&t[j]) + 50U) / 100U;
                if (hz + 1U >= force && hz <= force + 1U) continue;
                for (keep = 1, k2 = 0; k2 < un; ++k2) if (u[k2].M.Width == t[j].M.Width && u[k2].M.Height == t[j].M.Height) keep = 0;
                if (keep) u[un++] = t[j];
            }
            RtlCopyMemory(t, u, sizeof(u)); n = un;
            q2q_ext_event("h4e4_force_hz_n", STATUS_SUCCESS, ((ULONGLONG)force << 32) | n);
        }
    }
    if (n == 0) {                                       /* nothing usable: the h4 1080p60 */
        t[0].M = Q2qDpx1080; t[0].Khz = 148500U; t[0].Ht = 2200U; t[0].Vt = 1125U; n = 1;
    }
    {
        ULONG j, fs = 0;
        for (j = 0; j < n; ++j) if (t[j].M.Width == 640 && t[j].M.Height == 480) fs = 1;
        if (!fs) { t[n].M = Q2qDpxFailSafe; t[n].Khz = Q2Q_DPX_FAILSAFE_KHZ; t[n].Ht = 800U; t[n].Vt = 525U; ++n; }
    }
    KeAcquireSpinLock(&Q2qExtTabLock, &irql);
    RtlCopyMemory(Q2qExtTab, t, sizeof(t));
    Q2qExtTabN = (LONG)n;
    KeReleaseSpinLock(&Q2qExtTabLock, irql);
    q2q_ext_event("h4e3_modes_n_cap_range_vmax_hmax_mhz", STATUS_SUCCESS, ((ULONGLONG)n << 56) | ((ULONGLONG)(l.Cap / 1000U) << 44) |
        ((ULONGLONG)l.Have << 40) | ((ULONGLONG)(l.Vmax & 0x3ffU) << 28) | ((ULONGLONG)(l.Hmax & 0x3ffU) << 16) | (l.MaxKhz / 1000U));
    q2q_ext_event("h4e3_refused_dup_size_link_range_full", STATUS_SUCCESS, ((ULONGLONG)(l.Refused[0] & 0xffU) << 32) | ((l.Refused[1] & 0xffU) << 24) |
        ((l.Refused[2] & 0xffU) << 16) | ((l.Refused[3] & 0xffU) << 8) | (l.Refused[4] & 0xffU));
}

/* h4r6e3: EDID block 1 (offsets 128-255) as block 0 is read (offset written before every 16-byte read). */
static NTSTATUS q2q_ext_read_edid_block1(Q2Q_DPX_AUX_CTX *a, UCHAR edid[128])
{
    UCHAR offset, sum = 0;
    ULONG i;
    NTSTATUS st = STATUS_SUCCESS;
    for (i = 0; NT_SUCCESS(st) && i < 128; i += 16) {
        offset = (UCHAR)(128 + i);
        st = q2q_dpx_aux_xfer(a, FALSE, FALSE, 0x50, &offset, 1);
        if (NT_SUCCESS(st)) st = q2q_dpx_aux_xfer(a, FALSE, TRUE, 0x50, edid + i, 16);
    }
    if (!NT_SUCCESS(st)) return st;
    for (i = 0; i < 128; ++i) sum = (UCHAR)(sum + edid[i]);
    return sum ? STATUS_DATA_ERROR : STATUS_SUCCESS;
}

/* h4r6e2: commit of path 2 (scan lock held): the table entry of the pinned target mode becomes the committed external mode. */
static VOID q2q_ext_commit_mode(const DXGK_VIDPN_INTERFACE *vidpn, D3DKMDT_HVIDPN h, ULONG w, ULONG hh)
{
    Q2Q_EXT_MODE t[Q2Q_EXT_MODES_MAX];
    D3DKMDT_HVIDPNTARGETMODESET set = 0;
    const DXGK_VIDPNTARGETMODESET_INTERFACE *i = NULL;
    const D3DKMDT_VIDPN_TARGET_MODE *m = NULL;
    ULONG n = q2q_ext_tab(t), num = 0, den = 0, j, pick = MAXULONG;
    if (NT_SUCCESS(vidpn->pfnAcquireTargetModeSet(h, 2, &set, &i))) {
        if (NT_SUCCESS(i->pfnAcquirePinnedModeInfo(set, &m)) && m) {
            num = m->VideoSignalInfo.VSyncFreq.Numerator; den = m->VideoSignalInfo.VSyncFreq.Denominator;
            i->pfnReleaseModeInfo(set, m);
        }
        vidpn->pfnReleaseTargetModeSet(h, set);
    }
    {
        ULONG exact = 0, bestDiff = 101U; /* h4r6e10: +-1.00 Hz nearest-rate fallback */
        ULONG wantHz100 = den ? (ULONG)(((ULONGLONG)num * 100ULL + den / 2) / den) : 0U;
        for (j = 0; j < n; ++j) {
            ULONG g, en, ed, hz100, diff;
            if (t[j].M.Width != w || t[j].M.Height != hh) continue;
            g = q2q_ext_gcd(t[j].Khz * 1000U, t[j].Ht * t[j].Vt); en = t[j].Khz * 1000U / g; ed = t[j].Ht * t[j].Vt / g;
            if (pick == MAXULONG) pick = j;                 /* no pinned rate: the first entry of the size */
            if (den && (ULONGLONG)num * ed == (ULONGLONG)den * en) { pick = j; exact = 1; break; }
            if (den && !exact) {
                hz100 = q2q_ext_hz100(&t[j]);
                diff = hz100 > wantHz100 ? hz100 - wantHz100 : wantHz100 - hz100;
                if (diff < bestDiff) { bestDiff = diff; pick = j; }
            }
        }
    }
    if (pick == MAXULONG) return;
    {
        ULONG g = q2q_ext_gcd(t[pick].Khz * 1000U, t[pick].Ht * t[pick].Vt);
        InterlockedExchange(&Q2qExtModeIdx, (LONG)pick);
        InterlockedExchange(&Q2qExtRefNum, (LONG)(t[pick].Khz * 1000U / g));
        InterlockedExchange(&Q2qExtRefDen, (LONG)(t[pick].Ht * t[pick].Vt / g));
        InterlockedExchange64(&Q2qExtPeriod, (LONG64)t[pick].Ht * t[pick].Vt * 10000LL / t[pick].Khz); /* h4r6e4: 100 ns units (e2/e3: x10) */
        InterlockedExchange(&Q2qExtKhzNow, (LONG)t[pick].Khz);
    }
    q2q_ext_event("h4e2_commit_mode_idx_khz_hz100", STATUS_SUCCESS, ((ULONGLONG)pick << 48) | ((ULONGLONG)t[pick].Khz << 16) | (q2q_ext_hz100(&t[pick]) & 0xffffU));
    InterlockedIncrement(&Q2qE5Commit2N); InterlockedExchange(&Q2qE5Commit2Hz, (LONG)q2q_ext_hz100(&t[pick])); InterlockedExchange(&Q2qE5TCommit2, q2q_e5_ms()); /* h4r6e5 */
}

/* h4r6e2: the pixel clock q2q_ext_link_up would run now for this size (cur when the committed entry has another size). */
static ULONG q2q_ext_want_khz(ULONG w, ULONG h, ULONG cur)
{
    Q2Q_EXT_MODE t[Q2Q_EXT_MODES_MAX];
    ULONG n = q2q_ext_tab(t), idx = (ULONG)Q2qExtModeIdx;
    return (idx < n && t[idx].M.Width == w && t[idx].M.Height == h) ? t[idx].Khz : cur;
}

/* h4r6e5: q2q_dpx_stream_on (q2q_wddm_dp_video_dpx.inc) with the 500 ms wait after ST_SEND_VIDEO replaced by polling the bit
 * that is read after it (Parameters Q2qExtFastOff = 1: the plain wait). Generated by scripts/derive/make_wddm136port_h4r6e5.py. */
static BOOLEAN q2q_ext_stream_on_e5(Q2Q_DPX_LINK_CTX *l, volatile ULONG *p0, const Q2Q_DPX_MODE *m, ULONG pixelKhz, BOOLEAN wide, ULONG *step)
{
    static const ULONG lclk[3] = { 162, 270, 540 };
    Q2Q_DPX_TU_IN in;
    Q2Q_DPX_TU_OUT tu;
    ULONG reg[3], v, cfg, i, totalH, totalV;

    /* the mode has to fit: pixel clock x 24 bit against lanes x link rate x 8 bit (the 8b/10b payload) */
    *step = 2;
    if (!l->Trained || l->RateIndex > 2 || !pixelKhz) return FALSE;
    if ((ULONGLONG)pixelKhz * 24 > (ULONGLONG)lclk[l->RateIndex] * 1000 * 8 * l->Lanes) return FALSE;

    *step = 1;      /* dp_ctrl_enable_stream_clocks: half the rate with the wide bus */
    if (!q2q_dpx_pixel_clk(l, wide ? (pixelKhz >> 1) : pixelKhz, TRUE)) return FALSE;

    /* dp_panel_config_ctrl + dp_catalog_panel_config_ctrl */
    cfg = (2U << 13);                                   /* LSCLK DIV: 1/4 LCLK */
    cfg |= (1U << 8);                                   /* DP_TEST_BIT_DEPTH_8 >> 5: 8 bit per component, RGB (bits 12:11 = 0) */
    cfg |= ((l->Lanes - 1) << 4);
    if (l->Dpcd[0] >= 0x11 && (l->Dpcd[2] & 0x80)) cfg |= 0x40;        /* drm_dp_enhanced_frame_cap */
    cfg |= 0x04;                                        /* progressive video */
    cfg |= 0x03;                                        /* sync clock and static Mvid */
    Q2Q_DPX_WR(l->Link, Q2Q_DPX_CONFIGURATION_CTRL, cfg);
    v = Q2Q_DPX_RD(l->Link, Q2Q_DPX_MAINLINK_CTRL);
    Q2Q_DPX_WR(p0, Q2Q_DPX_P0_ASYNC_FIFO_CONFIG, (v & 0x100U) ? 0x01U : 0x00U);

    /* dp_panel_config_misc: colorimetry 0 (default RGB), bit depth 8, synchronous clock; no VSC SDP (see the header) */
    Q2Q_DPX_WR(l->Link, Q2Q_DPX_MISC1_MISC0, (1U << 5) | 0x01U);

    /* dp_panel_config_msa */
    q2q_dpx_mvid_nvid(l, wide);

    /* dp_panel_config_dsc + dp_catalog_panel_dsc_cfg with DSC off: what the kernel still writes */
    Q2Q_DPX_WR(p0, Q2Q_DPX_P0_DSC_DTO_COUNT, 0);
    Q2Q_DPX_WR(p0, Q2Q_DPX_P0_DSC_DTO, Q2Q_DPX_RD(p0, Q2Q_DPX_P0_DSC_DTO));
    Q2Q_DPX_WR(l->Link, Q2Q_DPX_PPS_HB_0_3, 0x7F1000);
    Q2Q_DPX_WR(l->Link, Q2Q_DPX_PPS_PB_0_3, 0xA22300);
    Q2Q_DPX_WR(l->Link, Q2Q_DPX_COMPRESSION_MODE, 0);

    /* dp_panel_config_tr_unit */
    in.lclk = lclk[l->RateIndex]; in.pclk_khz = pixelKhz; in.hactive = m->Width; in.hporch = m->HBack + m->HFront + m->HSync;
    in.nlanes = (int)l->Lanes; in.bpp = 24;
    q2q_dpx_tu_calc(&in, &tu);
    q2q_dpx_tu_regs(&tu, reg);
    Q2Q_DPX_WR(l->Link, Q2Q_DPX_VALID_BOUNDARY, reg[1]);
    Q2Q_DPX_WR(l->Link, Q2Q_DPX_TU, reg[0]);
    Q2Q_DPX_WR(l->Link, Q2Q_DPX_VALID_BOUNDARY_2, reg[2]);

    /* dp_panel_config_timing + dp_catalog_panel_timing_cfg */
    totalH = m->Width + m->HBack + m->HFront + m->HSync;
    totalV = m->Height + m->VBack + m->VFront + m->VSync;
    Q2Q_DPX_WR(l->Link, Q2Q_DPX_TOTAL_HOR_VER, (totalV << 16) | totalH);
    Q2Q_DPX_WR(l->Link, Q2Q_DPX_START_HOR_VER_SYNC, ((m->VBack + m->VSync) << 16) | (m->HBack + m->HSync));
    Q2Q_DPX_WR(l->Link, Q2Q_DPX_HSYNC_VSYNC_WIDTH, (m->VSync << 16) | ((m->VSyncNeg & 1U) << 31) | m->HSync | ((m->HSyncNeg & 1U) << 15));
    Q2Q_DPX_WR(l->Link, Q2Q_DPX_ACTIVE_HOR_VER, (m->Height << 16) | m->Width);
    v = Q2Q_DPX_RD(p0, Q2Q_DPX_P0_INTF_CONFIG);
    Q2Q_DPX_WR(p0, Q2Q_DPX_P0_INTF_CONFIG, wide ? (v | 0x10U) : (v & ~0x10U));

    /* dp_catalog_panel_config_dto(ack = false) */
    Q2Q_DPX_WR(p0, Q2Q_DPX_P0_DSC_DTO, Q2Q_DPX_RD(p0, Q2Q_DPX_P0_DSC_DTO) & ~0x2U);

    /* dp_ctrl_send_video, then dp_catalog_ctrl_mainlink_ready (9 reads, 1 ms apart). The kernel also waits up to 500 ms for the
     * "ready for video" interrupt; without an interrupt handler that is the plain wait below. */
    Q2Q_DPX_WR(l->Link, Q2Q_DPX_STATE_CTRL, 0x80);     /* ST_SEND_VIDEO */
    *step = 3;
    if (Q2qE5FastOff) q2q_dpx_sleep_us(500000);
    else {   /* h4r6e5: MAINLINK_READY (DP_MAINLINK_READY_FOR_VIDEO) polled every 1 ms up to 500 ms, after at least 20 ms */
        q2q_dpx_sleep_us(20000);
        for (i = 0; i < 480; i++) {
            if (Q2Q_DPX_RD(l->Link, Q2Q_DPX_MAINLINK_READY) & 1U) { *step = 0; return TRUE; }
            q2q_dpx_sleep_us(1000);
        }
    }
    for (i = 0; i < 9; i++) {
        if (Q2Q_DPX_RD(l->Link, Q2Q_DPX_MAINLINK_READY) & 1U) { *step = 0; return TRUE; }
        q2q_dpx_sleep_us(1000);
    }
    return FALSE;
}

/* h4r6e2: q2q_ext_thread, once a second: the external path's state in the volatile key Services\Q2qA660Pnp\Live. */
static VOID q2q_ext_live_publish(Q2Q_EXT_LINK *k)
{
    static const WCHAR *names[55] = { L"ExtUp", L"ExtW", L"ExtH", L"ExtKhz", L"ExtHzX100", L"ExtModes", L"ExtRate", L"ExtLanes", L"ExtFlips",
        L"ExtEflips", L"ExtHwFrames", L"ExtHw", L"ExtDirect", L"ExtStaged", L"ExtAdopted", L"ExtAdoptFails", L"ExtForced", L"ExtLatAvgUs", L"ExtLatMaxUs",
        L"ExtNowMs", L"ExtTHpdMs", L"ExtTEdidMs", L"ExtTCommitMs", L"ExtTLinkMs", L"ExtTTrainMs", L"ExtTStreamMs", L"ExtTShownMs", L"ExtTFlipMs", /* h4r6e5 */
        L"ExtSup22N", L"ExtSup22Ref", L"ExtSup22Hz", L"ExtTSup22Ms", L"ExtPin22N", L"ExtPin22Hz", L"ExtTPin22Ms", L"ExtCommit2N", L"ExtCommit2Hz",
        L"ExtPi1", L"ExtPi2", L"ExtPi3", L"ExtPh0", L"ExtPh1", L"ExtPh2", L"ExtPh3", L"IntPi1", L"IntPi2", L"IntPi3", L"ExtFastOff",
        L"ExtAutoHz", L"ExtSyncOff", L"ExtLatchDefer", L"ExtLatchLate", L"ExtLockAdj", /* h4r6e6 */
        L"ExtFast", L"ExtFastMiss" }; /* h4r6e7 */
    UNICODE_STRING path = RTL_CONSTANT_STRING(L"\\Registry\\Machine\\SYSTEM\\CurrentControlSet\\Services\\Q2qA660Pnp\\Live");
    OBJECT_ATTRIBUTES attributes;
    HANDLE key = NULL;
    ULONG v[55], i, disposition = 0;
    LONG64 n = InterlockedExchange64(&Q2qExtLatN, 0), sum = InterlockedExchange64(&Q2qExtLatSum, 0), mx = InterlockedExchange64(&Q2qExtLatMax, 0);
    Q2Q_EXT_MODE t[Q2Q_EXT_MODES_MAX];
    ULONG tn = q2q_ext_tab(t), idx = (ULONG)Q2qExtModeIdx;
    v[0] = k->Up ? 1U : 0U; v[1] = k->Up ? k->W : (Q2qExtPath ? Q2qExtW : 0U); v[2] = k->Up ? k->H : (Q2qExtPath ? Q2qExtH : 0U); v[3] = k->Up ? k->Khz : (Q2qExtPath ? (ULONG)Q2qExtKhzNow : 0U); v[4] = idx < tn ? q2q_ext_hz100(&t[idx]) : 0U; v[5] = tn;
    v[6] = k->L.RateIndex; v[7] = k->L.Lanes; v[8] = (ULONG)Q2qExtFlips; v[9] = (ULONG)Q2qExtEflips; v[10] = (ULONG)Q2qExtHwFrames;
    v[11] = (ULONG)Q2qExtHwNow; v[12] = (ULONG)Q2qExtPresentsDirect; v[13] = (ULONG)Q2qExtPresentsStaged; v[14] = (ULONG)Q2qExtAdopted;
    v[15] = (ULONG)Q2qExtAdoptFails; v[16] = (ULONG)Q2qExtForced; v[17] = n ? (ULONG)(sum / n / 10) : 0U; v[18] = (ULONG)(mx / 10);
    v[19] = (ULONG)q2q_e5_ms(); v[20] = (ULONG)Q2qE5THpd; v[21] = (ULONG)Q2qE5TEdid; v[22] = (ULONG)Q2qE5TCommit2; v[23] = (ULONG)Q2qE5TLink; /* h4r6e5 */
    v[24] = (ULONG)Q2qE5TTrained; v[25] = (ULONG)Q2qE5TStream; v[26] = (ULONG)Q2qE5TShown; v[27] = (ULONG)Q2qE5TFlip;
    v[28] = (ULONG)Q2qE5Sup22N; v[29] = (ULONG)Q2qE5Sup22Ref; v[30] = (ULONG)Q2qE5Sup22Hz; v[31] = (ULONG)Q2qE5TSup22; v[32] = (ULONG)Q2qE5Pin22N;
    v[33] = (ULONG)Q2qE5Pin22Hz; v[34] = (ULONG)Q2qE5TPin22; v[35] = (ULONG)Q2qE5Commit2N; v[36] = (ULONG)Q2qE5Commit2Hz;
    for (i = 0; i < 3; ++i) { v[37 + i] = (ULONG)Q2qE5ExtPi[i]; v[44 + i] = (ULONG)Q2qE5IntPi[i]; }
    for (i = 0; i < 4; ++i) v[40 + i] = (ULONG)Q2qE5ExtPh[i];
    v[47] = (ULONG)Q2qE5FastOff;
    v[48] = (ULONG)Q2qE6AutoHz; v[49] = (ULONG)Q2qE6Off; v[50] = (ULONG)Q2qE6Defers; v[51] = (ULONG)Q2qE6Late; v[52] = (ULONG)Q2qE6LockAdj; /* h4r6e6 */
    v[53] = (ULONG)Q2qE7Fast; v[54] = (ULONG)Q2qE7Miss; /* h4r6e7 */
    InitializeObjectAttributes(&attributes, &path, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    if (!NT_SUCCESS(ZwCreateKey(&key, KEY_SET_VALUE, &attributes, 0, NULL, REG_OPTION_VOLATILE, &disposition))) return;
    for (i = 0; i < 55; ++i) {
        UNICODE_STRING name;
        RtlInitUnicodeString(&name, names[i]);
        ZwSetValueKey(key, &name, 0, REG_DWORD, &v[i], sizeof(ULONG));
    }
    ZwClose(key);
}

#define Q2Q_EXT_CUR(k) ((k)->Clone ? Q2qDispScanCur : Q2qExtScanCur)     /* h4 rev 5 */
#define Q2Q_EXT_GEN(k) ((k)->Clone ? Q2qScanDestroyGen : Q2qExtGen)

/* h4 rev 3: q2q_dpx_level5's off: / unmap: sequence after the MDP is stopped (under the scan lock). Leaves *k zeroed. */
static VOID q2q_ext_link_down(Q2Q_EXT_LINK *k, ULONG reason)
{
    BOOLEAN stopped = FALSE;
    KeWaitForSingleObject(&Q2qDispScanLock, Executive, KernelMode, FALSE, NULL);
    InterlockedExchange(&Q2qExtStreaming, 0);
    InterlockedExchange(&Q2qExtMdpLive, 0);
    while (Q2qExtRegUsers) YieldProcessor(); /* h4r6e2: the tick has left the registers */
    InterlockedExchange(&Q2qExtShown, 0);
    Q2qExtDirectAlloc = NULL;
    if (Q2qExtMdp.Running) { q2q_dpx_mdp_stop(&Q2qExtMdp); stopped = TRUE; }
    KeReleaseMutex(&Q2qDispScanLock, FALSE);
    if (stopped) q2q_dpx_sleep_us(50000);      /* timing engine off, blocks as found; DMA0 no longer fetches */
    if (k->L.Link && k->Stage >= 8) {
        if (k->Streamed) q2q_dpx_stream_off(&k->L, k->P0, k->Mode);
        Q2Q_DPX_WR(k->L.Link, Q2Q_DPX_MAINLINK_CTRL, Q2Q_DPX_RD(k->L.Link, Q2Q_DPX_MAINLINK_CTRL) & ~1U);
        Q2Q_DPX_WR(k->Aux.Ahb, Q2Q_DPX_DP_SW_RESET, Q2Q_DPX_RD(k->Aux.Ahb, Q2Q_DPX_DP_SW_RESET) | 1U);
        q2q_dpx_sleep_us(1000);
        Q2Q_DPX_WR(k->Aux.Ahb, Q2Q_DPX_DP_SW_RESET, Q2Q_DPX_RD(k->Aux.Ahb, Q2Q_DPX_DP_SW_RESET) & ~1U);
        (VOID)q2q_dpx_link_clk(&k->L, FALSE);
        Q2Q_DPX_WR(k->Aux.Phy, Q2Q_DPX_PHY_PD_CTL, 0x02);
    }
    if (k->L.Link) MmUnmapIoSpace((PVOID)k->L.Link, 0x200);
    if (k->L.Tx0) MmUnmapIoSpace((PVOID)k->L.Tx0, 0x100);
    if (k->L.Tx1) MmUnmapIoSpace((PVOID)k->L.Tx1, 0x100);
    if (k->L.Cc) MmUnmapIoSpace((PVOID)k->L.Cc, 0x1000);
    if (k->P0) MmUnmapIoSpace((PVOID)k->P0, 0x100);
    q2q_dpx_mdp_unmap(&Q2qExtMdp);
    if (k->AuxOn) q2q_dpx_aux_off(&k->Aux);
    q2q_extc_event("h4c_link_down_reason_stage", STATUS_SUCCESS, ((ULONGLONG)reason << 32) | k->Stage);
    RtlZeroMemory(k, sizeof(*k));
}

/* h4 rev 3: q2q_dpx_level5 up to "stream on" at the committed mode, then level 7's MDP path up to the LM4 border (grey). FALSE =
 * everything off again. Stage: 5 AUX on, 6 DPCD, 8 sink awake, 9 trained, 10 stream on, 21 border running, 22 DMA0 shown. */
static BOOLEAN q2q_ext_link_up(Q2Q_EXT_LINK *k, ULONG pin, ULONG lanes)
{
    UCHAR dpcd[16], b = 0;
    ULONG result[2] = { 0, 0 }, step = 0, maxRate, sinkLanes, out[3];
    NTSTATUS st;
    RtlZeroMemory(k, sizeof(*k));
    k->W = Q2qExtW; k->H = Q2qExtH; k->ModeIdx = MAXULONG;
    {   /* h4r6e2/e10: the committed table entry when it has this size */
        Q2Q_EXT_MODE t[Q2Q_EXT_MODES_MAX];
        ULONG n = q2q_ext_tab(t), idx = (ULONG)Q2qExtModeIdx;
        if (idx < n && t[idx].M.Width == k->W && t[idx].M.Height == k->H) { k->ModeCopy = t[idx].M; k->Mode = &k->ModeCopy; k->Khz = t[idx].Khz; k->ModeIdx = idx; }
    }
    if (k->Mode) { }
    else if (k->W == 1920 && k->H == 1080) { k->Mode = &Q2qDpx1080; k->Khz = 148500U; }
    else if (k->W == 640 && k->H == 480) { k->Mode = &Q2qDpxFailSafe; k->Khz = Q2Q_DPX_FAILSAFE_KHZ; }
    else { q2q_extc_event("h4c_link_mode_not_built_w_h", STATUS_NOT_SUPPORTED, ((ULONGLONG)k->W << 32) | k->H); RtlZeroMemory(k, sizeof(*k)); return FALSE; }
    InterlockedExchange(&Q2qE5TLink, q2q_e5_ms()); /* h4r6e5 */
    q2q_extc_event("h4c_link_up_w_h_pin_lanes", STATUS_SUCCESS, ((ULONGLONG)k->W << 48) | ((ULONGLONG)k->H << 32) | (pin << 8) | lanes);
    if (!q2q_dpx_aux_on(&k->Aux, (BOOLEAN)(pin == 2))) { q2q_extc_event("h4c_link_aux_on_failed", STATUS_DEVICE_NOT_READY, 0); RtlZeroMemory(k, sizeof(*k)); return FALSE; }
    k->AuxOn = TRUE; k->Stage = 5;
    st = q2q_dpx_read_dpcd_caps(&k->Aux, dpcd);
    if (!NT_SUCCESS(st)) { q2q_extc_event("h4c_link_dpcd_failed_isr", st, k->Aux.LastIsr); goto fail; }
    k->Stage = 6;
    sinkLanes = dpcd[2] & 0x1F;                         /* DPCD MAX_LANE_COUNT */
    if (sinkLanes < 2 || (lanes != 2 && lanes != 4)) { q2q_extc_event("h4c_link_lanes_unsupported", STATUS_NOT_SUPPORTED, ((ULONGLONG)sinkLanes << 32) | lanes); goto fail; }
    if (sinkLanes < lanes) lanes = 2;
    if (dpcd[1] >= 0x14) maxRate = 2;                   /* DPCD MAX_LINK_RATE: HBR2 at most, as level 5 */
    else if (dpcd[1] >= 0x0A) maxRate = 1;
    else if (dpcd[1] == 0x06) maxRate = 0;
    else { q2q_extc_event("h4c_link_sink_rate_unknown", STATUS_NOT_SUPPORTED, dpcd[1]); goto fail; }
    k->L.Aux = &k->Aux;
    k->L.Flip = (BOOLEAN)(pin == 2);
    RtlCopyMemory(k->L.Dpcd, dpcd, sizeof(k->L.Dpcd));
    k->L.Link = q2q_dpx_map(Q2Q_DPX_DP_LINK, 0x200);
    k->L.Tx0 = q2q_dpx_map(Q2Q_DPX_DP_LN_TX0, 0x100);
    k->L.Tx1 = q2q_dpx_map(Q2Q_DPX_DP_LN_TX1, 0x100);
    k->L.Cc = q2q_dpx_map(Q2Q_DPX_DISPCC + 0x2000, 0x1000);
    k->P0 = q2q_dpx_map(Q2Q_DPX_DP_P0, 0x100);
    if (!k->L.Link || !k->L.Tx0 || !k->L.Tx1 || !k->L.Cc || !k->P0) { q2q_extc_event("h4c_link_map_failed", STATUS_INSUFFICIENT_RESOURCES, 0); goto fail; }
    k->L.HwVersion = Q2Q_DPX_RD(k->Aux.Ahb, Q2Q_DPX_DP_HW_VERSION);
    if (dpcd[0] >= 0x11) {                              /* DPCD SET_POWER 0x600 = D0, then 1-2 ms (level 5) */
        if (!NT_SUCCESS(q2q_dpx_aux_xfer(&k->Aux, TRUE, TRUE, 0x600, &b, 1))) { q2q_extc_event("h4c_link_sink_power_failed", STATUS_IO_DEVICE_ERROR, k->Aux.LastIsr); goto fail; }
        b = (UCHAR)((b & ~0x03) | 0x01);
        if (!NT_SUCCESS(q2q_dpx_aux_xfer(&k->Aux, TRUE, FALSE, 0x600, &b, 1))) { q2q_extc_event("h4c_link_sink_power_failed", STATUS_IO_DEVICE_ERROR, k->Aux.LastIsr); goto fail; }
        q2q_dpx_sleep_us(2000);
    }
    k->Stage = 8;
    if (!q2q_dpx_link_setup(&k->L, maxRate, lanes, result)) {
        q2q_extc_event("h4c_link_failed_code_pll", STATUS_UNSUCCESSFUL, ((ULONGLONG)result[0] << 32) | result[1]);
        goto fail;
    }
    k->Stage = 9;
    InterlockedExchange(&Q2qE5TTrained, q2q_e5_ms()); /* h4r6e5 */
    q2q_extc_event("h4c_link_trained_rate_lanes_vp", STATUS_SUCCESS, ((ULONGLONG)k->L.RateIndex << 32) | (k->L.Lanes << 8) | (k->L.VLevel << 4) | k->L.PLevel);
    k->Streamed = TRUE;
    if (!q2q_ext_stream_on_e5(&k->L, k->P0, k->Mode, k->Khz, FALSE, &step)) { /* h4r6e5 */
        q2q_extc_event("h4c_stream_failed_step", STATUS_UNSUCCESSFUL, step);
        goto fail;
    }
    k->Stage = 10;
    InterlockedExchange(&Q2qE5TStream, q2q_e5_ms()); /* h4r6e5 */
    q2q_extc_event("h4c_stream_on_mvid_nvid", STATUS_SUCCESS, ((ULONGLONG)Q2Q_DPX_RD(k->L.Link, Q2Q_DPX_SOFTWARE_MVID) << 32) | Q2Q_DPX_RD(k->L.Link, Q2Q_DPX_SOFTWARE_NVID));
    /* the MDP blocks: Q2qExtMdpLive is 0, so nobody else touches Q2qExtMdp while it is mapped and started */
    if (!q2q_dpx_mdp_snapshot(&Q2qExtMdp)) {
        q2q_extc_event("h4c_mdp_not_free_intfactive_timingen", STATUS_DEVICE_BUSY, ((ULONGLONG)Q2qExtMdp.Ctl2IntfActive << 32) | Q2qExtMdp.Intf0TimingEn);
        goto fail;
    }
    if (!q2q_dpx_mdp_start_border(&Q2qExtMdp, k->Mode, 0x800, FALSE)) { q2q_extc_event("h4c_mdp_border_refused", STATUS_UNSUCCESSFUL, 0); goto fail; }
    k->Stage = 21;
    q2q_dpx_sleep_us(Q2qE5FastOff ? 100000 : 34000); /* h4r6e5: two 60 Hz frames (was 100 ms) */
    out[0] = Q2Q_DPX_RD(Q2qExtMdp.Ctl2, Q2Q_DPX_CTL_FLUSH);
    out[1] = Q2Q_DPX_RD(Q2qExtMdp.Intf0, Q2Q_DPX_INTF_LINE_COUNT);
    q2q_dpx_sleep_us(3000);
    out[2] = Q2Q_DPX_RD(Q2qExtMdp.Intf0, Q2Q_DPX_INTF_LINE_COUNT);
    q2q_extc_event("h4c_mdp_border_flushleft_line1_line2", (out[0] == 0 && out[1] != out[2]) ? STATUS_SUCCESS : STATUS_UNSUCCESSFUL,
        ((ULONGLONG)(out[0] & 0xffffU) << 48) | ((ULONGLONG)(out[1] & 0xffffffU) << 24) | (out[2] & 0xffffffU));
    KeWaitForSingleObject(&Q2qDispScanLock, Executive, KernelMode, FALSE, NULL);
    InterlockedExchange(&Q2qExtShown, 0);
    InterlockedExchange(&Q2qExtMdpLive, 1);
    KeReleaseMutex(&Q2qDispScanLock, FALSE);
    k->Up = TRUE;
    k->Force = TRUE;                                    /* show the current primary without waiting for the next flip */
    return TRUE;
fail:
    q2q_ext_link_down(k, 1);
    return FALSE;
}

/* h4 rev 3: scan lock held, Q2qExtMdpLive. The first call stages DMA0 on LM4 (q2q_dpx_mdp_show_dma0, op mode without flips), the
 * next ones only re-point it (stride, address, DMA0 flush; the hardware takes them at the next frame start). */
static BOOLEAN q2q_ext_point(Q2Q_EXT_LINK *k, ULONG pa, ULONG pitch)
{
    static volatile LONG refusals;
    ULONG f = 0;
    if (!Q2qExtShown) {
        if (!q2q_dpx_mdp_show_dma0(&Q2qExtMdp, k->Mode, pa, pitch, &f)) {
            if (InterlockedIncrement(&refusals) <= 8) q2q_extc_event("h4c_show_refused_vig0_field", STATUS_NOT_SUPPORTED, f);
            return FALSE;
        }
        Q2Q_DPX_WR(Q2qExtMdp.Dma0, 0x38, (Q2Q_DPX_RD(Q2qExtMdp.Dma0, 0x38) & ~0x6000U) | k->WantFlips);   /* SSPP_SRC_OP_MODE; h4 rev 5: flips in clone */
        k->Flips = k->WantFlips;
        Q2Q_DPX_WR(Q2qExtMdp.Ctl2, Q2Q_DPX_CTL_FLUSH, Q2Q_DPX_FLUSH_DMA0 | Q2Q_DPX_FLUSH_LM4 | Q2Q_DPX_FLUSH_CTL);
        InterlockedExchange(&Q2qExtShown, 1);
        InterlockedExchange(&Q2qExtStreaming, 1);
        k->Stage = 22;
        InterlockedExchange(&Q2qE5TShown, q2q_e5_ms()); /* h4r6e5 */
        q2q_extc_event("h4c_show_dma0_pa_pitch_field", STATUS_SUCCESS, ((ULONGLONG)pa << 32) | ((pitch & 0xffffU) << 8) | (f & 0xffU));
        return TRUE;
    }
    Q2qExtPointFrame = Q2Q_DPX_RD(Q2qExtMdp.Intf0, 0x0ACU); /* h4r6e2: INTF_FRAME_COUNT before the address is written */
    if (k->Flips != k->WantFlips) { /* h4 rev 5: the inner orientation changed (taken with the DMA0 flush below) */
        Q2Q_DPX_WR(Q2qExtMdp.Dma0, 0x38, (Q2Q_DPX_RD(Q2qExtMdp.Dma0, 0x38) & ~0x6000U) | k->WantFlips);
        k->Flips = k->WantFlips;
        q2q_extc_event("h4c_dma0_flips", STATUS_SUCCESS, k->Flips);
    }
    Q2Q_DPX_WR(Q2qExtMdp.Dma0, 0x24, pitch & 0xFFFFU);                  /* SSPP_SRC_YSTRIDE0 */
    q2q_dpx_mdp_point_dma0(&Q2qExtMdp, pa);
    return TRUE;
}

/* h4r6e1 (E1): q2q_ext_thread, engine lock THEN scan lock held, `alloc` still the primary of source 2. A primary of the mode size
 * that is not physically contiguous gets a scan pool entry at its SAME GPU address (as q2q_scan_adopt / q2q_cov_lookup: last
 * submission retired, no user view, contents copied once, Q2qGpuBoAdoptPages remap); TRUE with its scanout address. Kind stays 0:
 * the inner reclaim never takes the entry; it goes back to the pool when the buffer is released (q2q_scan_bo_destroy). */
static BOOLEAN q2q_ext_adopt(Q2Q_WA_ALLOC *alloc, ULONG w, ULONG h, ULONG *pa)
{
    Q2Q_MSM_BO *bo;
    Q2Q_SCAN_POOL_ENTRY *entry;
    SIZE_T need;
    ULONG i, address = 0;
    LONG count = Q2qScanPoolCount, n;
    BOOLEAN fits = FALSE;
    NTSTATUS status;
    *pa = 0;
    if (!Q2qScanReady || Q2qScanAdoptBroken || !alloc || !alloc->Desc.bo || alloc->Desc.width != w || alloc->Desc.height != h ||
            alloc->Desc.pitch < w * 4U || (alloc->Desc.pitch & 63U) || alloc->Desc.pitch > 0xffffU || (alloc->Desc.bo_offset & 63U))
        return FALSE;
    need = (SIZE_T)alloc->Desc.bo_offset + (SIZE_T)alloc->Desc.pitch * h;
    bo = q2q_msm_bo(alloc->Desc.bo);
    if (!bo || bo->Zombie || !bo->Bo || !bo->Cpu || !bo->Mdl || bo->Bytes < need) return FALSE;
    if (q2q_scan_mdl_contiguous(bo->Mdl, need, &address)) { *pa = address + alloc->Desc.bo_offset; return TRUE; }
    if (bo->LastFence && !q2q_msm_done(bo->LastFence)) return FALSE;    /* next present */
    for (i = 0; i < Q2Q_MSM_SHARES; ++i)
        if (bo->Share[i].Va) {
            if (InterlockedIncrement(&Q2qExtAdoptEvents) <= 8) q2q_extc_event("h4e1_adopt_skipped_user_view_bo", STATUS_SHARING_VIOLATION, alloc->Desc.bo);
            return FALSE;
        }
    for (n = 0; n < count; ++n)   /* only an entry no larger than the external ones: never an inner primary's */
        if (Q2qScanPool[n].Va && !Q2qScanPool[n].Bo && bo->Bytes <= Q2qScanPool[n].Bytes &&
                Q2qScanPool[n].Bytes <= ROUND_TO_PAGES((SIZE_T)Q2Q_EXT_POOL_WANT + (Q2Q_EXT_POOL_WANT >> 2))) fits = TRUE;
    entry = fits ? q2q_scan_pool_reserve(bo->Bytes) : NULL;
    if (!entry) {
        InterlockedIncrement(&Q2qExtAdoptFails);
        if (InterlockedIncrement(&Q2qExtAdoptEvents) <= 8)
            q2q_extc_event("h4e1_adopt_no_entry_bo_bytes", STATUS_NO_MEMORY, ((ULONGLONG)alloc->Desc.bo << 32) | (ULONG)bo->Bytes);
        return FALSE;
    }
    if (!q2q_pc_copy(entry->Va + alloc->Desc.bo_offset, alloc->Desc.pitch, (PUCHAR)bo->Cpu + alloc->Desc.bo_offset,
            alloc->Desc.pitch, alloc->Desc.pitch, (LONG)h))
        RtlCopyMemory(entry->Va + alloc->Desc.bo_offset, (PUCHAR)bo->Cpu + alloc->Desc.bo_offset, (SIZE_T)alloc->Desc.pitch * h);
    status = q2q_scan_pool_commit(entry, GpuBoOwner, bo->Bo);
    if (!NT_SUCCESS(status)) {
        InterlockedIncrement(&Q2qExtAdoptFails);
        if (InterlockedIncrement(&Q2qExtAdoptEvents) <= 8) q2q_extc_event("h4e1_adopt_remap_failed_bo", status, alloc->Desc.bo);
        return FALSE;
    }
    entry->WitnessOld = q2q_scan_witness((PUCHAR)entry->OldCpu + alloc->Desc.bo_offset, alloc->Desc.pitch, h, w * 4U);
    entry->WitnessNew = entry->WitnessOld;
    entry->AdoptQpc = KeQueryPerformanceCounter(NULL).QuadPart;
    bo->Cpu = entry->Va;
    bo->Mdl = entry->Mdl;
    InterlockedIncrement(&Q2qExtAdopted);
    if (InterlockedIncrement(&Q2qExtAdoptEvents) <= 8)
        q2q_extc_event("h4e1_adopted_bo_pa", STATUS_SUCCESS, ((ULONGLONG)alloc->Desc.bo << 32) | entry->Pa);
    if (!q2q_scan_mdl_contiguous(bo->Mdl, need, &address)) return FALSE;
    *pa = address + alloc->Desc.bo_offset;
    return TRUE;
}

/* h4 rev 3: the current primary of source 2 to DMA0 (thread, link up). Engine lock then scan lock for the lookup, as the copy thread. */
/* h4r6e7: primaries of source 2 shown directly, for the fast present path (q2q_ext_thread only) */
#define Q2Q_E7_CACHE 4
typedef struct _Q2Q_E7_ENTRY { Q2Q_WA_ALLOC *Alloc; LONG Gen; ULONG Bo, Pa, Pitch; } Q2Q_E7_ENTRY;
static Q2Q_E7_ENTRY Q2qE7Cache[Q2Q_E7_CACHE];
static ULONG Q2qE7Next;
static VOID q2q_e7_remember(Q2Q_WA_ALLOC *alloc, LONG gen, ULONG bo, ULONG pa, ULONG pitch)
{
    ULONG j;
    for (j = 0; j < Q2Q_E7_CACHE; ++j) if (Q2qE7Cache[j].Alloc == alloc) break;
    if (j == Q2Q_E7_CACHE) { j = Q2qE7Next; Q2qE7Next = (Q2qE7Next + 1U) % Q2Q_E7_CACHE; }
    Q2qE7Cache[j].Alloc = alloc; Q2qE7Cache[j].Gen = gen; Q2qE7Cache[j].Bo = bo; Q2qE7Cache[j].Pa = pa; Q2qE7Cache[j].Pitch = pitch;
}

static VOID q2q_ext_present(Q2Q_EXT_LINK *k)
{
    Q2Q_WA_ALLOC *alloc;
    Q2Q_MSM_BO *bo;
    PUCHAR pixels, dst;
    ULONG pa = 0, fence = 0, pitch = 0, row, y, y1, aw = 0, ah = 0, ap = 0, abo = 0;
    SIZE_T need;
    BOOLEAN direct = FALSE, known = FALSE, copy = FALSE, done = TRUE, shown = FALSE;
    LONG seq = Q2qExtScanSeq, gen;
    if (!k->Force && seq == Q2qExtScanDone) return;
    if (!k->Force && !(Q2qE6Off & 4) && !Q2qExtClone) { /* h4r6e7: fast path, scan lock only (+ the primary's own fence) */
        ULONG j, fpa = 0, fpitch = 0, ffence = 0;
        LONG fgen = 0;
        Q2Q_WA_ALLOC *fa;
        BOOLEAN hit = FALSE, ok = FALSE;
        KeWaitForSingleObject(&Q2qDispScanLock, Executive, KernelMode, FALSE, NULL);
        fa = Q2qExtVisible ? Q2qExtScanCur : NULL;
        if (fa && Q2qExtMdpLive && fa->Desc.width == k->W && fa->Desc.height == k->H)
            for (j = 0; j < Q2Q_E7_CACHE; ++j)
                if (Q2qE7Cache[j].Alloc == fa && Q2qE7Cache[j].Gen == Q2qExtGen && Q2qE7Cache[j].Bo == fa->Desc.bo && Q2qE7Cache[j].Pitch == fa->Desc.pitch) {
                    Q2Q_MSM_BO *fb = q2q_msm_bo(fa->Desc.bo);
                    if (fb && !fb->Zombie) { hit = TRUE; fpa = Q2qE7Cache[j].Pa; fpitch = Q2qE7Cache[j].Pitch; fgen = Q2qE7Cache[j].Gen; ffence = fb->LastFence; }
                    break;
                }
        KeReleaseMutex(&Q2qDispScanLock, FALSE);
        if (hit) {
            if (ffence && !q2q_msm_done(ffence)) (void)q2q_msm_wait_seqno(ffence, q2q_msm_after_ms(100));
            KeWaitForSingleObject(&Q2qDispScanLock, Executive, KernelMode, FALSE, NULL);
            if (Q2qExtScanCur == fa && Q2qExtVisible && Q2qExtGen == fgen && Q2qExtMdpLive && q2q_scan_witness_check(fa) && q2q_ext_point(k, fpa, fpitch)) {
                Q2qExtDirectAlloc = fa;
                ok = TRUE;
            }
            KeReleaseMutex(&Q2qDispScanLock, FALSE);
            if (ok) {
                InterlockedIncrement(&Q2qE7Fast);
                InterlockedIncrement(&Q2qExtPresentsDirect);
                InterlockedExchange(&Q2qExtScanDone, seq);
                return;
            }
            InterlockedIncrement(&Q2qE7Miss);
        }
    }
    k->Force = FALSE;
    row = k->W * 4U;
    KeWaitForSingleObject(&Q2qEngineLock, Executive, KernelMode, FALSE, NULL);
    KeWaitForSingleObject(&Q2qDispScanLock, Executive, KernelMode, FALSE, NULL);
    k->Clone = (BOOLEAN)(Q2qExtClone != 0); /* h4 rev 5: clone shows source 0's primary */
    alloc = k->Clone ? (Q2qDispVisible ? Q2qDispScanCur : NULL) : (Q2qExtVisible ? Q2qExtScanCur : NULL);
    gen = Q2Q_EXT_GEN(k);
    if (alloc) { aw = alloc->Desc.width; ah = alloc->Desc.height; ap = alloc->Desc.pitch; abo = alloc->Desc.bo; } /* for the rows below, read under the lock */
    if (alloc && alloc->Desc.width == k->W && alloc->Desc.height == k->H && alloc->Desc.pitch >= row &&
            (SIZE_T)alloc->Desc.size >= (SIZE_T)alloc->Desc.pitch * alloc->Desc.height) {
        pitch = alloc->Desc.pitch;
        copy = TRUE;
        if (alloc->Desc.bo && (bo = q2q_msm_bo(alloc->Desc.bo)) != NULL) {
            known = TRUE;
            fence = bo->LastFence;
            need = (SIZE_T)alloc->Desc.bo_offset + (SIZE_T)pitch * alloc->Desc.height;
            if (!(pitch & 63U) && pitch <= 0xffffU && !(alloc->Desc.bo_offset & 63U) && bo->Mdl && bo->Bytes >= need &&
                    q2q_scan_mdl_contiguous(bo->Mdl, need, &pa)) {
                pa += alloc->Desc.bo_offset;
                direct = TRUE;
            }
        }
    }
    KeReleaseMutex(&Q2qDispScanLock, FALSE);
    KeReleaseMutex(&Q2qEngineLock, FALSE);
    if (!copy) {
        if (alloc && InterlockedIncrement(&Q2qExtPresentsSkipped) <= 4)
            q2q_extc_event("h4c_present_skipped_geometry_w_h_pitch", STATUS_NOT_SUPPORTED,
                ((ULONGLONG)aw << 48) | ((ULONGLONG)ah << 32) | ap);
        InterlockedExchange(&Q2qExtScanDone, seq);
        return;
    }
    if (known) { if (fence) (void)q2q_msm_wait_seqno(fence, q2q_msm_after_ms(100)); }
    else q2q_msm_wait_idle();
    if (!direct && known && !k->Clone && !Q2qExtAdoptOff) { /* h4r6e1 (E1): adoption, engine lock then scan lock as the copy thread */
        KeWaitForSingleObject(&Q2qEngineLock, Executive, KernelMode, FALSE, NULL);
        KeWaitForSingleObject(&Q2qDispScanLock, Executive, KernelMode, FALSE, NULL);
        if (Q2Q_EXT_CUR(k) == alloc && Q2Q_EXT_GEN(k) == gen) direct = q2q_ext_adopt(alloc, k->W, k->H, &pa);
        KeReleaseMutex(&Q2qDispScanLock, FALSE);
        KeReleaseMutex(&Q2qEngineLock, FALSE);
    }
    if (direct) {
        KeWaitForSingleObject(&Q2qDispScanLock, Executive, KernelMode, FALSE, NULL);
        if (!q2q_scan_witness_check(alloc)) direct = FALSE; /* h4r6e1: adoption known broken: this present is copied below */
        else if (Q2Q_EXT_CUR(k) == alloc && Q2Q_EXT_GEN(k) == gen && Q2qExtMdpLive && q2q_ext_point(k, pa, pitch)) {
            Q2qExtDirectAlloc = alloc; shown = TRUE;
            if (!k->Clone) q2q_e7_remember(alloc, gen, abo, pa, pitch); /* h4r6e7 */
        }
        KeReleaseMutex(&Q2qDispScanLock, FALSE);
        if (shown && InterlockedIncrement(&Q2qExtPresentsDirect) <= 4) q2q_extc_event("h4c_present_direct_pa_pitch", STATUS_SUCCESS, ((ULONGLONG)pa << 32) | pitch);
    }
    if (!direct && Q2qExtStage[k->Next]) { /* h4r6e1: also after a refused adoption */
        dst = Q2qExtStage[k->Next];
        for (y = 0; done && y < k->H; ) {                  /* bands of 120 rows: the scan lock is never held for a whole frame */
            y1 = y + 120U < k->H ? y + 120U : k->H;
            KeWaitForSingleObject(&Q2qDispScanLock, Executive, KernelMode, FALSE, NULL);
            if (Q2Q_EXT_CUR(k) != alloc || Q2Q_EXT_GEN(k) != gen || (pixels = q2q_wa_pixels(alloc)) == NULL) done = FALSE;
            else for (; y < y1; ++y) RtlCopyMemory(dst + (SIZE_T)y * row, pixels + (SIZE_T)y * pitch, row);
            KeReleaseMutex(&Q2qDispScanLock, FALSE);
        }
        if (done) {
            KeMemoryBarrier();
            KeWaitForSingleObject(&Q2qDispScanLock, Executive, KernelMode, FALSE, NULL);
            if (Q2qExtMdpLive && q2q_ext_point(k, Q2qExtStagePa[k->Next], row)) { Q2qExtDirectAlloc = NULL; shown = TRUE; }
            KeReleaseMutex(&Q2qDispScanLock, FALSE);
            if (shown) {
                if (InterlockedIncrement(&Q2qExtPresentsStaged) <= 4)
                    q2q_extc_event("h4c_present_staged_index_pa_srcpitch", STATUS_SUCCESS, ((ULONGLONG)k->Next << 56) | ((ULONGLONG)Q2qExtStagePa[k->Next] << 16) | (pitch & 0xffffU));
                if (Q2qExtStage[1]) k->Next ^= 1U;
            }
        }
    } else if (!direct && InterlockedIncrement(&Q2qExtPresentsSkipped) <= 4) q2q_extc_event("h4c_present_no_stage_not_contiguous", STATUS_NO_MEMORY, abo);
    InterlockedExchange(&Q2qExtScanDone, seq);
}

/* h4r6e11: opt-in test-only EDID loader from Parameters\Q2qExtSimEdid (128 or 256 bytes, checksum-verified).
 * Active only while Parameters\Q2qExtSim == 1 and no real DP HPD is up; never touches DP/PHY/MDP hardware. */
static BOOLEAN q2q_ext_sim_load(UCHAR edid[256], ULONG *len)
{
    UCHAR buf[sizeof(KEY_VALUE_PARTIAL_INFORMATION) + 256];
    PKEY_VALUE_PARTIAL_INFORMATION info = (PKEY_VALUE_PARTIAL_INFORMATION)buf;
    UNICODE_STRING path, name;
    OBJECT_ATTRIBUTES attributes;
    HANDLE key = NULL;
    ULONG got = 0, i, sum0 = 0, sum1 = 0;
    BOOLEAN ok = FALSE;
    *len = 0;
    RtlInitUnicodeString(&path, Q2Q_PORT_PARAMS_KEY);
    RtlInitUnicodeString(&name, L"Q2qExtSimEdid");
    InitializeObjectAttributes(&attributes, &path, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    if (!NT_SUCCESS(ZwOpenKey(&key, KEY_QUERY_VALUE, &attributes))) return FALSE;
    if (NT_SUCCESS(ZwQueryValueKey(key, &name, KeyValuePartialInformation, info, sizeof(buf), &got)) &&
        info->Type == REG_BINARY && (info->DataLength == 128U || info->DataLength == 256U)) {
        const UCHAR *d = info->Data;
        if (d[0] == 0x00 && d[1] == 0xFF && d[6] == 0xFF && d[7] == 0x00) {
            for (i = 0; i < 128U; ++i) sum0 += d[i];
            if ((sum0 & 0xFFU) == 0) {
                if (info->DataLength == 256U) {
                    for (i = 128U; i < 256U; ++i) sum1 += d[i];
                    if ((sum1 & 0xFFU) == 0) {
                        RtlCopyMemory(edid, d, 256U);
                        *len = 256U;
                        ok = TRUE;
                    }
                } else {
                    RtlCopyMemory(edid, d, 128U);
                    *len = 128U;
                    ok = TRUE;
                }
            }
        }
    }
    ZwClose(key);
    return ok;
}

static KSTART_ROUTINE q2q_ext_thread;
static VOID q2q_ext_thread(PVOID context)
{
    Q2Q_DPX_CLK_STATE clk;
    Q2Q_DPX_AUX_CTX aux;
    Q2Q_EXT_LINK *k = &Q2qExtLk;
    UCHAR dpcd[16], edid[128], sum, edid1[128]; /* h4r6e3: + block 1 */
    UCHAR dfp[16], br[16]; /* h4r6e4: DPCD 0x80 / 0x500 */
    BOOLEAN have1 = FALSE;
    ULONG values[4] = { 0, 0, 0, 0 }, waited, tries = 0, connects = 0, st8 = 0, hpd, pin = 0, ap, lanes = 0, i, upS;
    ULONG linkFails = 0, bad = 0, polls = 0, relinks = 0, statusRows = 0, rotFlips = 0; /* h4 rev 5: rotFlips */
    BOOLEAN auxClk = FALSE, up = FALSE, last = FALSE, first = TRUE, gaveUp = FALSE, want, sim = FALSE, simActive = FALSE;
    UCHAR simEdid[256];
    ULONG simLen = 0;
    LONG64 hpdAt = 0, now, nextPoll = 0, linkRetryAt = 0, lastCommit = 0, e5Pub = 0; /* h4r6e5: e5Pub */
    LARGE_INTEGER timeout;
    NTSTATUS st;
    UNREFERENCED_PARAMETER(context);
    RtlZeroMemory(k, sizeof(*k));
    q2q_dpx_sleep_us(15000000);                         /* after the display start has settled */
    q2q_ext_event("h4_ext_thread_start", STATUS_SUCCESS, (ULONG)Q2qExtOn);
    InterlockedExchange(&Q2qExtAdoptOff, q2q_dpx_param(L"Q2qExtAdoptOff") == 1 ? 1 : 0); /* h4r6e1: opt-out (1 = copy every frame) */
    InterlockedExchange(&Q2qExtHwOff, q2q_dpx_param(L"Q2qExtHwOff") == 1 ? 1 : 0); /* h4r6e2: 1 = software vsync */
    InterlockedExchange(&Q2qExtEdidModesOff, q2q_dpx_param(L"Q2qExtEdidModesOff") == 1 ? 1 : 0); /* h4r6e2: 1 = the h4 modes */
    InterlockedExchange(&Q2qExtRangeOff, q2q_dpx_param(L"Q2qExtRangeOff") == 1 ? 1 : 0); /* h4r6e3: 1 = ignore the EDID range limits */
    InterlockedExchange(&Q2qExtSynthOff, q2q_dpx_param(L"Q2qExtSynthOff") == 1 ? 1 : 0); /* h4r6e3: 1 = no added 1080p120 */
    InterlockedExchange(&Q2qE5FastOff, q2q_dpx_param(L"Q2qExtFastOff") == 1 ? 1 : 0); /* h4r6e5: 1 = the h4r6e4 hot-plug timings */
    InterlockedExchange(&Q2qE6Off, (LONG)(q2q_dpx_param(L"Q2qExtSyncOff") & 31U)); /* h4r6e8: bit 4 identity scaling only on target 2 */ /* h4r6e6: bit 0 no vsync lock, bit 1 no latch hold; h4r6e7: bit 2 no fast path, bit 3 priority 15 */
    KeSetPriorityThread(KeGetCurrentThread(), (Q2qE6Off & 8) ? 15 : 20); /* h4r6e2 (E3); h4r6e7: 20 */
    q2q_extc_event("h4e1_adopt_off_pool_count", STATUS_SUCCESS, ((ULONGLONG)(ULONG)Q2qExtAdoptOff << 32) | (ULONG)Q2qScanPoolCount);
    RtlZeroMemory(&aux, sizeof(aux));
    RtlZeroMemory(&clk, sizeof(clk));
    if (!q2q_dpx_clk_snapshot(&clk)) { q2q_ext_event("h4_ext_clk_gate_failed", STATUS_UNSUCCESSFUL, ((ULONGLONG)clk.Stage << 32) | clk.GccDispAhb); goto done; }
    auxClk = q2q_dpx_aux_clk(&clk, TRUE);
    if (!auxClk || !q2q_dpx_first_dp_read(&clk, values)) { q2q_ext_event("h4_ext_dp_read_failed", STATUS_UNSUCCESSFUL, auxClk ? 1U : 0U); goto done; }
    for (waited = 0; waited < 300 && Q2qDispOn && q2q_dpx_in(L"DpxRails") != 1; ++waited) q2q_dpx_sleep_us(2000000);
    if (q2q_dpx_in(L"DpxRails") != 1) { q2q_ext_event("h4_ext_rails_not_proven", STATUS_TIMEOUT, waited); goto done; }
    if (!q2q_dpx_first_qmp_read(&clk, TRUE, values)) { q2q_ext_event("h4_ext_qmp_gate_failed", STATUS_UNSUCCESSFUL, 0); goto done; }
    q2q_ext_event("h4_ext_poll_ready_waited", STATUS_SUCCESS, waited);
    while (Q2qDispOn) {
        now = (LONG64)KeQueryInterruptTime();
        if (now >= nextPoll) {
            nextPoll = now + ((!Q2qE5FastOff && !k->Up && !gaveUp && ((st8 >= 2 && st8 < 8) || (st8 == 8 && now - hpdAt < 100000000LL))) ?
                500000LL : 2500000LL);                  /* 250 ms; h4r6e5: 50 ms while the alt mode / link comes up */
            ++polls;
            st8 = q2q_dpx_param_at(Q2Q_LIVE_KEY, L"AltState");
            hpd = q2q_dpx_param_at(Q2Q_LIVE_KEY, L"AltHpd");
            pin = (q2q_dpx_param_at(Q2Q_LIVE_KEY, L"CcStatus0") >> 6) & 3U;
            ap = q2q_dpx_param_at(Q2Q_LIVE_KEY, L"AltPin");
            lanes = ap == 8 ? 2U : (ap == 4 || ap == 16) ? 4U : 0U;
            up = (BOOLEAN)(st8 == 8 && hpd == 1 && (pin == 1 || pin == 2) && lanes != 0);
            sim = (BOOLEAN)(!up && q2q_dpx_param(L"Q2qExtSim") == 1U); /* h4r6e11: opt-in test EDID simulator */
            if (up != last || first) {
                upS = (ULONG)(now / 10000000LL);
                q2q_ext_event("h4_ext_live_state_hpd_pin_altpin_up", STATUS_SUCCESS,
                    ((ULONGLONG)(st8 & 0xffU) << 40) | ((ULONGLONG)(hpd & 0xffU) << 32) | ((pin & 0xffU) << 24) | ((ap & 0xffU) << 16) | (up ? 1U : 0U));
                i = up ? 1U : 0U;
                q2q_dpx_out(L"ExtHpd", REG_DWORD, &i, sizeof(i));
                q2q_dpx_out(L"ExtHpdUp", REG_DWORD, &upS, sizeof(upS));
                last = up; first = FALSE; tries = 0; hpdAt = now;
                if (up) { InterlockedExchange(&Q2qE5THpd, q2q_e5_ms()); InterlockedExchange(&Q2qE5TEdid, 0); InterlockedExchange(&Q2qE5TLink, 0); /* h4r6e5 */
                    InterlockedExchange(&Q2qE5TTrained, 0); InterlockedExchange(&Q2qE5TStream, 0); InterlockedExchange(&Q2qE5TShown, 0); InterlockedExchange(&Q2qE5TFlip, 0); }
                if (!up) gaveUp = FALSE;                  /* h4 rev 2: a re-plug may connect again */
                linkFails = 0;                            /* h4 rev 3: a re-plug may train again */
            }
            /* h4 rev 2 (pdl13): 15 s after the path commit with no flip beyond the mode-change one, child 2 is reported
             * disconnected until the next re-plug. */
            if (!sim && !Q2qHpdOff[2] && Q2qExtPath && Q2qExtCommitAt && now - Q2qExtCommitAt >= 150000000LL && Q2qExtFlips - Q2qExtCommitFlips <= 1) {
                InterlockedExchange64(&Q2qExtCommitAt, 0);
                gaveUp = TRUE;
                q2q_ext_event("h4_ext_gave_up_no_flips_since_commit", STATUS_TIMEOUT, ((ULONGLONG)(ULONG)Q2qExtCommitFlips << 32) | (ULONG)Q2qExtFlips);
                q2q_hpd_indicate(2, FALSE);
                InterlockedExchange(&Q2qExtEdidOk, 0);
            }
            /* h4 rev 3: the link follows child 2 and the path of source 2; it goes down first, before any other AUX use */
            if (Q2qExtCommitAt && Q2qExtCommitAt != lastCommit) { lastCommit = Q2qExtCommitAt; linkFails = 0; }
            want = (BOOLEAN)(up && !gaveUp && !Q2qHpdOff[2] && Q2qExtEdidOk && (Q2qExtPath || Q2qExtClone)); /* h4 rev 5: or the clone */
            rotFlips = (Q2qExtClone && q2q_dpx_in(L"DpxRot") == 2) ? 0x6000U : 0U; /* h4 rev 5: 180 degrees inner = DMA0 FLIP_LR | FLIP_UD */
            if (k->Up && k->WantFlips != rotFlips) { k->WantFlips = rotFlips; k->Force = TRUE; }
            if (k->Up && (!want || k->W != Q2qExtW || k->H != Q2qExtH || k->Khz != q2q_ext_want_khz(k->W, k->H, k->Khz) || (!Q2qExtClone && k->ModeIdx != MAXULONG && k->ModeIdx != (ULONG)Q2qExtModeIdx))) q2q_ext_link_down(k, !want ? (up ? 2U : 3U) : 4U); /* h4r6e2/e10: + ModeIdx */
            if (now - e5Pub >= 10000000LL) { e5Pub = now; q2q_ext_live_publish(k); } /* h4r6e2; h4r6e5: once a second by time */
            if (polls % 40 == 0) q2q_ext_clone_summary(); /* h4 rev 4 */
            if (k->Up && polls % 40 == 0) {               /* every 10 s: the sink's own lane status, and the present counters */
                BOOLEAN ok = q2q_dpx_status(&k->L);
                if (ok && (!q2q_dpx_lanes_ok(&k->L, 0x7) || !(k->L.Status[2] & 0x01))) ok = FALSE;
                bad = ok ? 0U : bad + 1U;
                if (statusRows++ < 48 || !ok)
                    q2q_extc_event("h4c_up_sink_status_staged_direct", ok ? STATUS_SUCCESS : STATUS_UNSUCCESSFUL,
                        ((ULONGLONG)(*(ULONG UNALIGNED *)k->L.Status) << 32) | (((ULONG)Q2qExtPresentsStaged & 0xffffU) << 16) | ((ULONG)Q2qExtPresentsDirect & 0xffffU));
                if (statusRows <= 48) q2q_extc_event("h4e1_adopted_fails", STATUS_SUCCESS, ((ULONGLONG)(ULONG)Q2qExtAdopted << 32) | (ULONG)Q2qExtAdoptFails); /* h4r6e1 */
                if (bad >= 3 && relinks < 3) {
                    ++relinks;
                    q2q_ext_link_down(k, 5);
                    linkRetryAt = now + 10000000LL;
                }
            }
            if (up && !gaveUp && Q2qHpdOff[2] && !k->Up && tries < 3 && now - hpdAt >= (LONG64)tries * 20000000LL) {
                ++tries;
                RtlZeroMemory(&aux, sizeof(aux));
                if (q2q_dpx_aux_on(&aux, (BOOLEAN)(pin == 2))) {
                    st = q2q_dpx_read_dpcd_caps(&aux, dpcd);
                    if (NT_SUCCESS(st)) st = q2q_dpx_read_edid_block0(&aux, edid);
                    have1 = (BOOLEAN)(NT_SUCCESS(st) && edid[126] && NT_SUCCESS(q2q_ext_read_edid_block1(&aux, edid1))); /* h4r6e3 */
                    RtlZeroMemory(dfp, sizeof(dfp)); RtlZeroMemory(br, sizeof(br)); /* h4r6e4 */
                    if (NT_SUCCESS(st)) { (VOID)q2q_dpx_aux_xfer(&aux, TRUE, TRUE, 0x80, dfp, 16); (VOID)q2q_dpx_aux_xfer(&aux, TRUE, TRUE, 0x500, br, 12); }
                    q2q_dpx_aux_off(&aux);
                } else st = STATUS_DEVICE_NOT_READY;
                q2q_ext_event("h4_ext_edid_try_isr", st, ((ULONGLONG)tries << 32) | aux.LastIsr);
                if (NT_SUCCESS(st)) {
                    q2q_ext_event("h4_ext_dpcd_caps", STATUS_SUCCESS, *(ULONGLONG UNALIGNED *)dpcd);
                    q2q_ext_event("h4_ext_edid_id_ext", STATUS_SUCCESS, ((ULONGLONG)edid[8] << 40) | ((ULONGLONG)edid[9] << 32) | ((ULONG)edid[10] << 16) | ((ULONG)edid[11] << 8) | edid[126]);
                    edid[126] = have1 ? 1 : 0;            /* h4r6e3: block 0 + the first extension when it was read */
                    for (sum = 0, i = 0; i < 127; ++i) sum = (UCHAR)(sum + edid[i]);
                    edid[127] = (UCHAR)(0x100U - sum);
                    RtlCopyMemory(Q2qExtEdid, edid, sizeof(edid));
                    if (have1) RtlCopyMemory(Q2qExtEdid + 128, edid1, sizeof(edid1));
                    Q2qExtEdidLen = have1 ? 256U : 128U;
                    q2q_ext_event("h4e3_edid_block1_tag_rev_dtd", have1 ? STATUS_SUCCESS : STATUS_NOT_FOUND, have1 ? (((ULONG)edid1[0] << 16) | ((ULONG)edid1[1] << 8) | edid1[2]) : 0U);
                    q2q_ext_modes_from_edid(edid, have1 ? edid1 : NULL, dpcd, lanes ? lanes : 2U); /* h4r6e3 */
                    q2q_ext_event("h4e4_dfp_caps_0_7", STATUS_SUCCESS, *(ULONGLONG UNALIGNED *)dfp); /* h4r6e4 */
                    q2q_ext_event("h4e4_dfp_caps_8_15", STATUS_SUCCESS, *(ULONGLONG UNALIGNED *)(dfp + 8));
                    q2q_ext_event("h4e4_branch_oui_id_0_7", STATUS_SUCCESS, *(ULONGLONG UNALIGNED *)br);
                    q2q_ext_event("h4e4_branch_8_11", STATUS_SUCCESS, *(ULONG UNALIGNED *)(br + 8));
                    q2q_dpx_out(L"ExtDfpCaps", REG_BINARY, dfp, 16);
                    q2q_dpx_out(L"ExtBranch", REG_BINARY, br, 12);
                    q2q_dpx_out(L"ExtEdid", REG_BINARY, edid, sizeof(edid));
                    KeMemoryBarrier();
                    InterlockedExchange(&Q2qExtEdidOk, 1);
                    ++connects;
                    q2q_dpx_out(L"ExtConnects", REG_DWORD, &connects, sizeof(connects));
                    InterlockedExchange(&Q2qE5TEdid, q2q_e5_ms()); /* h4r6e5 */
                    q2q_hpd_indicate(2, TRUE);
                }
            }
            if (sim && Q2qHpdOff[2] && !k->Up) { /* h4r6e11: opt-in test EDID hot-plug without DP/PHY/MDP access */
                static const UCHAR simDpcd[16] = { 0x14, 0x14, 0xC2, 0x01, 0x00, 0x15, 0x01, 0x81, 0, 0, 0, 0, 0, 0, 0, 0 };
                if (q2q_ext_sim_load(simEdid, &simLen)) {
                    RtlCopyMemory(Q2qExtEdid, simEdid, simLen);
                    Q2qExtEdidLen = simLen;
                    q2q_ext_modes_from_edid(simEdid, simLen == 256U ? simEdid + 128 : NULL, simDpcd, 2U);
                    KeMemoryBarrier();
                    InterlockedExchange(&Q2qExtEdidOk, 1);
                    simActive = TRUE;
                    q2q_ext_event("h4e11_sim_connected_len", STATUS_SUCCESS, simLen);
                    q2q_hpd_indicate(2, TRUE);
                }
            }
            if ((!up && !sim && !Q2qHpdOff[2]) || (up && simActive)) {
                q2q_hpd_indicate(2, FALSE);
                InterlockedExchange(&Q2qExtEdidOk, 0);
                simActive = FALSE;
            }
            if (want && !k->Up && linkFails < 3 && now >= linkRetryAt) {
                if (!q2q_ext_link_up(k, pin, lanes)) { ++linkFails; linkRetryAt = now + 30000000LL; }
                else { bad = 0; k->WantFlips = rotFlips; } /* h4 rev 5 */
                q2q_dpx_out(L"ExtLinkStage", REG_DWORD, &k->Stage, sizeof(ULONG));
                nextPoll = (LONG64)KeQueryInterruptTime() + 2500000LL;
            }
        }
        if (k->Up) q2q_ext_present(k);
        else InterlockedExchange(&Q2qExtScanDone, Q2qExtScanSeq);
        now = (LONG64)KeQueryInterruptTime();
        timeout.QuadPart = -(nextPoll > now ? nextPoll - now : 10000LL);
        (VOID)KeWaitForSingleObject(&Q2qExtKick, Executive, KernelMode, FALSE, &timeout);
    }
    if (k->Up || k->AuxOn) q2q_ext_link_down(k, 6);
done:
    if (auxClk) (VOID)q2q_dpx_aux_clk(&clk, FALSE);
    q2q_ext_event("h4_ext_thread_done_connects", STATUS_SUCCESS, connects);
    InterlockedExchange(&Q2qExtThreadAlive, 0);
    KeSetEvent(&Q2qExtExited, IO_NO_INCREMENT, FALSE);
    PsTerminateSystemThread(STATUS_SUCCESS);
}

/* Display start, DpxChild 2 only. Exclusive with the DpxTrial thread (the same Q2qDpxStarted flag). h4 rev 3: the kick and exit
 * events and the two own contiguous buffers for copied flips (8 MB each, below 4 GiB, kept for the boot). */
static VOID q2q_ext_start(VOID)
{
    OBJECT_ATTRIBUTES attributes;
    HANDLE thread = NULL;
    NTSTATUS status;
    ULONG i;
    if (InterlockedCompareExchange(&Q2qDpxStarted, 1, 0) != 0) { q2q_ext_event("h4_ext_thread_refused_trial_running", STATUS_DEVICE_BUSY, 0); return; }
    KeInitializeEvent(&Q2qExtKick, SynchronizationEvent, FALSE);
    KeInitializeEvent(&Q2qExtExited, NotificationEvent, FALSE);
    for (i = 0; i < 2; ++i) {
        Q2qExtStage[i] = (PUCHAR)q2q_scan_contig_alloc(Q2Q_EXT_STAGE_BYTES, &Q2qExtStagePa[i]);
        if (Q2qExtStage[i]) RtlZeroMemory(Q2qExtStage[i], Q2Q_EXT_STAGE_BYTES);
    }
    q2q_scan_pool_add(Q2Q_EXT_POOL_WANT, 3); /* h4r6e1: three scan pool entries for source-2 primaries (adoption) */
    q2q_extc_event("h4c_stage_pa0_pa1", Q2qExtStage[0] ? STATUS_SUCCESS : STATUS_NO_MEMORY, ((ULONGLONG)Q2qExtStagePa[0] << 32) | Q2qExtStagePa[1]);
    InterlockedExchange(&Q2qExtKickReady, 1);
    InitializeObjectAttributes(&attributes, NULL, OBJ_KERNEL_HANDLE, NULL, NULL);
    InterlockedExchange(&Q2qExtThreadAlive, 1);
    status = PsCreateSystemThread(&thread, THREAD_ALL_ACCESS, &attributes, NULL, NULL, q2q_ext_thread, NULL);
    if (NT_SUCCESS(status)) ZwClose(thread);
    else { InterlockedExchange(&Q2qExtThreadAlive, 0); q2q_ext_event("h4_ext_thread_create_failed", status, 0); }
}

static VOID q2q_panel_reason(ULONG target, LONG reason, BOOLEAN set)
{
    if (target > 1) return;
    if (set) InterlockedOr(&Q2qPanelWantOff[target], reason);
    else InterlockedAnd(&Q2qPanelWantOff[target], ~reason);
    q2q_panel_apply(target);
    if (reason & 12) q2q_hpd_apply(); /* wddm131: fold (8) / cover case (4) */
}

static volatile LONG Q2qSetPowerEvents;
static VOID q2q_panel_monitor_power(ULONG uid, DEVICE_POWER_STATE state)
{
    if (InterlockedIncrement(&Q2qSetPowerEvents) <= 64)
        q2q_wddm_event("wddm117_set_power_state_uid_state", STATUS_SUCCESS, ((ULONGLONG)uid << 32) | (ULONG)state);
    if (uid <= 1) q2q_panel_reason(uid, 1, state != PowerDeviceD0);
}

static volatile LONG Q2qDispFormatRows; /* wddm119 */
static volatile LONG Q2qPathPowerEvents; /* wddm132 */
static VOID q2q_path_power(ULONG source, BOOLEAN off)
{
    LONG mapped = (source < 3U) ? Q2qSrcTarget[source] : -1; /* h4r6e11: map active VidPnSourceId -> internal target */
    ULONG t;
    for (t = 0; t <= 1; ++t) {
        if (source != D3DDDI_ID_ALL && mapped != (LONG)t) continue;
        if (InterlockedIncrement(&Q2qPathPowerEvents) <= 64)
            q2q_wddm_event("wddm132_path_power_source_off", STATUS_SUCCESS,
                ((ULONGLONG)(KeQueryInterruptTime() / 10000000ULL) << 32) | (t << 8) | (off ? 1U : 0U));
        q2q_panel_reason(t, 16, off);
    }
}

static NTSTATUS APIENTRY q2q_disp_commit_vidpn(IN_CONST_HANDLE adapter, IN_CONST_PDXGKARG_COMMITVIDPN_CONST arguments)
{
    const DXGK_VIDPN_INTERFACE *vidpn = NULL;
    const DXGK_VIDPNTOPOLOGY_INTERFACE *topologyInterface = NULL;
    D3DKMDT_HVIDPNTOPOLOGY topology = 0;
    D3DKMDT_HVIDPNSOURCEMODESET sourceSet = 0;
    const DXGK_VIDPNSOURCEMODESET_INTERFACE *sourceInterface = NULL;
    const D3DKMDT_VIDPN_SOURCE_MODE *pinned = NULL;
    SIZE_T paths = 0;
    LONG topoSrcTgt[3] = { -1, -1, -1 }, topoTgtSrc[3] = { -1, -1, -1 }, affTgt = -1; /* h4r6e11 */
    BOOLEAN has00 = FALSE, has02 = FALSE, clone = FALSE, extCommitted = FALSE, extTornDown = FALSE;
    NTSTATUS status;
    UNREFERENCED_PARAMETER(adapter);
    if (Q2qExtOn && InterlockedIncrement(&Q2qExtCommitIn) <= 200) /* h4r6e4: every entry, before any early return */
        q2q_wddm_event("h4e4_commit_in_source_flags_primary", STATUS_SUCCESS, ((ULONGLONG)(arguments->AffectedVidPnSourceId & 0xffU) << 40) |
            ((ULONGLONG)(arguments->hPrimaryAllocation ? 1U : 0U) << 32) | (ULONG)arguments->Flags.PathPowerTransition | ((ULONG)arguments->Flags.PathPoweredOff << 1));
    if (arguments->Flags.PathPowerTransition) { /* wddm132: monitor power off/on of a path */
        q2q_path_power(arguments->AffectedVidPnSourceId, arguments->Flags.PathPoweredOff ? TRUE : FALSE);
        if (arguments->Flags.PathPoweredOff) return STATUS_SUCCESS;
    }
    if (arguments->Flags.PathPoweredOff) return STATUS_SUCCESS;
    status = Q2qWddmDxgk.DxgkCbQueryVidPnInterface(arguments->hFunctionalVidPn, DXGK_VIDPN_INTERFACE_VERSION_V1, &vidpn);
    if (NT_SUCCESS(status)) status = vidpn->pfnGetTopology(arguments->hFunctionalVidPn, &topology, &topologyInterface);
    if (NT_SUCCESS(status)) status = topologyInterface->pfnGetNumPaths(topology, &paths);
    if (NT_SUCCESS(status) && paths) { /* h4r6e11: walk hFunctionalVidPn once to map every source <-> target */
        const D3DKMDT_VIDPN_PRESENT_PATH *tp = NULL, *tn = NULL;
        NTSTATUS ts = topologyInterface->pfnAcquireFirstPathInfo(topology, &tp);
        while (ts == STATUS_SUCCESS && tp) {
            if (tp->VidPnSourceId == 0 && tp->VidPnTargetId == 0) has00 = TRUE;
            if (tp->VidPnSourceId == 0 && tp->VidPnTargetId == 2) has02 = TRUE;
            if (tp->VidPnSourceId < 3U && tp->VidPnTargetId < 3U) {
                if (topoSrcTgt[tp->VidPnSourceId] < 0 || tp->VidPnTargetId == 0) topoSrcTgt[tp->VidPnSourceId] = (LONG)tp->VidPnTargetId;
                topoTgtSrc[tp->VidPnTargetId] = (LONG)tp->VidPnSourceId;
            }
            ts = topologyInterface->pfnAcquireNextPathInfo(topology, tp, &tn);
            topologyInterface->pfnReleasePathInfo(topology, tp);
            tp = ts == STATUS_SUCCESS ? tn : NULL;
        }
        if (tp) topologyInterface->pfnReleasePathInfo(topology, tp);
        clone = (BOOLEAN)(has00 && has02 && Q2qExtOn == 2);
        if (arguments->AffectedVidPnSourceId < 3U) affTgt = topoSrcTgt[arguments->AffectedVidPnSourceId];
        status = vidpn->pfnAcquireSourceModeSet(arguments->hFunctionalVidPn, arguments->AffectedVidPnSourceId,
            &sourceSet, &sourceInterface);
        if (NT_SUCCESS(status)) status = sourceInterface->pfnAcquirePinnedModeInfo(sourceSet, &pinned);
    }
    if (NT_SUCCESS(status) && paths && affTgt == 0) {   /* wddm64/h4r6e11: target 0 sets inner rate */
        D3DKMDT_HVIDPNTARGETMODESET targetSet = 0;
        const DXGK_VIDPNTARGETMODESET_INTERFACE *targetInterface = NULL;
        const D3DKMDT_VIDPN_TARGET_MODE *targetPinned = NULL;
        ULONG rate = 0;
        NTSTATUS rateStatus = vidpn->pfnAcquireTargetModeSet(arguments->hFunctionalVidPn, 0, &targetSet, &targetInterface);
        if (NT_SUCCESS(rateStatus)) rateStatus = targetInterface->pfnAcquirePinnedModeInfo(targetSet, &targetPinned);
        if (NT_SUCCESS(rateStatus) && targetPinned) {
            ULONG num = targetPinned->VideoSignalInfo.VSyncFreq.Numerator;
            ULONG den = targetPinned->VideoSignalInfo.VSyncFreq.Denominator;
            rate = den ? (num + den / 2) / den : 0;
            if (rate == 60 || rate == 120) InterlockedExchange(&Q2qDispRefreshNow, (LONG)rate);
            targetInterface->pfnReleaseModeInfo(targetSet, targetPinned);
        }
        if (targetSet) vidpn->pfnReleaseTargetModeSet(arguments->hFunctionalVidPn, targetSet);
        if (InterlockedIncrement(&Q2qDispCommitRows) <= 32)
            q2q_wddm_event("wddm64_commit_refresh_pinned_now", rateStatus,
                ((ULONGLONG)rate << 32) | (ULONG)Q2qDispRefreshNow);
    }
    if (NT_SUCCESS(status) && paths && affTgt == 1 && Q2qCovOn) { /* wddm88/h4r6e11: target 1 sets cover rate */
        D3DKMDT_HVIDPNTARGETMODESET targetSet = 0;
        const DXGK_VIDPNTARGETMODESET_INTERFACE *targetInterface = NULL;
        const D3DKMDT_VIDPN_TARGET_MODE *targetPinned = NULL;
        ULONG rate = 0;
        NTSTATUS rateStatus = vidpn->pfnAcquireTargetModeSet(arguments->hFunctionalVidPn, 1, &targetSet, &targetInterface);
        if (NT_SUCCESS(rateStatus)) rateStatus = targetInterface->pfnAcquirePinnedModeInfo(targetSet, &targetPinned);
        if (NT_SUCCESS(rateStatus) && targetPinned) {
            ULONG num = targetPinned->VideoSignalInfo.VSyncFreq.Numerator;
            ULONG den = targetPinned->VideoSignalInfo.VSyncFreq.Denominator;
            rate = den ? (num + den / 2) / den : 0;
            if (rate == 60 || rate == 120) InterlockedExchange(&Q2qCovRefreshNow, (LONG)rate);
            targetInterface->pfnReleaseModeInfo(targetSet, targetPinned);
        }
        if (targetSet) vidpn->pfnReleaseTargetModeSet(arguments->hFunctionalVidPn, targetSet);
        if (InterlockedIncrement(&Q2qDispCommitRows) <= 32)
            q2q_wddm_event("wddm88_commit_cover_refresh_pinned_now", rateStatus,
                ((ULONGLONG)rate << 32) | (ULONG)Q2qCovRefreshNow);
    }
    if (NT_SUCCESS(status) && Q2qExtOn == 2 && ((clone && arguments->AffectedVidPnSourceId == 0) || (!clone && Q2qExtClone))) { /* h4 rev 5 / h4r6e11 */
        BOOLEAN doClone = (BOOLEAN)(clone && paths && pinned && arguments->AffectedVidPnSourceId == 0), sized = FALSE;
        ULONG cw = 0, ch = 0;
        if (doClone) {
            q2q_ext_pinned(vidpn, arguments->hFunctionalVidPn, TRUE, 0, &cw, &ch);
            sized = (BOOLEAN)(cw == (ULONG)pinned->Format.Graphics.PrimSurfSize.cx && ch == (ULONG)pinned->Format.Graphics.PrimSurfSize.cy &&
                ((cw == 1920 && ch == 1080) || (cw == 640 && ch == 480)));
            if (sized) { Q2qExtW = cw; Q2qExtH = ch; q2q_ext_commit_mode(vidpn, arguments->hFunctionalVidPn, cw, ch); } /* h4r6e2 */
        }
        if ((LONG)(doClone && sized) != Q2qExtClone) {
            InterlockedExchange(&Q2qExtClone, (doClone && sized) ? 1 : 0);
            InterlockedIncrement(&Q2qExtScanSeq);
            if (Q2qExtKickReady) KeSetEvent(&Q2qExtKick, IO_NO_INCREMENT, FALSE);
        }
        if (InterlockedIncrement(&Q2qExtCloneRows5) <= 64)
            q2q_wddm_event("h4_ext_clone_commit_flag_w_h", sized || !doClone ? STATUS_SUCCESS : STATUS_NOT_SUPPORTED,
                ((ULONGLONG)(doClone ? 1U : 0U) << 60) | ((ULONGLONG)(sized ? 1U : 0U) << 56) | ((ULONGLONG)(cw & 0xfffU) << 44) | ((ULONGLONG)(ch & 0xfffU) << 32) |
                (pinned ? ((((ULONG)pinned->Format.Graphics.PrimSurfSize.cx & 0xffffU) << 16) | ((ULONG)pinned->Format.Graphics.PrimSurfSize.cy & 0xffffU)) : 0U));
    }
    if (NT_SUCCESS(status)) {
        ULONG u;
        KeWaitForSingleObject(&Q2qDispScanLock, Executive, KernelMode, FALSE, NULL);
        if (arguments->AffectedVidPnSourceId < 3U) { /* h4r6e11: maintain injective source -> target map across multi-call CommitVidPn */
            if (affTgt >= 0) {
                for (u = 0; u < 3U; ++u)
                    if (u != arguments->AffectedVidPnSourceId && Q2qSrcTarget[u] == affTgt) Q2qSrcTarget[u] = -1;
            }
            Q2qSrcTarget[arguments->AffectedVidPnSourceId] = pinned ? affTgt : -1;
        }
        if (affTgt == 2 && pinned && Q2qExtOn) { /* h4r6e11: target 2 committed on any VidPnSourceId */
            Q2qExtW = (ULONG)pinned->Format.Graphics.PrimSurfSize.cx;
            Q2qExtH = (ULONG)pinned->Format.Graphics.PrimSurfSize.cy;
            q2q_ext_commit_mode(vidpn, arguments->hFunctionalVidPn, Q2qExtW, Q2qExtH); /* h4r6e2/e10 */
            if (arguments->hPrimaryAllocation) { /* h4 rev 3: a new generation and a present for q2q_ext_thread */
                Q2qExtScanCur = (Q2Q_WA_ALLOC *)arguments->hPrimaryAllocation;
                InterlockedIncrement(&Q2qExtGen);
                InterlockedIncrement(&Q2qExtScanSeq);
            }
            if (!Q2qExtPath) {
                Q2qExtNextVsync = (LONG64)KeQueryInterruptTime() + Q2Q_EXT_PERIOD;
                InterlockedExchange(&Q2qExtCommitFlips, Q2qExtFlips); /* h4 rev 2: the no-flip safety net of q2q_ext_thread */
                InterlockedExchange64(&Q2qExtCommitAt, (LONG64)KeQueryInterruptTime());
            }
            InterlockedExchange(&Q2qExtPath, 1);
            extCommitted = TRUE;
        } else if (affTgt == 1 && Q2qCovOn) { /* wddm74/h4r6e11: target 1 committed on any VidPnSourceId */
            if (!pinned) Q2qCovScanCur = NULL;
            else if (arguments->hPrimaryAllocation) Q2qCovScanCur = (Q2Q_WA_ALLOC *)arguments->hPrimaryAllocation;
            InterlockedIncrement(&Q2qCovGen);
        } else if (affTgt == 0) { /* wddm16/122/h4r6e11: target 0 committed on any VidPnSourceId */
            if (pinned && Q2qDispFb && (pinned->Format.Graphics.PrimSurfSize.cx != Q2qDispPost.Width ||
                    pinned->Format.Graphics.PrimSurfSize.cy != Q2qDispPost.Height)) { /* wddm122: centered: black borders */
                q2q_scan_restore();
                RtlZeroMemory(Q2qDispFb, (SIZE_T)Q2qDispPost.Pitch * Q2qDispPost.Height);
                q2q_wddm_event("wddm122_commit_centered_source_size", STATUS_SUCCESS,
                    ((ULONGLONG)(pinned->Format.Graphics.PrimSurfSize.cx & 0xffff) << 16) |
                    (pinned->Format.Graphics.PrimSurfSize.cy & 0xffff));
            }
            if (!pinned) Q2qDispScanCur = NULL;
            else if (arguments->hPrimaryAllocation) Q2qDispScanCur = (Q2Q_WA_ALLOC *)arguments->hPrimaryAllocation;
        }
        /* h4r6e11: tear down a target ONLY when no source in hFunctionalVidPn drives it (order-independent across multi-source commits) */
        if (topoTgtSrc[0] < 0 && Q2qDispScanCur) Q2qDispScanCur = NULL;
        if (Q2qCovOn && topoTgtSrc[1] < 0 && Q2qCovScanCur) { Q2qCovScanCur = NULL; InterlockedIncrement(&Q2qCovGen); }
        if (Q2qExtOn && (topoTgtSrc[2] < 0 || clone) && (Q2qExtPath || Q2qExtScanCur)) {
            Q2qExtScanCur = NULL;
            InterlockedIncrement(&Q2qExtGen);
            InterlockedExchange(&Q2qExtPath, 0);
            InterlockedExchange(&Q2qExtFlipPending, 0);
            extTornDown = TRUE;
        }
        KeReleaseMutex(&Q2qDispScanLock, FALSE);
        if (affTgt == 0) {
            InterlockedIncrement(&Q2qDispScanSeq);
            if (Q2qExtClone) InterlockedIncrement(&Q2qExtScanSeq); /* h4 rev 5 */
        } else if (affTgt == 1 && Q2qCovOn) {
            InterlockedIncrement(&Q2qCovScanSeq);
        }
        if (extCommitted || extTornDown) {
            if (Q2qExtKickReady) KeSetEvent(&Q2qExtKick, IO_NO_INCREMENT, FALSE);
            q2q_ext_event("h4_ext_commit_path_primary_w_h", STATUS_SUCCESS, ((ULONGLONG)(extCommitted ? 1U : 0U) << 48) |
                ((ULONGLONG)(arguments->hPrimaryAllocation ? 1U : 0U) << 40) | ((Q2qExtW & 0xffffU) << 16) | (Q2qExtH & 0xffffU));
        }
    }
    if (Q2qExtOn && !NT_SUCCESS(status) && InterlockedIncrement(&Q2qExtRefCommit) <= 64) /* h4 rev 3; h4 rev 4: own cap */
        q2q_wddm_event("h4_ext_commit_failed_source_paths", status, ((ULONGLONG)arguments->AffectedVidPnSourceId << 32) | (ULONG)paths);
    if (Q2qExtOn && InterlockedIncrement(&Q2qExtCommitRows) <= 48) /* h4 rev 4/e11: source, paths, affTgt, pinned size */
        q2q_wddm_event("h4_ext_commit_source_paths_pinned_w_h", status, ((ULONGLONG)(arguments->AffectedVidPnSourceId & 0xffU) << 56) |
            ((ULONGLONG)((ULONG)paths & 0xffU) << 48) | ((ULONGLONG)((ULONG)(affTgt & 0xff)) << 40) |
            ((ULONGLONG)(pinned ? pinned->Format.Graphics.PrimSurfSize.cx & 0xffff : 0) << 16) |
            (pinned ? pinned->Format.Graphics.PrimSurfSize.cy & 0xffff : 0));
    q2q_disp_event(9, "wddm16_commit_vidpn", status,
        ((ULONGLONG)(ULONG)paths << 48) | ((ULONGLONG)(arguments->hPrimaryAllocation ? 1 : 0) << 40) |
        ((ULONGLONG)(pinned ? pinned->Format.Graphics.PrimSurfSize.cx & 0xffff : 0) << 16) |
        (pinned ? pinned->Format.Graphics.PrimSurfSize.cy & 0xffff : 0));
    if (pinned && InterlockedIncrement(&Q2qDispFormatRows) <= 32) /* wddm119 */
        q2q_wddm_event("wddm119_commit_pinned_source_format", STATUS_SUCCESS,
            ((ULONGLONG)arguments->AffectedVidPnSourceId << 32) | (ULONG)pinned->Format.Graphics.PixelFormat);
    if (NT_SUCCESS(status)) { /* wddm115/h4r6e11: panel reason 2 follows whether target 0/1 has any path in hFunctionalVidPn */
        static volatile LONG commitPathEvents; /* wddm133 */
        if ((affTgt == 0 || affTgt == 1 || !pinned) && InterlockedIncrement(&commitPathEvents) <= 192)
            q2q_wddm_event("wddm133_commit_source_path", STATUS_SUCCESS,
                ((ULONGLONG)(KeQueryInterruptTime() / 10000000ULL) << 32) |
                (((affTgt >= 0 ? (ULONG)affTgt : arguments->AffectedVidPnSourceId) & 0xffU) << 8) | (pinned ? 1U : 0U));
        q2q_panel_reason(0, 2, topoTgtSrc[0] < 0);
        if (Q2qCovOn) q2q_panel_reason(1, 2, topoTgtSrc[1] < 0);
        if (affTgt == 1 && pinned) { /* h4r6cv */
            InterlockedExchange(&Q2qCvFlipMs, 0);
            InterlockedExchange(&Q2qCvCommitMs, (LONG)(KeQueryInterruptTime() / 10000ULL));
        }
    }
    if (pinned) sourceInterface->pfnReleaseModeInfo(sourceSet, pinned);
    if (sourceSet) vidpn->pfnReleaseSourceModeSet(arguments->hFunctionalVidPn, sourceSet);
    return status;
}

/* May run at device interrupt level: plain stores only; the timer does the rest. */
/* h4r6e5: present cadence of a source: the interval since its previous flip in vsync periods (1, 2, >= 3; only below 100 ms, i.e.
 * while something moves) and, when ph is given, the flip's phase in the frame (quarters after the last frame start). Any IRQL. */
static VOID q2q_e5_cadence(volatile LONG *pi, volatile LONG64 *last, LONG64 period, LONG64 now, volatile LONG *ph, LONG64 vs)
{
    LONG64 d = now - *last;
    *last = now;
    if (period <= 0) return;
    if (d > 0 && d < 1000000LL) {
        LONG64 k = (d + period / 2) / period;
        InterlockedIncrement(&pi[k <= 1 ? 0 : k == 2 ? 1 : 2]);
    }
    if (ph && vs > 0 && now >= vs) {
        LONG64 q = ((now - vs) % period) * 4 / period;
        InterlockedIncrement(&ph[q < 0 ? 0 : q > 3 ? 3 : q]);
    }
}

static NTSTATUS APIENTRY q2q_disp_set_source_address(IN_CONST_HANDLE adapter,
    IN_CONST_PDXGKARG_SETVIDPNSOURCEADDRESS arguments)
{
    LONG tgt = (arguments->VidPnSourceId < 3U) ? Q2qSrcTarget[arguments->VidPnSourceId] : -1; /* h4r6e11 */
    UNREFERENCED_PARAMETER(adapter);
    if (tgt == 2 && Q2qExtOn) { /* h4/h4r6e11: recorded, completed at the target 2 vsync tick */
        Q2qExtScanCur = (Q2Q_WA_ALLOC *)arguments->hAllocation;
        Q2qExtScanPa = arguments->PrimaryAddress;
        Q2qExtFlipAt = (LONG64)KeQueryInterruptTime(); /* h4r6e2: flip latency */
        q2q_e5_cadence(Q2qE5ExtPi, &Q2qE5ExtLastFlip, Q2Q_EXT_PERIOD, Q2qExtFlipAt, Q2qE5ExtPh, Q2qExtLastVsync); /* h4r6e5 */
        InterlockedIncrement(&Q2qExtScanSeq); /* h4 rev 3: q2q_ext_thread points DMA0 at it (the tick kicks it) */
        InterlockedExchange(&Q2qExtFlipPending, 1);
        if (InterlockedIncrement(&Q2qExtFlips) <= 6)
            q2q_ext_event("h4_ext_set_source_address_flags_seg_pa", STATUS_SUCCESS,
                ((ULONGLONG)arguments->Flags.Value << 48) | ((ULONGLONG)(arguments->PrimarySegment & 0xff) << 40) |
                ((ULONGLONG)arguments->PrimaryAddress.QuadPart & 0xffffffffffULL));
        return STATUS_SUCCESS;
    }
    if (tgt == 1 && Q2qCovOn) { /* wddm74/h4r6e11 */
        Q2qCovScanCur = (Q2Q_WA_ALLOC *)arguments->hAllocation;
        Q2qCovScanPa = arguments->PrimaryAddress;
        InterlockedIncrement(&Q2qCovScanSeq);
        InterlockedExchange(&Q2qCovFlipPending, 1);
        InterlockedIncrement(&Q2qCovFlips);
        if (!Q2qCvFlipMs) InterlockedCompareExchange(&Q2qCvFlipMs, (LONG)(KeQueryInterruptTime() / 10000ULL) | 1, 0); /* h4r6cv */
        return STATUS_SUCCESS;
    }
    if (tgt != 0) return STATUS_SUCCESS; /* h4r6e11: unmapped source */
    Q2qDispScanCur = (Q2Q_WA_ALLOC *)arguments->hAllocation;
    Q2qDispScanPa = arguments->PrimaryAddress;
    InterlockedIncrement(&Q2qDispScanSeq);
    if (Q2qExtClone) InterlockedIncrement(&Q2qExtScanSeq); /* h4 rev 5: q2q_ext_thread shows it on the external too */
    InterlockedExchange(&Q2qDispFlipPending, 1);
    InterlockedIncrement(&Q2qDispFlips);
    q2q_e5_cadence(Q2qE5IntPi, &Q2qE5IntLastFlip, Q2Q_DISP_PERIOD, (LONG64)KeQueryInterruptTime(), NULL, 0); /* h4r6e5 */
    q2q_disp_event(10, "wddm16_set_vidpn_source_address", STATUS_SUCCESS,
        ((ULONGLONG)arguments->Flags.Value << 48) | ((ULONGLONG)(arguments->PrimarySegment & 0xff) << 40) |
        ((ULONGLONG)arguments->PrimaryAddress.QuadPart & 0xffffffffffULL));
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY q2q_disp_set_source_visibility(IN_CONST_HANDLE adapter,
    IN_CONST_PDXGKARG_SETVIDPNSOURCEVISIBILITY arguments)
{
    LONG tgt = (arguments->VidPnSourceId < 3U) ? Q2qSrcTarget[arguments->VidPnSourceId] : -1; /* h4r6e11 */
    UNREFERENCED_PARAMETER(adapter);
    if (tgt == 2 && Q2qExtOn) { /* h4/h4r6e11 */
        InterlockedExchange(&Q2qExtVisible, arguments->Visible ? 1 : 0);
        if (arguments->Visible) InterlockedIncrement(&Q2qExtScanSeq); /* h4 rev 3 */
    } else if (tgt == 1 && Q2qCovOn) { /* wddm74/h4r6e11 */
        InterlockedExchange(&Q2qCovVisible, arguments->Visible ? 1 : 0);
        if (arguments->Visible) InterlockedIncrement(&Q2qCovScanSeq);
    } else if (tgt == 0) {
        InterlockedExchange(&Q2qDispVisible, arguments->Visible ? 1 : 0);
        if (arguments->Visible) InterlockedIncrement(&Q2qDispScanSeq);
        if (arguments->Visible && Q2qExtClone) InterlockedIncrement(&Q2qExtScanSeq); /* h4 rev 5 */
    }
    q2q_disp_event(11, "wddm16_set_vidpn_source_visibility", STATUS_SUCCESS,
        ((ULONGLONG)arguments->VidPnSourceId << 32) | (arguments->Visible ? 1 : 0));
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY q2q_disp_is_supported_vidpn(IN_CONST_HANDLE adapter, INOUT_PDXGKARG_ISSUPPORTEDVIDPN arguments)
{
    const DXGK_VIDPN_INTERFACE *vidpn = NULL;
    const DXGK_VIDPNTOPOLOGY_INTERFACE *topologyInterface = NULL;
    D3DKMDT_HVIDPNTOPOLOGY topology = 0;
    const D3DKMDT_VIDPN_PRESENT_PATH *path = NULL, *next = NULL;
    NTSTATUS status;
    BOOLEAN supported = TRUE;
    ULONG maxId = Q2qExtOn == 2 ? 2U : Q2qCovOn ? 1U : 0U; /* h4r6e11: Display.dll compacts active VidPnSourceIds to 0..N-1 */
    ULONG tgtMask = 0, srcTargets[3] = { 0, 0, 0 }, s;
    ULONGLONG plist = 0; /* h4 rev 3: byte n = source << 4 | target of path n */
    ULONG npaths = 0;
    UNREFERENCED_PARAMETER(adapter);
    /* h4r6e11: any 1-to-1 bijection of sources <= maxId to targets <= maxId, plus {0->0, 0->2} clone */
    status = arguments->hDesiredVidPn ? Q2qWddmDxgk.DxgkCbQueryVidPnInterface(arguments->hDesiredVidPn,
        DXGK_VIDPN_INTERFACE_VERSION_V1, &vidpn) : STATUS_SUCCESS;
    if (NT_SUCCESS(status) && vidpn) status = vidpn->pfnGetTopology(arguments->hDesiredVidPn, &topology, &topologyInterface);
    if (NT_SUCCESS(status) && topologyInterface) {
        status = topologyInterface->pfnAcquireFirstPathInfo(topology, &path);
        while (status == STATUS_SUCCESS && path) {
            if (path->VidPnSourceId > maxId || path->VidPnTargetId > maxId) supported = FALSE;
            else {
                if (tgtMask & (1U << path->VidPnTargetId)) supported = FALSE;
                tgtMask |= (1U << path->VidPnTargetId);
                srcTargets[path->VidPnSourceId] |= (1U << path->VidPnTargetId);
            }
            if (npaths < 7) plist |= (ULONGLONG)(((path->VidPnSourceId & 0xfU) << 4) | (path->VidPnTargetId & 0xfU)) << (8 * npaths); /* h4 rev 3 */
            ++npaths;
            status = topologyInterface->pfnAcquireNextPathInfo(topology, path, &next);
            topologyInterface->pfnReleasePathInfo(topology, path);
            path = status == STATUS_SUCCESS ? next : NULL;
        }
        if (path) topologyInterface->pfnReleasePathInfo(topology, path);
    }
    for (s = 0; s < 3U; ++s) {
        ULONG m = srcTargets[s];
        if (!m || (m & (m - 1U)) == 0) continue; /* 0 or 1 target on this source: OK */
        if (!(s == 0 && m == 5U && Q2qExtOn == 2)) supported = FALSE; /* only clone {0->0, 0->2} allowed */
    }
    arguments->IsVidPnSupported = supported;
    if (Q2qExtOn && vidpn && arguments->hDesiredVidPn && (plist & 0xffffffffffffffULL)) { /* h4r6e4/e5/e11: any path -> target 2 */
        ULONG b, hasT2 = 0, extSrc = 2, vn = 0, vd = 0, sw = 0, sh = 0;
        for (b = 0; b < (npaths < 7 ? npaths : 7); ++b) {
            ULONG pair = (ULONG)((plist >> (8 * b)) & 0xffU);
            if ((pair & 0x0fU) == 2U) { hasT2 = 1; extSrc = (pair >> 4) & 0x0fU; break; }
        }
        if (hasT2) {
            D3DKMDT_HVIDPNTARGETMODESET ts = 0; const DXGK_VIDPNTARGETMODESET_INTERFACE *ti = NULL; const D3DKMDT_VIDPN_TARGET_MODE *tm = NULL;
            D3DKMDT_HVIDPNSOURCEMODESET ss = 0; const DXGK_VIDPNSOURCEMODESET_INTERFACE *si = NULL; const D3DKMDT_VIDPN_SOURCE_MODE *sm = NULL;
            if (NT_SUCCESS(vidpn->pfnAcquireTargetModeSet(arguments->hDesiredVidPn, 2, &ts, &ti))) {
                if (NT_SUCCESS(ti->pfnAcquirePinnedModeInfo(ts, &tm)) && tm) { vn = tm->VideoSignalInfo.VSyncFreq.Numerator; vd = tm->VideoSignalInfo.VSyncFreq.Denominator; ti->pfnReleaseModeInfo(ts, tm); }
                vidpn->pfnReleaseTargetModeSet(arguments->hDesiredVidPn, ts);
            }
            if (NT_SUCCESS(vidpn->pfnAcquireSourceModeSet(arguments->hDesiredVidPn, extSrc, &ss, &si))) {
                if (NT_SUCCESS(si->pfnAcquirePinnedModeInfo(ss, &sm)) && sm) { sw = (ULONG)sm->Format.Graphics.PrimSurfSize.cx; sh = (ULONG)sm->Format.Graphics.PrimSurfSize.cy; si->pfnReleaseModeInfo(ss, sm); }
                vidpn->pfnReleaseSourceModeSet(arguments->hDesiredVidPn, ss);
            }
            {   /* h4r6e5: every call with 2 -> 2 counted and published; a row per change of value (2000 per plug) */
                ULONGLONG row = ((ULONGLONG)(vn & 0xffffffU) << 40) | ((ULONGLONG)(vd & 0xffffU) << 24) | ((ULONGLONG)(sw & 0xfffU) << 12) | (sh & 0xfffU);
                InterlockedIncrement(&Q2qE5Sup22N);
                if (!supported) InterlockedIncrement(&Q2qE5Sup22Ref);
                InterlockedExchange(&Q2qE5Sup22Hz, vd ? (LONG)(((ULONGLONG)vn * 100ULL + vd / 2) / vd) : 0);
                InterlockedExchange(&Q2qE5TSup22, q2q_e5_ms());
                if ((row | (supported ? 0ULL : (1ULL << 63))) != Q2qE5LastSup && InterlockedIncrement(&Q2qE5SupRows) <= 2000) {
                    Q2qE5LastSup = row | (supported ? 0ULL : (1ULL << 63));
                    q2q_wddm_event("h4e4_issupported22_ok_vnum_vden_w_h", supported ? STATUS_SUCCESS : STATUS_NOT_SUPPORTED, row);
                }
            }
        }
    }
    if (Q2qExtOn) { /* h4 rev 3: every refusal, and every new accepted path list (count in bits 63:56) */
        ULONGLONG v = ((ULONGLONG)(npaths & 0xffU) << 56) | (plist & 0xffffffffffffffULL);
        ULONG b0 = (ULONG)(plist & 0xffU), b1 = (ULONG)((plist >> 8) & 0xffU), lo = b0 < b1 ? b0 : b1, hi = b0 < b1 ? b1 : b0;
        if (!supported && npaths == 2 && lo == 0x00 && hi == 0x01) InterlockedIncrement(&Q2qExtClone01); /* h4 rev 4: clone {0->0, 0->1} */
        else if (!supported && npaths == 2 && lo == 0x00 && hi == 0x21) InterlockedIncrement(&Q2qExtClone21); /* clone {0->0, 2->1} */
        else if (!supported) {
            if (InterlockedIncrement(&Q2qExtRefSup) <= 400 /* h4r6e5: 64 -> 400 */) q2q_wddm_event("h4_ext_issupported_refused_n_paths", STATUS_NOT_SUPPORTED, v);
        } else if (v != Q2qExtLastSupOk && InterlockedIncrement(&Q2qExtOkSup) <= 400 /* h4r6e5: 64 -> 400 */) {
            Q2qExtLastSupOk = v;
            q2q_wddm_event("h4_ext_issupported_ok_n_paths", STATUS_SUCCESS, v);
        }
    }
    q2q_disp_event(12, "wddm16_is_supported_vidpn", STATUS_SUCCESS, supported);
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY q2q_disp_recommend_functional_vidpn(IN_CONST_HANDLE adapter,
    IN_CONST_PDXGKARG_RECOMMENDFUNCTIONALVIDPN_CONST arguments)
{
    UNREFERENCED_PARAMETER(adapter);
    UNREFERENCED_PARAMETER(arguments);
    q2q_disp_event(13, "wddm16_recommend_functional_vidpn", STATUS_GRAPHICS_NO_RECOMMENDED_FUNCTIONAL_VIDPN, 0);
    if (Q2qExtOn && InterlockedIncrement(&Q2qExtRecFuncRows) <= 8) /* h4 rev 4 */
        q2q_wddm_event("h4_ext_recommend_functional_vidpn", STATUS_GRAPHICS_NO_RECOMMENDED_FUNCTIONAL_VIDPN, 0);
    return STATUS_GRAPHICS_NO_RECOMMENDED_FUNCTIONAL_VIDPN;
}

static NTSTATUS APIENTRY q2q_disp_recommend_vidpn_topology(IN_CONST_HANDLE adapter,
    IN_CONST_PDXGKARG_RECOMMENDVIDPNTOPOLOGY_CONST arguments)
{
    UNREFERENCED_PARAMETER(adapter);
    if (Q2qExtOn && arguments && InterlockedIncrement(&Q2qExtRecTopoRows) <= 8) /* h4 rev 4 */
        q2q_wddm_event("h4_ext_recommend_topology_source_reason", STATUS_GRAPHICS_NO_RECOMMENDED_VIDPN_TOPOLOGY,
            ((ULONGLONG)arguments->VidPnSourceId << 32) | (ULONG)arguments->RequestReason);
    return STATUS_GRAPHICS_NO_RECOMMENDED_VIDPN_TOPOLOGY;
}

static NTSTATUS APIENTRY q2q_disp_update_active_path(IN_CONST_HANDLE adapter,
    IN_CONST_PDXGKARG_UPDATEACTIVEVIDPNPRESENTPATH_CONST arguments)
{
    UNREFERENCED_PARAMETER(adapter);
    UNREFERENCED_PARAMETER(arguments);
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY q2q_disp_get_scan_line_ddi(IN_CONST_HANDLE adapter, INOUT_PDXGKARG_GETSCANLINE arguments)
{
    UNREFERENCED_PARAMETER(adapter);
    return q2q_disp_get_scan_line(arguments);
}

static NTSTATUS APIENTRY q2q_disp_stop_capture(IN_CONST_HANDLE adapter, IN_CONST_PDXGKARG_STOPCAPTURE arguments)
{
    UNREFERENCED_PARAMETER(adapter);
    UNREFERENCED_PARAMETER(arguments);
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY q2q_disp_set_palette(IN_CONST_HANDLE adapter, IN_CONST_PDXGKARG_SETPALETTE arguments)
{
    UNREFERENCED_PARAMETER(adapter);
    UNREFERENCED_PARAMETER(arguments);
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY q2q_disp_set_pointer_position(IN_CONST_HANDLE adapter,
    IN_CONST_PDXGKARG_SETPOINTERPOSITION arguments)
{
    UNREFERENCED_PARAMETER(adapter);
    UNREFERENCED_PARAMETER(arguments);
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY q2q_disp_set_pointer_shape(IN_CONST_HANDLE adapter, IN_CONST_PDXGKARG_SETPOINTERSHAPE arguments)
{
    UNREFERENCED_PARAMETER(adapter);
    UNREFERENCED_PARAMETER(arguments);
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY q2q_disp_query_vidpn_hw_capability(IN_CONST_HANDLE adapter,
    INOUT_PDXGKARG_QUERYVIDPNHWCAPABILITY arguments)
{
    UNREFERENCED_PARAMETER(adapter);
    RtlZeroMemory(&arguments->VidPnHWCaps, sizeof(arguments->VidPnHWCaps));
    return STATUS_SUCCESS;
}

static NTSTATUS q2q_disp_stop_and_release_post(PVOID context, D3DDDI_VIDEO_PRESENT_TARGET_ID target,
    PDXGK_DISPLAY_INFORMATION information)
{
    UNREFERENCED_PARAMETER(context);
    q2q_wddm_event("wddm16_stop_device_and_release_post", STATUS_SUCCESS, target);
    if (information) *information = Q2qDispPost;
    q2q_disp_stop();
    return STATUS_SUCCESS;
}

static NTSTATUS q2q_disp_system_display_enable(PVOID context, D3DDDI_VIDEO_PRESENT_TARGET_ID target,
    PDXGKARG_SYSTEM_DISPLAY_ENABLE_FLAGS flags, UINT *width, UINT *height, D3DDDIFORMAT *format)
{
    UNREFERENCED_PARAMETER(context);
    UNREFERENCED_PARAMETER(target);
    UNREFERENCED_PARAMETER(flags);
    if (!Q2qDispFb) return STATUS_UNSUCCESSFUL;
    *width = Q2qDispPost.Width;
    *height = Q2qDispPost.Height;
    *format = D3DDDIFMT_X8R8G8B8;
    return STATUS_SUCCESS;
}

static VOID q2q_disp_system_display_write(PVOID context, PVOID source, UINT width, UINT height, UINT stride,
    UINT x, UINT y)
{
    UINT row;
    UNREFERENCED_PARAMETER(context);
    if (!Q2qDispFb || x >= Q2qDispPost.Width) return;
    if (x + width > Q2qDispPost.Width) width = Q2qDispPost.Width - x;
    for (row = 0; row < height && y + row < Q2qDispPost.Height; ++row)
        RtlCopyMemory(Q2qDispFb + (SIZE_T)(y + row) * Q2qDispPost.Pitch + (SIZE_T)x * 4,
            (PUCHAR)source + (SIZE_T)row * stride, (SIZE_T)width * 4);
}

static VOID q2q_disp_fill(DRIVER_INITIALIZATION_DATA *init)
{
    init->DxgkDdiIsSupportedVidPn = q2q_disp_is_supported_vidpn;
    init->DxgkDdiRecommendFunctionalVidPn = q2q_disp_recommend_functional_vidpn;
    init->DxgkDdiEnumVidPnCofuncModality = q2q_disp_enum_cofunc_modality;
    init->DxgkDdiSetVidPnSourceAddress = q2q_disp_set_source_address;
    init->DxgkDdiSetVidPnSourceVisibility = q2q_disp_set_source_visibility;
    init->DxgkDdiCommitVidPn = q2q_disp_commit_vidpn;
    init->DxgkDdiUpdateActiveVidPnPresentPath = q2q_disp_update_active_path;
    init->DxgkDdiRecommendMonitorModes = q2q_disp_recommend_monitor_modes;
    init->DxgkDdiRecommendVidPnTopology = q2q_disp_recommend_vidpn_topology;
    init->DxgkDdiGetScanLine = q2q_disp_get_scan_line_ddi;
    init->DxgkDdiStopCapture = q2q_disp_stop_capture;
    init->DxgkDdiSetPalette = q2q_disp_set_palette;
    init->DxgkDdiSetPointerPosition = q2q_disp_set_pointer_position;
    init->DxgkDdiSetPointerShape = q2q_disp_set_pointer_shape;
    init->DxgkDdiQueryVidPnHWCapability = q2q_disp_query_vidpn_hw_capability;
    init->DxgkDdiStopDeviceAndReleasePostDisplayOwnership = q2q_disp_stop_and_release_post;
    init->DxgkDdiSystemDisplayEnable = q2q_disp_system_display_enable;
    init->DxgkDdiSystemDisplayWrite = q2q_disp_system_display_write;
    init->DxgkDdiQueryInterface = q2q_cam_query_interface; /* h4r6e11cam: SCB_DXM_INTERFACE + wddm58 */
}
