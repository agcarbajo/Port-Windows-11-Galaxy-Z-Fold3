/*
 * Samsung Galaxy Z Fold3 (SM-F926B / q2q) SM8350 Spectra 580 (vfe580 / BUS_VER3 / CSID580)
 * freestanding kernel shim linked into the appended `.q2q` section (RVA 0x71000) of qccamisp8350.sys.
 *
 * Build constraints:
 *   - Compiled freestanding (/O2 /GS- /Zl /TC /kernel, NO /guard:cf), linked /DLL /NOENTRY /NODEFAULTLIB
 *     /MACHINE:ARM64 /MERGE:.rdata=.text.
 *   - ZERO base relocations, ZERO external imports, ZERO static mutable globals (all runtime state
 *     lives in non-paged RW `.data` slack at imgBase + 0x62200..0x623FF, safe at DIRQL in IFE IST).
 */

typedef unsigned char      UCHAR, *PUCHAR;
typedef unsigned short     USHORT;
typedef unsigned int       ULONG, *PULONG;
typedef unsigned long long ULONGLONG;
typedef int                LONG;
typedef ULONGLONG          SIZE_T;

void __dmb(unsigned int Type);
#pragma intrinsic(__dmb)

typedef void *(*PFN_MM_MAP_IO_SPACE_EX)(ULONGLONG PhysicalAddress, SIZE_T NumberOfBytes, ULONG Protect);
typedef void  (*PFN_MM_UNMAP_IO_SPACE)(void *BaseAddress, SIZE_T NumberOfBytes);
typedef void  (*PFN_KE_STALL)(ULONG MicroSeconds);
typedef void  (*PFN_GET_UBWC_CFG)(ULONG *OutDdrMal, ULONG *OutHbb);
typedef void  (*PFN_CLEAN_DCACHE)(const void *Va, ULONG Len);

/* Verified IAT RVAs inside qccamisp8350.sys */
#define IAT_KE_STALL_RVA        0x3A000u
#define IAT_MM_MAP_IO_EX_RVA    0x3A0B8u
#define IAT_MM_UNMAP_IO_RVA     0x3A2C0u
#define FN_GET_UBWC_CFG_RVA     0x040E0u
#define FN_CLEAN_DCACHE_RVA     0x71F00u

/* Verified [ISPKMD] ETW globals in qccamisp8350.sys .data */
#define ETW_ENABLE_BYTE_RVA     0x62051u
#define ETW_LEVEL_MASK_RVA      0x6205Cu
#define ETW_CAT_MASK0_RVA       0x621E0u
#define ETW_CAT_MASK1_RVA       0x621F0u

/* Non-paged RW .data slack (Misc_VirtualSize bumped 0x1d1f4 -> 0x1dff0, below .pdata at 0x63000) */
#define Q2Q_STATE_RVA           0x62200u

#define PAGE_READWRITE_NOCACHE  0x204u

/* SM8350 GCC & CAM_CC physical bases */
#define GCC_CAM_BASE_PA         0x00126000ULL
#define CAM_CC_ISP_BASE_PA      0x0AD0A000ULL

typedef struct _Q2Q_MEM_MAP_ENTRY {
    ULONG  Iova;
    ULONG  Size;
    PUCHAR Va;
} Q2Q_MEM_MAP_ENTRY;

typedef struct _Q2Q_ISP_STATE {
    ULONG ExpImgComp[8];
    ULONG ExpStatsComp[8];
    ULONG SeenImgComp[8];
    ULONG SeenStatsComp[8];
    ULONG DiagPowerOn;
    ULONG DiagReset;
    ULONG DiagIrqTotal;
    ULONG DiagIrqResetDone;
    ULONG DiagIrqSof;
    ULONG DiagIrqRup;
    ULONG DiagIrqBufDone;
    ULONG DiagStreamOn;
    ULONG DiagStreamOff;
    ULONG DiagLastTop0;
    ULONG DiagLastTop1;
    ULONG DiagLastBus0;
    volatile long HfiRingIdx;
    ULONG DiagCsidFixFmt;
    ULONG DiagHfiIpeCfgIo;
    ULONG DiagHfiBpsProc;
    ULONG DiagHfiIpeProc;
    ULONG DiagHfiStripOk;
    ULONG DiagHfiStripMiss;
    ULONG DiagAcquireVer2;
    ULONG LastAcquirePhyId;
    ULONG StripeByteOff[3][24];
    ULONG StripeChromaOff[3];
    ULONG BasePlaneAddr[3][24][2];
    ULONG StripeValid[3];
    USHORT StripeWidth[3][24][2];
    ULONG StripeHinit[3][24][2];
    ULONG MemMapCursor;
    ULONG DiagMemMap;
    ULONG DiagMemUnmap;
    ULONG DiagMemMapHit;
    USHORT PhyFullW[6];
    USHORT PhyFullH[6];
    USHORT PhyDispW[6];
    USHORT PhyDispH[6];
    UCHAR  PhyPixPat[6];
    UCHAR  IfePhyIdx[4];
    Q2Q_MEM_MAP_ENTRY MemMap[64];
} Q2Q_ISP_STATE;

typedef char Q2Q_ISP_STATE_SIZE_ASSERT[(sizeof(Q2Q_ISP_STATE) <= 0xDF0u) ? 1 : -1];

static __forceinline ULONG Rd32(const volatile void *base, ULONG off)
{
    return *(const volatile ULONG *)((const volatile UCHAR *)base + off);
}

static __forceinline void Wr32(volatile void *base, ULONG off, ULONG val)
{
    *(volatile ULONG *)((volatile UCHAR *)base + off) = val;
}

static __forceinline ULONG CtxU32(const void *ctx, ULONG off)
{
    return *(const ULONG *)((const UCHAR *)ctx + off);
}

static __forceinline void SetCtxU32(void *ctx, ULONG off, ULONG val)
{
    *(ULONG *)((UCHAR *)ctx + off) = val;
}

static __forceinline UCHAR CtxU8(const void *ctx, ULONG off)
{
    return *(const UCHAR *)((const UCHAR *)ctx + off);
}

static __forceinline void SetCtxU8(void *ctx, ULONG off, UCHAR val)
{
    *(UCHAR *)((UCHAR *)ctx + off) = val;
}

static __forceinline volatile UCHAR *CtxPtr(const void *ctx, ULONG off)
{
    return *(volatile UCHAR *const *)((const UCHAR *)ctx + off);
}

static __forceinline volatile Q2Q_ISP_STATE *GetState(PUCHAR imgBase)
{
    return (volatile Q2Q_ISP_STATE *)(imgBase + Q2Q_STATE_RVA);
}

static __forceinline ULONG ClampIfeId(const void *ctx)
{
    ULONG id = CtxU32(ctx, 0x160u);
    return (id < 8u) ? id : 0u;
}

static __forceinline ULONG GetIfePhyIdx(const volatile Q2Q_ISP_STATE *st, ULONG ifeId)
{
    if (!st) return 6u;
    if (ifeId < 4u && st->IfePhyIdx[ifeId] >= 1u && st->IfePhyIdx[ifeId] <= 6u) {
        return (ULONG)(st->IfePhyIdx[ifeId] - 1u);
    }
    if (st->LastAcquirePhyId >= 0x4001u && st->LastAcquirePhyId <= 0x4006u) {
        return st->LastAcquirePhyId - 0x4001u;
    }
    return 6u;
}

/*
 * Veneer 1 target (hook 0x157dc in IFE_CMD_ID_POWER_ON):
 *   - Enables [ISPKMD] ETW logging globals in .data at PASSIVE_LEVEL.
 *   - Ensures SM8350 gcc_qmip_camera_nrt/rt_ahb_clk + IFE0..2/IFE_LITE/JPEG CBCRs
 *     are clocked before HAL_ife_reset touches vfe580 registers (strictly guarded on
 *     PEP-owned gcc_camera_ahb_clk and cam_cc_titan_top_gdsc PWR_ON).
 */
__declspec(dllexport)
void Q2qIspOnPowerOn(void *ctx, PUCHAR imgBase)
{
    PFN_MM_MAP_IO_SPACE_EX pMap   = *(PFN_MM_MAP_IO_SPACE_EX *)(imgBase + IAT_MM_MAP_IO_EX_RVA);
    PFN_MM_UNMAP_IO_SPACE  pUnmap = *(PFN_MM_UNMAP_IO_SPACE  *)(imgBase + IAT_MM_UNMAP_IO_RVA);
    PFN_KE_STALL           pStall = *(PFN_KE_STALL           *)(imgBase + IAT_KE_STALL_RVA);
    volatile Q2Q_ISP_STATE *st    = GetState(imgBase);
    volatile UCHAR *gcc;
    volatile UCHAR *cc;
    ULONG ahb, gdsc, v, i, ifeId, pollOff;

    /* Enable [ISPKMD] ETW trace output at PASSIVE_LEVEL */
    *(volatile UCHAR *)(imgBase + ETW_ENABLE_BYTE_RVA) = 1u;
    *(volatile ULONG *)(imgBase + ETW_LEVEL_MASK_RVA)  = 0xFFFFFFFFu;
    *(volatile ULONG *)(imgBase + ETW_CAT_MASK0_RVA)   = 0xFFFFFFFFu;
    *(volatile ULONG *)(imgBase + ETW_CAT_MASK1_RVA)   = 0xFFFFFFFFu;
    st->DiagPowerOn++;

    if (!pMap || !pUnmap) return;

    gcc = (volatile UCHAR *)pMap(GCC_CAM_BASE_PA, 0x40u, PAGE_READWRITE_NOCACHE);
    if (!gcc) return;
    v = Rd32(gcc, 0x08u); /* gcc_qmip_camera_nrt_ahb_clk */
    if (!(v & 1u)) Wr32(gcc, 0x08u, v | 1u);
    v = Rd32(gcc, 0x0Cu); /* gcc_qmip_camera_rt_ahb_clk */
    if (!(v & 1u)) Wr32(gcc, 0x0Cu, v | 1u);
    ahb = Rd32(gcc, 0x04u); /* gcc_camera_ahb_clk (PEP-managed) */
    pUnmap((void *)gcc, 0x40u);

    if ((ahb & 0x80000001u) != 0x00000001u) return;

    cc = (volatile UCHAR *)pMap(CAM_CC_ISP_BASE_PA, 0x5000u, PAGE_READWRITE_NOCACHE);
    if (!cc) return;

    gdsc = Rd32(cc, 0x2120u); /* cam_cc_titan_top_gdsc (0x0AD0C120) */
    if ((gdsc & 0x80000000u) != 0u) {
        static const ULONG kCbcr[9] = {
            0x0030u, 0x0088u, /* cam_cc_ife_0_areg_clk, cam_cc_ife_0_ahb_clk */
            0x1030u, 0x1068u, /* cam_cc_ife_1_areg_clk, cam_cc_ife_1_ahb_clk */
            0x109Cu, 0x10D0u, /* cam_cc_ife_2_areg_clk, cam_cc_ife_2_ahb_clk */
            0x2040u, 0x2044u, /* cam_cc_ife_lite_ahb_clk, cam_cc_ife_lite_axi_clk */
            0x2060u           /* cam_cc_jpeg_clk */
        };
        v = Rd32(cc, 0x2148u); /* cam_cc_gdsc_clk */
        if (!(v & 1u)) Wr32(cc, 0x2148u, v | 1u);
        for (i = 0u; i < 9u; i++) {
            v = Rd32(cc, kCbcr[i]);
            if (!(v & 1u)) Wr32(cc, kCbcr[i], v | 1u);
        }
        {
            static const ULONG kPhyRcgr[4] = { 0x40E8u, 0x410Cu, 0x412Cu, 0x414Cu };
            ULONG phyMask = 0x0Fu, p;
            volatile UCHAR *pll0 = (volatile UCHAR *)pMap(0x0AD00000ULL, 0x10u, PAGE_READWRITE_NOCACHE);
            ULONG pll0Mode = 0u;
            if (pll0) {
                pll0Mode = Rd32(pll0, 0x00u);
                pUnmap((void *)pll0, 0x10u);
            }
            if ((pll0Mode & 0x80000000u) != 0u) {
                if ((Rd32(cc, 0x006Cu) & 0x071Fu) != 0x0301u) {
                    Wr32(cc, 0x006Cu, 0x0301u); /* cam_cc_cphy_rx_clk_src: 400 MHz (PLL0_OUT_ODD, div=1) */
                    Wr32(cc, 0x0068u, Rd32(cc, 0x0068u) | 1u);
                    if (pStall) {
                        for (i = 0u; i < 200u && (Rd32(cc, 0x0068u) & 1u) != 0u; i++) pStall(1u);
                    }
                }
                for (p = 0u; p < 4u; p++) {
                    ULONG rcgr = kPhyRcgr[p];
                    if ((phyMask & (1u << p)) == 0u) continue;
                    if ((Rd32(cc, rcgr + 0x04u) & 0x071Fu) != 0x0203u) {
                        Wr32(cc, rcgr + 0x04u, 0x0203u); /* cam_cc_csi{2..5}phytimer_clk_src: 300 MHz (PLL0_OUT_EVEN, div=2) */
                        Wr32(cc, rcgr, Rd32(cc, rcgr) | 1u);
                        if (pStall) {
                            for (i = 0u; i < 200u && (Rd32(cc, rcgr) & 1u) != 0u; i++) pStall(1u);
                        }
                    }
                    Wr32(cc, rcgr + 0x18u, Rd32(cc, rcgr + 0x18u) | 1u); /* cam_cc_csi{2..5}phytimer_clk */
                    Wr32(cc, rcgr + 0x1Cu, Rd32(cc, rcgr + 0x1Cu) | 1u); /* cam_cc_csiphy{2..5}_clk */
                }
            }
        }
        {
            /* Ensure SM8350 v2 cam_cc_pll2 (0x0AD02000) is locked with CONFIG_CTL=0x08200800 and
             * USER_CTL BIT(3) PLLOUT_EARLY enabled for 24.0 MHz cam_cc_mclk3_clk (IMX374 Inner UDC). */
            volatile UCHAR *pll2 = (volatile UCHAR *)pMap(0x0AD02000ULL, 0x30u, PAGE_READWRITE_NOCACHE);
            if (pll2) {
                ULONG pll2Mode = Rd32(pll2, 0x00u);
                ULONG pll2Cfg0 = Rd32(pll2, 0x10u);
                if ((pll2Mode & 0x80000007u) != 0x80000007u || pll2Cfg0 != 0x08200800u) {
                    ULONG baseMode = pll2Mode & ~7u;
                    Wr32(pll2, 0x00u, baseMode);
                    if (pStall) pStall(5u);
                    Wr32(pll2, 0x04u, 0x32u);
                    Wr32(pll2, 0x08u, 0u);
                    Wr32(pll2, 0x10u, 0x08200800u);
                    Wr32(pll2, 0x14u, 0x05028011u);
                    Wr32(pll2, 0x18u, 0x08000000u);
                    Wr32(pll2, 0x0Cu, Rd32(pll2, 0x0Cu) | 0x0Fu);
                    Wr32(pll2, 0x00u, baseMode | 2u); /* BYPASSNL */
                    if (pStall) pStall(5u);
                    Wr32(pll2, 0x00u, baseMode | 6u); /* RESET_N */
                    if (pStall) {
                        for (i = 0u; i < 500u && (Rd32(pll2, 0x00u) & 0x80000000u) == 0u; i++) pStall(1u);
                    }
                    Wr32(pll2, 0x00u, baseMode | 7u); /* OUTCTRL */
                }
                v = Rd32(pll2, 0x0Cu);
                if ((v & 0x0Fu) != 0x0Fu) {
                    Wr32(pll2, 0x0Cu, v | 0x0Fu);
                }
                pUnmap((void *)pll2, 0x30u);
            }
            /* If cam_cc_mclk3_clk (0x0AD0E06C = cc+0x406C) is enabled or CSIPHY3 (IMX374) was acquired,
             * ensure RCG is latched to 24.0 MHz and CBCR is enabled */
            if ((Rd32(cc, 0x406Cu) & 1u) != 0u || st->LastAcquirePhyId == 0x4004u) {
                if ((Rd32(cc, 0x4058u) & 0x371Fu) != 0x2513u ||
                    (Rd32(cc, 0x405Cu) & 0xFFu) != 0x01u ||
                    (Rd32(cc, 0x4060u) & 0xFFu) != 0xFCu) {
                    Wr32(cc, 0x4058u, 0x2513u); /* PLL2_OUT_EARLY (src=5), pre_div=10 (0x13), dual-edge (mode=2) */
                    Wr32(cc, 0x405Cu, 0x0001u); /* M = 1 */
                    Wr32(cc, 0x4060u, 0x00FCu); /* N = ~(4 - 1) */
                    Wr32(cc, 0x4064u, 0x00FBu); /* D = ~4 */
                    Wr32(cc, 0x4054u, Rd32(cc, 0x4054u) | 1u);
                    if (pStall) {
                        for (i = 0u; i < 200u && (Rd32(cc, 0x4054u) & 1u) != 0u; i++) pStall(1u);
                    }
                }
                v = Rd32(cc, 0x406Cu);
                if (!(v & 1u)) Wr32(cc, 0x406Cu, v | 1u);
            }
        }
        ifeId = CtxU32(ctx, 0x160u);
        pollOff = (ifeId == 0u) ? 0x0088u
                : (ifeId == 1u) ? 0x1068u
                : (ifeId == 2u) ? 0x10D0u
                : 0x2040u;
        if (pStall) {
            for (i = 0u; i < 200u; i++) {
                if ((Rd32(cc, pollOff) & 0x80000000u) == 0u) break;
                pStall(1u);
            }
        }
    }
    pUnmap((void *)cc, 0x5000u);
}

/*
 * Veneer 4 target (replaces HAL_ife_set_irq_mask at 0x1c1b0):
 *   Returns ctx in x0 to preserve x0 for any caller expecting it.
 */
__declspec(dllexport)
void *Q2qHalIfeSetIrqMask(void *ctx)
{
    volatile UCHAR *ifeBase = CtxPtr(ctx, 0x180u);
    volatile UCHAR *busBase = CtxPtr(ctx, 0x190u);
    ULONG m0 = CtxU32(ctx, 0x19Cu);
    ULONG m1 = CtxU32(ctx, 0x1A0u);

    if (!ifeBase) return ctx;

    if (m0 == 0u && m1 == 0u) {
        Wr32(ifeBase, 0x3Cu, 0u);
        Wr32(ifeBase, 0x40u, 0u);
        Wr32(ifeBase, 0x44u, 0u);
        if (busBase) {
            Wr32(busBase, 0x18u, 0u);
            Wr32(busBase, 0x1Cu, 0u);
        }
    } else {
        /* vfe580 TOP_IRQ_MASK_0: BIT(0)=RESET_DONE | BIT(7)=BUS_WR */
        Wr32(ifeBase, 0x3Cu, 0x00000081u);
        /* vfe580 TOP_IRQ_MASK_1: CAMIF SOF/EOF/EPOCH0 (0x7) | RDI0/1/2 SOF (0x1110) */
        Wr32(ifeBase, 0x40u, 0x00001117u);
        Wr32(ifeBase, 0x44u, 0u);
    }
    return ctx;
}

/*
 * Veneer 3 target (replaces HAL_ife_reset at 0x17530):
 *   Performs native SM8350 vfe580 global reset (+0x1C = 1) with +0x3C = 0x81.
 */
__declspec(dllexport)
ULONG Q2qHalIfeReset(void *ctx, PUCHAR imgBase)
{
    volatile UCHAR *ifeBase = CtxPtr(ctx, 0x180u);
    volatile Q2Q_ISP_STATE *st = GetState(imgBase);
    ULONG ifeId = ClampIfeId(ctx);
    ULONG i;

    st->DiagReset++;
    st->ExpImgComp[ifeId]   = 0u;
    st->ExpStatsComp[ifeId] = 0u;
    st->SeenImgComp[ifeId]  = 0u;
    st->SeenStatsComp[ifeId] = 0u;
    if (ifeId < 3u) {
        for (i = 0u; i < 24u; i++) {
            st->StripeByteOff[ifeId][i]   = 0u;
            st->BasePlaneAddr[ifeId][i][0] = 0u;
            st->BasePlaneAddr[ifeId][i][1] = 0u;
            st->StripeWidth[ifeId][i][0]  = 0u;
            st->StripeWidth[ifeId][i][1]  = 0u;
            st->StripeHinit[ifeId][i][0]  = 0u;
            st->StripeHinit[ifeId][i][1]  = 0u;
        }
        st->StripeChromaOff[ifeId] = 0u;
        st->StripeValid[ifeId]     = 0u;
    }
    if (ifeId < 4u) {
        st->IfePhyIdx[ifeId] = 0u;
    }

    /* Preserve KMD software IRQ-mask shadow state from 0x1753c..0x1757c */
    SetCtxU32(ctx, 0x1A8u, 0u);
    SetCtxU32(ctx, 0x19Cu, 0xFC740215u);
    SetCtxU32(ctx, 0x1A0u, 0xCC005F80u);
    SetCtxU32(ctx, 0x1A4u, 0x00007FE3u);
    SetCtxU32(ctx, 0x1ACu, 0x0000007Fu);
    SetCtxU32(ctx, 0x37E4u, 0u);
    SetCtxU32(ctx, 0x37E8u, 0u);
    SetCtxU8(ctx,  0x1B2u, 1u);

    if (!ifeBase) return 0u;

    /* Release CGC overrides before reset */
    Wr32(ifeBase, 0x20u, 0u); /* core_cgc_ovd_0 */
    Wr32(ifeBase, 0x24u, 0u); /* ahb_cgc_ovd */
    Wr32(ifeBase, 0x28u, 0u); /* noc_cgc_ovd */
    if (ifeId < 4u) {
        Wr32(ifeBase, 0x94u, 0u); /* core_cgc_ovd_1 */
    }

    /* Clear any stale top IRQ status */
    Wr32(ifeBase, 0x48u, 0xFFFFFFFFu);
    Wr32(ifeBase, 0x4Cu, 0xFFFFFFFFu);
    Wr32(ifeBase, 0x50u, 0xFFFFFFFFu);
    Wr32(ifeBase, 0x38u, 1u); /* global_clear */

    /* Unmask RESET_DONE + BUS_WR only during reset */
    Wr32(ifeBase, 0x3Cu, 0x00000081u);
    Wr32(ifeBase, 0x40u, 0u);
    Wr32(ifeBase, 0x44u, 0u);

    /* Strobe vfe580 global_reset_cmd (+0x1C = 1) */
    Wr32(ifeBase, 0x1Cu, 1u);
    return 0u;
}

/*
 * Veneer 5 target (hook 0x19d64..0x19e1f in IFE IST):
 *   Reads & clears vfe580 TOP_IRQ_STATUS_0/1/2 (+0x54/58/5C) and BUS_VER3
 *   IRQ_STATUS_0/1 (+0x28/2C), then translates into vfe175 5-word tuple:
 *     out[0]=v175_top0 (w23), out[1]=v175_top1 (w21),
 *     out[2]=v175_bus0 ([sp+8]), out[3]=v175_bus1 ([sp+0xc]), out[4]=v175_bus2 ([sp+0x10]).
 *   NEVER emits v175_top0=0x200 with all bus words == 0 (avoids 0x19e80 storm shutoff).
 */
__declspec(dllexport)
void Q2qHalIfeReadAndClearIrq(void *ctx, ULONG *out, PUCHAR imgBase)
{
    volatile UCHAR *ifeBase = CtxPtr(ctx, 0x180u);
    volatile UCHAR *busBase = CtxPtr(ctx, 0x190u);
    volatile Q2Q_ISP_STATE *st = GetState(imgBase);
    ULONG ifeId = ClampIfeId(ctx);
    ULONG t0 = 0u, t1 = 0u, t2 = 0u;
    ULONG b0 = 0u, b1 = 0u;
    ULONG top0 = 0u, top1 = 0u, bus0 = 0u, bus1 = 0u, bus2 = 0u;

    if (ifeBase) {
        t0 = Rd32(ifeBase, 0x54u);
        t1 = Rd32(ifeBase, 0x58u);
        t2 = Rd32(ifeBase, 0x5Cu);
        if (t0 | t1 | t2) {
            Wr32(ifeBase, 0x48u, t0);
            Wr32(ifeBase, 0x4Cu, t1);
            Wr32(ifeBase, 0x50u, t2);
            Wr32(ifeBase, 0x38u, 1u);
        }
    }

    if (busBase && ((t0 & 0x80u) != 0u)) {
        b0 = Rd32(busBase, 0x28u);
        b1 = Rd32(busBase, 0x2Cu);
        if (b0 | b1) {
            Wr32(busBase, 0x20u, b0);
            Wr32(busBase, 0x24u, b1);
            Wr32(busBase, 0x30u, 1u);
        }
    }

    st->DiagIrqTotal++;
    st->DiagLastTop0 = t0;
    st->DiagLastTop1 = t1;
    st->DiagLastBus0 = b0;

    /* Top IRQ translation (vfe580 -> vfe175) */
    if (t0 & 0x00000001u) {
        top0 |= 0x80000000u; /* RESET_DONE */
        st->DiagIrqResetDone++;
    }
    if (t1 & 0x00000001u) {
        top0 |= (1u << 0);   /* CAMIF SOF */
        st->SeenImgComp[ifeId]   = 0u;
        st->SeenStatsComp[ifeId] = 0u;
        st->DiagIrqSof++;
    }
    if (t1 & 0x00000002u) top0 |= (1u << 1);  /* CAMIF EOF */
    if (t1 & 0x00000004u) top0 |= (1u << 2);  /* CAMIF EPOCH0 */
    if (t1 & 0x00000010u) top0 |= (1u << 27); /* RDI0 SOF */
    if (t1 & 0x00000100u) top0 |= (1u << 28); /* RDI1 SOF */
    if (t1 & 0x00001000u) top0 |= (1u << 29); /* RDI2 SOF */

    /* BUS_VER3 RUP (bits 0..5 = CAMIF/PDLIB/LCR/RDI0..2 RUP) */
    if (b0 & 0x0000003Fu) {
        top0 |= (1u << 4); /* vfe175 REG_UPDATE */
        st->DiagIrqRup++;
    }

    /* BUS_VER3 COMP_GRP buf_done (comp_done_shift = 6, bits 6..19) */
    if (ifeId < 4u) {
        ULONG imgBits = b0 & 0x000006C0u; /* GRP 0 (FULL), 1 (DISP), 3 (RAW), 4 (PDAF) */
        ULONG stBits  = b0 & 0x00003800u; /* GRP 5, 6, 7 (non-BF stats) */

        if (imgBits) {
            ULONG expImg = st->ExpImgComp[ifeId];
            st->SeenImgComp[ifeId] |= imgBits;
            if (expImg == 0u || (st->SeenImgComp[ifeId] & expImg) == expImg) {
                bus0 |= (1u << 5); /* vfe175 composite0 (image) */
                st->SeenImgComp[ifeId] &= ~expImg;
            }
        }
        if (stBits) {
            ULONG expSt = st->ExpStatsComp[ifeId];
            st->SeenStatsComp[ifeId] |= stBits;
            if (expSt == 0u || (st->SeenStatsComp[ifeId] & expSt) == expSt) {
                bus0 |= (1u << 8); /* vfe175 composite3 (stats) */
                st->SeenStatsComp[ifeId] &= ~expSt;
            }
        }
        if (b0 & (1u << 8))  bus0 |= (1u << 10); /* GRP 2 = FD -> vfe175 composite5 */
        if (b0 & (1u << 14)) bus0 |= (1u << 9);  /* GRP 8 = STATS_BF -> vfe175 composite4 */
        if (b0 & (1u << 15)) bus1 |= (1u << 10); /* GRP 9 = 2PD */
        if (b0 & (1u << 17)) bus0 |= (1u << 6);  /* GRP 11 = RDI0 -> vfe175 composite1 */
        if (b0 & (1u << 18)) bus0 |= (1u << 7);  /* GRP 12 = RDI1 -> vfe175 composite2 */
        if (b0 & (1u << 19)) bus1 |= (1u << 2);  /* GRP 13 = RDI2 */
    } else {
        /* IFE_LITE BUS_VER3: RDI0..2 at bits 4..6 (or 6..8) */
        if (b0 & (1u << 4)) bus0 |= (1u << 6);
        if (b0 & (1u << 5)) bus0 |= (1u << 7);
        if (b0 & (1u << 6)) bus1 |= (1u << 2);
    }

    if (bus0 | bus1 | bus2) {
        top0 |= (1u << 9); /* vfe175 BUS_WR aggregate bit */
        st->DiagIrqBufDone++;
    }

    out[0] = top0;
    out[1] = top1;
    out[2] = bus0;
    out[3] = bus1;
    out[4] = bus2;
}

/*
 * Veneer 6 target (hook 0x1ab90..0x1adcb in PostReset):
 *   Populates BUS_VER3 WM base offsets ([ctx+0x3218..0x3274]) and per-WM register
 *   offsets ([ctx+0x3728..0x37ac]), initializes BUS_VER3 common registers, and
 *   refreshes top IRQ masks without touching vfe175-only offsets.
 */
__declspec(dllexport)
void Q2qHalIfePostResetInit(void *ctx, PUCHAR imgBase)
{
    static const ULONG kWmOffFull[24] = {
        0x0200u, /* 0x3000 FULL Y (+0x100 C)     -> WM 0,1  (AC00/AD00) */
        0x0400u, /* 0x3001 DS4                   -> WM 2    (AE00) */
        0x0500u, /* 0x3002 DS16                  -> WM 3    (AF00) */
        0x0C00u, /* 0x3003 RAW_DUMP              -> WM 10   (B600) */
        0x0A00u, /* 0x3004 FD Y (+0x100 C)       -> WM 8,9  (B400/B500) */
        0x0D00u, /* 0x3005 CAMIF_PD / PDAF       -> WM 11   (B700) */
        0x1900u, /* 0x3006 RDI0                  -> WM 23   (C300) */
        0x1A00u, /* 0x3007 RDI1                  -> WM 24   (C400) */
        0x1B00u, /* 0x3008 RDI2                  -> WM 25   (C500) */
        0x0000u, /* 0x3009 unused */
        0x0E00u, /* 0x300A STATS_HDR_BE          -> WM 12   (B800) */
        0x0F00u, /* 0x300B STATS_HDR_BHIST       -> WM 13   (B900) */
        0x1000u, /* 0x300C STATS_TL_BG           -> WM 14   (BA00) */
        0x1600u, /* 0x300D STATS_BF              -> WM 20   (C000) */
        0x1100u, /* 0x300E STATS_AWB_BG          -> WM 15   (BB00) */
        0x1200u, /* 0x300F STATS_BHIST           -> WM 16   (BC00) */
        0x1300u, /* 0x3010 STATS_RS              -> WM 17   (BD00) */
        0x1400u, /* 0x3011 STATS_CS              -> WM 18   (BE00) */
        0x1500u, /* 0x3012 STATS_IHIST           -> WM 19   (BF00) */
        0x0600u, /* 0x3013 DISP Y (+0x100 C)     -> WM 4,5  (B000/B100) */
        0x0800u, /* 0x3014 DISP_DS4              -> WM 6    (B200) */
        0x0900u, /* 0x3015 DISP_DS16             -> WM 7    (B300) */
        0x1700u, /* 0x3016 2PD                   -> WM 21   (C100) */
        0x1800u  /* 0x3017 LCR                   -> WM 22   (C200) */
    };
    volatile UCHAR *busBase = CtxPtr(ctx, 0x190u);
    volatile Q2Q_ISP_STATE *st = GetState(imgBase);
    ULONG ifeId = ClampIfeId(ctx);
    UCHAR b1b2;
    ULONG i;

    /* Software state reset matching 0x1ab98..0x1ac90 */
    SetCtxU32(ctx, 0x338Cu, 0u);
    SetCtxU32(ctx, 0x3390u, 0u);
    SetCtxU8(ctx,  0x1B3u,  0u);
    SetCtxU32(ctx, 0x158u,  0u);
    SetCtxU32(ctx, 0x32C8u, 2u);

    b1b2 = CtxU8(ctx, 0x1B2u);
    if (b1b2 & 1u) {
        SetCtxU8(ctx, 0x1B2u, (UCHAR)(b1b2 ^ 1u));
    }

    st->ExpImgComp[ifeId]    = 0u;
    st->ExpStatsComp[ifeId]  = 0u;
    st->SeenImgComp[ifeId]   = 0u;
    st->SeenStatsComp[ifeId] = 0u;
    if (ifeId < 3u) {
        st->StripeValid[ifeId] = 0u;
        for (i = 0u; i < 24u; i++) {
            st->StripeByteOff[ifeId][i]    = 0u;
            st->BasePlaneAddr[ifeId][i][0] = 0u;
            st->BasePlaneAddr[ifeId][i][1] = 0u;
            st->StripeWidth[ifeId][i][0]   = 0u;
            st->StripeWidth[ifeId][i][1]   = 0u;
            st->StripeHinit[ifeId][i][0]   = 0u;
            st->StripeHinit[ifeId][i][1]   = 0u;
        }
        st->StripeChromaOff[ifeId] = 0u;
    }

    /* Populate [ctx + 0x3218 .. 0x3274] with BUS_VER3 WM base offsets */
    for (i = 0u; i < 24u; i++) {
        ULONG off = kWmOffFull[i];
        if (ifeId >= 4u) {
            /* IFE_LITE has 4 RDI WMs at +0x200..+0x500 inside BUS_LITE (+0x1200) */
            if (i == 6u)      off = 0x0200u;
            else if (i == 7u) off = 0x0300u;
            else if (i == 8u) off = 0x0400u;
            else              off = 0x0200u;
        }
        SetCtxU32(ctx, 0x3218u + i * 4u, off);
    }

    /* Populate [ctx + 0x3728 .. 0x37AC] with BUS_VER3 per-WM register offsets */
    SetCtxU32(ctx, 0x3728u, 0x00u); /* cfg */
    SetCtxU32(ctx, 0x372Cu, 0x04u);
    SetCtxU32(ctx, 0x3730u, 0x08u);
    SetCtxU32(ctx, 0x3734u, 0x0Cu);
    SetCtxU32(ctx, 0x3738u, 0x10u);
    SetCtxU32(ctx, 0x373Cu, 0x04u); /* image_addr (HAL_ife_update_bus_addr 0x1cf90) */
    SetCtxU32(ctx, 0x3740u, 0x10u); /* image_cfg_1 (imageAddrOffset / h_init) */
    SetCtxU32(ctx, 0x3744u, 0x0Cu); /* image_cfg_0 (width|height) */
    SetCtxU32(ctx, 0x3748u, 0x0Cu); /* image_cfg_0 */
    SetCtxU32(ctx, 0x374Cu, 0x18u); /* packer_cfg */
    SetCtxU32(ctx, 0x3750u, 0x14u); /* image_cfg_2 (stride) */
    SetCtxU32(ctx, 0x3754u, 0x30u); /* irq_subsample_period */
    SetCtxU32(ctx, 0x3758u, 0x34u); /* irq_subsample_pattern */
    SetCtxU32(ctx, 0x375Cu, 0x38u); /* framedrop_period */
    SetCtxU32(ctx, 0x3760u, 0x3Cu); /* framedrop_pattern */
    SetCtxU32(ctx, 0x3764u, 0x08u); /* frame_incr */
    SetCtxU32(ctx, 0x3768u, 0x64u); /* burst_limit */
    SetCtxU32(ctx, 0x376Cu, 0x00u); /* isUbwc flag */
    SetCtxU32(ctx, 0x3770u, 0x00u); /* unused in BUS_VER3 (NOP'd) */
    SetCtxU32(ctx, 0x3774u, 0x10u); /* h_init -> image_cfg_1 */
    SetCtxU32(ctx, 0x3778u, 0x00u); /* unused in BUS_VER3 (NOP'd) */
    SetCtxU32(ctx, 0x377Cu, 0x44u); /* ubwc.meta_cfg (meta_stride) */
    SetCtxU32(ctx, 0x3780u, 0x48u); /* ubwc.mode_cfg */
    SetCtxU32(ctx, 0x3784u, 0x00u); /* unused in BUS_VER3 (NOP'd) */
    SetCtxU32(ctx, 0x3788u, 0x40u); /* ubwc.meta_addr (HAL_ife_update_bus_addr 0x1cfdc) */
    SetCtxU32(ctx, 0x378Cu, 0x4Cu); /* ubwc.stats_ctrl */
    SetCtxU32(ctx, 0x3790u, 0x50u); /* ubwc.ctrl_2 */
    SetCtxU32(ctx, 0x379Cu, 0x4Cu); /* ubwc.stats_ctrl */
    SetCtxU32(ctx, 0x37A0u, 0x54u); /* ubwc.lossy_thresh0 */
    SetCtxU32(ctx, 0x37A4u, 0x58u); /* ubwc.lossy_thresh1 */
    SetCtxU32(ctx, 0x37A8u, 0x5Cu); /* ubwc.off_lossy_var */
    SetCtxU32(ctx, 0x37ACu, 0x1Cu); /* ubwc.bw_limit */
    SetCtxU32(ctx, 0x3800u, 0u);    /* clear Dual-IFE FD right-offset shadow (BUS_VER3 h_init is pixels) */
    SetCtxU32(ctx, 0x3804u, 0u);
    SetCtxU32(ctx, 0x3808u, 0u);
    SetCtxU32(ctx, 0x3810u, 0u);    /* clear saved BUS_VER3 UBWC mode_cfg for FULL/DISP Y/C */
    SetCtxU32(ctx, 0x3814u, 0u);
    SetCtxU32(ctx, 0x3818u, 0u);
    SetCtxU32(ctx, 0x381Cu, 0u);

    /* Initialize BUS_VER3 common registers */
    if (busBase) {
        Wr32(busBase, 0x08u, 0x03FFFFFFu); /* cgc_ovd (all 26 WMs) */
        Wr32(busBase, 0x0Cu, 0u);          /* comp_cfg_0 */
        Wr32(busBase, 0x10u, 0u);          /* comp_cfg_1 */
        if (ifeId < 4u) {
            Wr32(busBase, 0x58u, 0x00001036u); /* ubwc_static_ctrl (SM8350 LPDDR5) */
            Wr32(busBase, 0xDCu, 0u);          /* test_bus_ctrl */
        }
        Wr32(busBase, 0x20u, 0xFFFFFFFFu); /* bus irq clear 0 */
        Wr32(busBase, 0x24u, 0xFFFFFFFFu); /* bus irq clear 1 */
        Wr32(busBase, 0x30u, 1u);          /* bus irq global clear */
    }

    (void)Q2qHalIfeSetIrqMask(ctx);
}

/*
 * Veneer 7 target (replaces HAL_ife_get_bus_addr_status at 0x1c1f8):
 *   Exact 24-entry switch matching 0x1c1f8..0x1c404, reading BUS_VER3
 *   .addr_status_0 (+0x68) and .cfg & 1 (+0x00).
 */
__declspec(dllexport)
void Q2qHalIfeGetBusAddrStatus(void *ctx, PUCHAR out, ULONG idx)
{
    volatile UCHAR *busBase = CtxPtr(ctx, 0x190u);
    ULONG ifeId = CtxU32(ctx, 0x160u);
    ULONG wmOff;

    if (!busBase || !out || idx > 23u || idx == 9u) return;

    switch (idx) {
    case 0u: /* RDI0 */
        wmOff = (ifeId >= 4u) ? 0x0200u : 0x1900u;
        *(ULONG *)(out + 0x20u) = Rd32(busBase, wmOff + 0x68u);
        break;
    case 1u: /* RDI1 */
        wmOff = (ifeId >= 4u) ? 0x0300u : 0x1A00u;
        *(ULONG *)(out + 0x20u) = Rd32(busBase, wmOff + 0x68u);
        break;
    case 2u: /* RDI2 */
        wmOff = (ifeId >= 4u) ? 0x0400u : 0x1B00u;
        *(ULONG *)(out + 0x20u) = Rd32(busBase, wmOff + 0x68u);
        break;
    case 3u:
    case 4u: /* FULL Y/C (WM 0,1) */
        *(ULONG *)(out + 0x20u) = Rd32(busBase, 0x0268u);
        *(ULONG *)(out + 0x24u) = Rd32(busBase, 0x0368u);
        break;
    case 5u: /* DS4 (WM 2) */
        *(ULONG *)(out + 0x98u) = Rd32(busBase, 0x0468u);
        break;
    case 6u: /* DS16 (WM 3) */
        *(ULONG *)(out + 0x110u) = Rd32(busBase, 0x0568u);
        break;
    case 7u:
    case 8u: /* FD Y/C (WM 8,9) */
        *(ULONG *)(out + 0x2F8u) = Rd32(busBase, 0x0A68u);
        *(ULONG *)(out + 0x2FCu) = Rd32(busBase, 0x0B68u);
        break;
    case 10u: /* PDAF / 2PD (WM 11) */
        *(ULONG *)(out + 0x20u) = Rd32(busBase, 0x0D68u);
        break;
    case 11u: /* STATS_HDR_BE (WM 12) */
        *(ULONG *)(out + 0x0Cu) = Rd32(busBase, 0x0E68u);
        *(UCHAR *)(out + 0x08u) = (UCHAR)(Rd32(busBase, 0x0E00u) & 1u);
        break;
    case 12u: /* STATS_HDR_BHIST (WM 13) */
        *(ULONG *)(out + 0x44u) = Rd32(busBase, 0x0F68u);
        *(UCHAR *)(out + 0x40u) = (UCHAR)(Rd32(busBase, 0x0F00u) & 1u);
        break;
    case 13u: /* STATS_TL_BG (WM 14) */
        *(ULONG *)(out + 0x7Cu) = Rd32(busBase, 0x1068u);
        *(UCHAR *)(out + 0x78u) = (UCHAR)(Rd32(busBase, 0x1000u) & 1u);
        break;
    case 14u: /* STATS_BF (WM 20) */
        *(ULONG *)(out + 0xB4u) = Rd32(busBase, 0x1668u);
        *(UCHAR *)(out + 0xB0u) = (UCHAR)(Rd32(busBase, 0x1600u) & 1u);
        break;
    case 15u: /* STATS_AWB_BG (WM 15) */
        *(ULONG *)(out + 0xECu) = Rd32(busBase, 0x1168u);
        *(UCHAR *)(out + 0xE8u) = (UCHAR)(Rd32(busBase, 0x1100u) & 1u);
        break;
    case 16u: /* STATS_BHIST (WM 16) */
        *(ULONG *)(out + 0x124u) = Rd32(busBase, 0x1268u);
        *(UCHAR *)(out + 0x120u) = (UCHAR)(Rd32(busBase, 0x1200u) & 1u);
        break;
    case 17u: /* STATS_RS (WM 17) */
        *(ULONG *)(out + 0x15Cu) = Rd32(busBase, 0x1368u);
        *(UCHAR *)(out + 0x158u) = (UCHAR)(Rd32(busBase, 0x1300u) & 1u);
        break;
    case 18u: /* STATS_CS (WM 18) */
        *(ULONG *)(out + 0x194u) = Rd32(busBase, 0x1468u);
        *(UCHAR *)(out + 0x190u) = (UCHAR)(Rd32(busBase, 0x1400u) & 1u);
        break;
    case 19u: /* STATS_IHIST (WM 19) */
        *(ULONG *)(out + 0x1CCu) = Rd32(busBase, 0x1568u);
        *(UCHAR *)(out + 0x1C8u) = (UCHAR)(Rd32(busBase, 0x1500u) & 1u);
        break;
    case 20u:
    case 21u: /* DISP Y/C (WM 4,5) */
        *(ULONG *)(out + 0x190u) = Rd32(busBase, 0x0668u);
        *(ULONG *)(out + 0x194u) = Rd32(busBase, 0x0768u);
        break;
    case 22u: /* DISP_DS4 (WM 6) */
        *(ULONG *)(out + 0x208u) = Rd32(busBase, 0x0868u);
        break;
    case 23u: /* DISP_DS16 (WM 7) */
        *(ULONG *)(out + 0x280u) = Rd32(busBase, 0x0968u);
        break;
    default:
        break;
    }
}

/*
 * Veneer 8 target (replaces HAL_ife_set_bus_comp_mask at 0x1c488):
 *   Scans active ports [ctx+0x332c + 4*i] (i < [ctx+0x338c]), updates per-IFE
 *   ExpImgComp/ExpStatsComp in .data slack, configures dual-IFE comp_cfg_0/1
 *   when active, and unmasks BUS_VER3 RUP + COMP_GRP IRQs.
 */
__declspec(dllexport)
void Q2qHalIfeSetBusCompMask(void *ctx, PUCHAR imgBase)
{
    volatile UCHAR *busBase = CtxPtr(ctx, 0x190u);
    volatile Q2Q_ISP_STATE *st = GetState(imgBase);
    ULONG ifeId = ClampIfeId(ctx);
    ULONG count = CtxU32(ctx, 0x338Cu);
    ULONG compBits = 0u;
    ULONG i;

    if (count > 24u) count = 24u;

    for (i = 0u; i < count; i++) {
        ULONG portId = CtxU32(ctx, 0x332Cu + i * 4u);
        switch (portId) {
        case 0x3000u:
        case 0x3001u:
        case 0x3002u: compBits |= (1u << 6);  break; /* GRP 0 (FULL/DS4/DS16) */
        case 0x3013u:
        case 0x3014u:
        case 0x3015u: compBits |= (1u << 7);  break; /* GRP 1 (DISP/DS4/DS16) */
        case 0x3004u: compBits |= (1u << 8);  break; /* GRP 2 (FD) */
        case 0x3003u: compBits |= (1u << 9);  break; /* GRP 3 (RAW_DUMP) */
        case 0x3005u: compBits |= (1u << 10); break; /* GRP 4 (CAMIF_PD) */
        case 0x300Au:
        case 0x300Bu: compBits |= (1u << 11); break; /* GRP 5 (HDR_BE/BHIST) */
        case 0x300Cu:
        case 0x300Eu: compBits |= (1u << 12); break; /* GRP 6 (TL_BG/AWB_BG) */
        case 0x300Fu:
        case 0x3010u:
        case 0x3011u:
        case 0x3012u: compBits |= (1u << 13); break; /* GRP 7 (BHIST/RS/CS/IHIST) */
        case 0x300Du: compBits |= (1u << 14); break; /* GRP 8 (STATS_BF) */
        case 0x3016u: compBits |= (1u << 15); break; /* GRP 9 (2PD) */
        case 0x3006u: compBits |= (1u << 17); break; /* GRP 11 (RDI0) */
        case 0x3007u: compBits |= (1u << 18); break; /* GRP 12 (RDI1) */
        case 0x3008u: compBits |= (1u << 19); break; /* GRP 13 (RDI2) */
        default: break;
        }
    }

    st->ExpImgComp[ifeId]    = compBits & 0x000006C0u;
    st->ExpStatsComp[ifeId]  = compBits & 0x00003800u;
    st->SeenImgComp[ifeId]   = 0u;
    st->SeenStatsComp[ifeId] = 0u;

    if (!busBase) return;

    if (ifeId < 4u) {
        ULONG masterId = CtxU32(ctx, 0x37DCu);
        ULONG slaveId  = CtxU32(ctx, 0x37D8u);
        ULONG isDual   = (CtxU8(ctx, 0x37E0u) != 0u && masterId != slaveId) ? 1u : 0u;
        if (isDual) {
            ULONG grpMask     = (compBits >> 6) & 0x3FFFu;
            ULONG dualGrpMask = grpMask & ~0x3A00u; /* exclude Master-only 2PD (GRP 9) & RDI0..2 (GRP 11..13) */
            ULONG isMaster    = (ifeId == masterId) ? 1u : 0u;
            ULONG c0          = (dualGrpMask << 14) | (isMaster ? 0u : dualGrpMask);
            ULONG c1          = dualGrpMask;
            Wr32(busBase, 0x0Cu, c0);
            Wr32(busBase, 0x10u, c1);
            if (isMaster) {
                /* Master unmasks RUP bits 0..5 + active COMP_GRP buf_done bits 6..19 (including local RDI0..2 & 2PD) */
                Wr32(busBase, 0x18u, compBits | 0x0000003Fu);
            } else {
                /* Slave unmasks ONLY RUP bits 0..5 (matching 0x1c730..0x1c790) */
                st->ExpImgComp[ifeId]   = 0u;
                st->ExpStatsComp[ifeId] = 0u;
                Wr32(busBase, 0x18u, 0x0000003Fu);
            }
        } else {
            Wr32(busBase, 0x0Cu, 0u);
            Wr32(busBase, 0x10u, 0u);
            /* Unmask RUP bits 0..5 + active COMP_GRP buf_done bits 6..19 */
            Wr32(busBase, 0x18u, compBits | 0x0000003Fu);
        }
        Wr32(busBase, 0x1Cu, 0u);
    } else {
        Wr32(busBase, 0x18u, 0x000000FFu);
        Wr32(busBase, 0x1Cu, 0u);
    }
}

/*
 * Veneer 9 target (replaces HAL_ife_enable_bus_client at 0x1c9b8):
 *   Enables/disables BUS_VER3 WM (+0x00) using 0x10001 for 1D clients (RDI/stats/PD)
 *   and 0x1 for 2D clients (FULL/DISP/DS4/DS16/FD/RAW_DUMP), updating [ctx+0x3394+0x18*idx].
 */
__declspec(dllexport)
void Q2qHalIfeEnableBusClient(void *ctx, ULONG portId, ULONG enable)
{
    volatile UCHAR *busBase = CtxPtr(ctx, 0x190u);
    ULONG en = enable & 1u;
    ULONG portIdx, wmOff, enVal;

    if (portId < 0x3000u || portId > 0x3017u) return;
    portIdx = portId - 0x3000u;

    /* Dual-IFE slave skips RDI0..2 and 2PD (0x1ca00..0x1ca30) */
    if (CtxU8(ctx, 0x37E0u) != 0u && CtxU32(ctx, 0x37D8u) == CtxU32(ctx, 0x160u)) {
        if ((portId >= 0x3006u && portId <= 0x3008u) || portId == 0x3016u) {
            return;
        }
    }

    if (busBase && portId != 0x3009u) {
        wmOff = CtxU32(ctx, 0x3218u + portIdx * 4u);
        if (!en) {
            enVal = 0u;
        } else if ((portId >= 0x3005u && portId <= 0x3012u) || portId == 0x3016u) {
            enVal = 0x00010001u; /* 1D / frame-based WM enable in BUS_VER3 */
        } else {
            enVal = 0x00000001u; /* 2D image WM enable in BUS_VER3 */
        }

        Wr32(busBase, wmOff, enVal);
        if (portId == 0x3000u || portId == 0x3004u || portId == 0x3013u) {
            /* Two-plane Y+C ports: chroma plane WM sits at +0x100 */
            Wr32(busBase, wmOff + 0x100u, enVal);
        }
    }

    SetCtxU8(ctx, 0x3394u + 0x18u * portIdx, (UCHAR)en);
}

/*
 * Compute BUS_VER3 ubwc.mode_cfg (+0x48) directly from (fmt, planeIdx) matching
 * QcDeviceMFT8350.dll CamX::Titan480IFE::GetUBWCModeConfig (0x6817c0):
 *   UBWC_NV12 (0x25): 0x03 (both Y and UV), UBWC_TP10 (0x27): 0x23/0x33, UBWC_NV12_4R (0x26): 0x43/0x53.
 */
static ULONG ComputeBusVer3UbwcModeCfg(ULONG fmt, ULONG planeIdx)
{
    if (fmt == 0x25u) {
        return 0x03u; /* UBWC NV12 Y & UV */
    } else if (fmt == 0x27u) {
        return (planeIdx == 0u) ? 0x23u : 0x33u; /* UBWC TP10 Y / UV */
    } else if (fmt == 0x26u) {
        return (planeIdx == 0u) ? 0x43u : 0x53u; /* UBWC NV12_4R Y / UV */
    }
    return (planeIdx == 0u) ? 0x23u : 0x33u;
}

/*
 * Veneer 10 target (replaces HAL_ife_config_bus_client at 0x1d038):
 *   Programs BUS_VER3 WM registers (combined image_cfg_0, BUS_VER3 packer_cfg with
 *   bit-5 alignment, stride, frame_incr, imageAddrOffset, burst_limit, UBWC meta/mode_cfg).
 */
__declspec(dllexport)
void Q2qHalIfeConfigBusClient(void *ctx, PUCHAR portCfg, ULONG planeIdx, PUCHAR imgBase)
{
    volatile UCHAR *ifeBase = CtxPtr(ctx, 0x180u);
    volatile UCHAR *busBase = CtxPtr(ctx, 0x190u);
    ULONG portId, portIdx, wmOff, fmt, isUbwc, ifeId, hInit, is1D;
    ULONG irqSubPat, irqSubPer, fdPat, fdPer;
    ULONG stride, sliceH, frameIncr;
    ULONG width, height, wrStride, p, packerCfg;
    PUCHAR plane;
    volatile UCHAR *wm;

    if (!ctx || !portCfg || !busBase) return;

    portId = *(const ULONG *)(portCfg + 0xC8u);
    if (portId < 0x3000u || portId > 0x3017u) return;
    portIdx = portId - 0x3000u;
    planeIdx &= 0xFFu;
    ifeId = CtxU32(ctx, 0x160u);
    hInit = 0u;
    is1D  = ((portId >= 0x3005u && portId <= 0x3012u) || portId == 0x3016u) ? 1u : 0u;

    /* Dual-IFE slave skip for RDI0..2 and 2PD (0x1d0ac..0x1d124) */
    if (CtxU8(ctx, 0x37E0u) != 0u && CtxU32(ctx, 0x37D8u) == CtxU32(ctx, 0x160u)) {
        if (portId == 0x3016u) {
            if (ifeBase) Wr32(ifeBase, 0xFA4u, 1u);
            return;
        }
        if (portId >= 0x3006u && portId <= 0x3008u) {
            return;
        }
    }

    wmOff = CtxU32(ctx, 0x3218u + portIdx * 4u) + (planeIdx << 8);
    wm    = busBase + wmOff;
    fmt   = *(const ULONG *)(portCfg + 0xB4u);

    isUbwc = 0u;
    if (((portId == 0x3000u || portId == 0x3013u) && fmt == 0x25u) ||
        fmt == 0x26u || fmt == 0x27u) {
        isUbwc = 1u;
        SetCtxU32(ctx, 0x376Cu, 1u);
    }

    if (CtxU32(ctx, 0x37CCu) == 4u) {
        fdPer = CtxU32(ctx, 0x37D0u);
        fdPat = 1u << (fdPer & 31u);
    } else {
        fdPat = *(const ULONG *)(portCfg + 0x100u);
        fdPer = *(const ULONG *)(portCfg + 0x104u);
    }
    irqSubPat = *(const ULONG *)(portCfg + 0xF8u);
    irqSubPer = *(const ULONG *)(portCfg + 0xFCu);

    plane     = portCfg + 0x30u * planeIdx;
    stride    = *(const ULONG *)(plane + 0x2Cu);
    sliceH    = *(const ULONG *)(plane + 0x30u);
    frameIncr = stride * sliceH;
    if ((portId == 0x3000u || portId == 0x3013u) && isUbwc) {
        frameIncr = ((frameIncr + 0xFFFu) & ~0xFFFu) + *(const ULONG *)(plane + 0x38u);
    }

    {
        ULONG fullW = 0u, fullH = 0u, dispW = 0u, dispH = 0u;
        if (imgBase) {
            const volatile Q2Q_ISP_STATE *st = GetState(imgBase);
            ULONG phyIdx = GetIfePhyIdx(st, ifeId);
            if (phyIdx < 6u) {
                fullW = (ULONG)st->PhyFullW[phyIdx];
                fullH = (ULONG)st->PhyFullH[phyIdx];
                dispW = (ULONG)st->PhyDispW[phyIdx];
                dispH = (ULONG)st->PhyDispH[phyIdx];
            }
        }

        if (portId >= 0x3006u && portId <= 0x3008u) {
            width    = 0xFF01u;
            height   = 0u;
            wrStride = 0xFF01u;
        } else if (portId >= 0x300Au && portId <= 0x3012u) {
            width    = 0u;
            height   = 0u;
            wrStride = 1u;
        } else if (portId == 0x3000u && fullW != 0u && fullH != 0u) {
            width    = fullW & 0xFFFFu;
            height   = ((planeIdx == 1u) ? ((fullH + 1u) >> 1) : fullH) & 0xFFFFu;
            wrStride = stride & 0x1FFFFFu;
        } else if (portId == 0x3001u && fullW != 0u && fullH != 0u) {
            width    = ((fullW + 7u) >> 3) & 0xFFFFu;
            height   = ((fullH + 7u) >> 3) & 0xFFFFu;
            wrStride = stride & 0x1FFFFFu;
        } else if (portId == 0x3002u && fullW != 0u && fullH != 0u) {
            width    = ((fullW + 31u) >> 5) & 0xFFFFu;
            height   = ((fullH + 31u) >> 5) & 0xFFFFu;
            wrStride = stride & 0x1FFFFFu;
        } else if (portId == 0x3013u && dispW != 0u && dispH != 0u) {
            width    = dispW & 0xFFFFu;
            height   = ((planeIdx == 1u) ? ((dispH + 1u) >> 1) : dispH) & 0xFFFFu;
            wrStride = stride & 0x1FFFFFu;
        } else if (portId == 0x3014u && dispW != 0u && dispH != 0u) {
            width    = ((dispW + 7u) >> 3) & 0xFFFFu;
            height   = ((dispH + 7u) >> 3) & 0xFFFFu;
            wrStride = stride & 0x1FFFFFu;
        } else if (portId == 0x3015u && dispW != 0u && dispH != 0u) {
            width    = ((dispW + 31u) >> 5) & 0xFFFFu;
            height   = ((dispH + 31u) >> 5) & 0xFFFFu;
            wrStride = stride & 0x1FFFFFu;
        } else if (portId == 0x3001u || portId == 0x3002u ||
                   portId == 0x3014u || portId == 0x3015u) {
            ULONG rawW = *(const ULONG *)(plane + 0x24u);
            ULONG rawH = *(const ULONG *)(plane + 0x28u);
            width    = ((rawW + 7u) >> 3) & 0xFFFFu; /* BufferIOConfig stores byte width; PLAIN_64 expects 8B words */
            height   = rawH & 0xFFFFu;               /* BufferIOConfig already stores halved R2PD height */
            wrStride = stride & 0x1FFFFFu;
        } else {
            ULONG rawW = *(const ULONG *)(plane + 0x24u);
            width  = rawW & 0xFFFFu;
            height = *(const ULONG *)(plane + 0x28u) & 0xFFFFu;
            if (planeIdx == 1u && (portId == 0x3000u || portId == 0x3013u || portId == 0x3004u)) {
                ULONG h0 = *(const ULONG *)(portCfg + 0x28u) & 0xFFFFu;
                if (height == h0 && height > 1u) {
                    height = (height + 1u) >> 1; /* 4:2:0 chroma plane height = luma/2 */
                }
            }
            wrStride = stride & 0x1FFFFFu;
        }
    }

    if (portId == 0x3016u) {
        width    = 0u;
        height   = 0u;
        wrStride = 1u;
    }

    /* BUS_VER3 packer format enum (cam_vfe_bus_ver3.c:1085..1130 & Titan480IFE::GetUBWCPackerConfig 0x681810) */
    if (fmt == 0x21u || fmt == 0x27u) {
        p = 11u; /* PACKER_FMT_VER3_TP_10 (TP10 / UBWC_TP10 ONLY) */
    } else if (fmt == 0x1Fu && planeIdx == 1u &&
               (portId == 0x3000u || portId == 0x3013u || portId == 0x3004u)) {
        p = 4u;  /* PACKER_FMT_VER3_PLAIN_8_LSB_MSB_10_ODD_EVEN (NV21 UV) */
    } else if (fmt == 0x1Fu || fmt == 0x20u || fmt == 0x25u || fmt == 0x26u || fmt == 0x2Du) {
        p = 3u;  /* PACKER_FMT_VER3_PLAIN_8_LSB_MSB_10 (NV12 / NV21 Y / UBWC_NV12 / UBWC_NV12_4R / Y_ONLY) */
    } else if (fmt == 0x0Cu) {
        p = 1u;  /* PACKER_FMT_VER3_PLAIN_8 */
    } else if (fmt == 0x0Eu) {
        p = 5u;  /* PACKER_FMT_VER3_PLAIN_16_10BPP */
    } else if (fmt == 0x0Fu) {
        p = 6u;  /* PACKER_FMT_VER3_PLAIN_16_12BPP */
    } else if (fmt == 0x10u) {
        p = 7u;  /* PACKER_FMT_VER3_PLAIN_16_14BPP */
    } else if (fmt == 0x11u || portId == 0x3010u) {
        p = 8u;  /* PACKER_FMT_VER3_PLAIN_16_16BPP */
    } else if (fmt == 0x15u || fmt == 0x2Fu) {
        p = 9u;  /* PACKER_FMT_VER3_PLAIN_32 */
    } else if (fmt == 0x13u || fmt == 0x24u || fmt == 0x30u ||
               ((portId == 0x3001u || portId == 0x3002u ||
                 portId == 0x3014u || portId == 0x3015u) && fmt != 0x23u)) {
        p = 10u; /* PACKER_FMT_VER3_PLAIN_64 (PLAIN64 / CAM_FORMAT_PD10=0x24 DS4/DS16 / ARGB_16) */
    } else if (fmt == 0x14u) {
        p = (portId >= 0x3006u && portId <= 0x3008u) ? 0u : 10u;
    } else {
        p = 0u;  /* PACKER_FMT_VER3_PLAIN_128 (MIPI RAW / PLAIN16_8 / PD8=0x23) */
    }
    if (fmt == 0x0Eu || portId == 0x3003u || portId == 0x3017u) {
        p |= 0x10u; /* LSB aligned (cam_vfe_bus_ver3.c:1537,1544) */
    }
    packerCfg = (p & 0xFu) | ((p >> 4) << 5);

    /* BUS_VER3: FD plane byte offset is added in Q2qHalIfeUpdateBusAddr, NOT h_init (+0x10) */
    if (portId == 0x3004u) {
        SetCtxU32(ctx, 0x3800u + 4u * planeIdx, 0u);
    }

    /* Apply persisted Dual-IFE 2D stripe width & h_init from InitialConfig (metaData==9) */
    if (!is1D && CtxU8(ctx, 0x37E0u) != 0u && ifeId < 3u && planeIdx < 2u && imgBase) {
        volatile Q2Q_ISP_STATE *st = GetState(imgBase);
        if (st->StripeValid[ifeId] != 0u && st->StripeWidth[ifeId][portIdx][planeIdx] != 0u) {
            width = (ULONG)st->StripeWidth[ifeId][portIdx][planeIdx];
            hInit = st->StripeHinit[ifeId][portIdx][planeIdx];
        }
    }

    /* Program BUS_VER3 WM registers */
    Wr32(wm, 0x30u, irqSubPer);
    Wr32(wm, 0x34u, irqSubPat);
    Wr32(wm, 0x38u, fdPer);
    Wr32(wm, 0x3Cu, fdPat);
    Wr32(wm, 0x08u, frameIncr);
    Wr32(wm, 0x64u, 0x0000000Fu); /* burst_limit */
    Wr32(wm, 0x0Cu, ((height & 0xFFFFu) << 16) | (width & 0xFFFFu)); /* image_cfg_0 */
    Wr32(wm, 0x18u, packerCfg);   /* packer_cfg */
    Wr32(wm, 0x14u, wrStride);    /* image_cfg_2 (stride) */
    Wr32(wm, 0x10u, hInit);       /* image_cfg_1 (BUS_VER3 2D Dual-IFE h_init; 0 for Single-IFE & 1D) */

    if (isUbwc) {
        ULONG ubwcMode = ComputeBusVer3UbwcModeCfg(fmt, planeIdx);
        if (portId == 0x3000u || portId == 0x3013u) {
            SetCtxU32(ctx, 0x3810u + ((portId == 0x3013u) ? 8u : 0u) + 4u * (planeIdx & 1u), ubwcMode);
        }
        Wr32(busBase, 0x58u, 0x00001036u);                /* ubwc_static_ctrl (SM8350 LPDDR5 8-ch, HBB=16) */
        Wr32(wm, 0x1Cu, 0u);                              /* ubwc.bw_limit (0 = disabled, no zero-BW stall) */
        Wr32(wm, 0x44u, *(const ULONG *)(plane + 0x34u)); /* ubwc.meta_cfg (meta_stride) */
        Wr32(wm, 0x48u, ubwcMode);                        /* ubwc.mode_cfg_0 (computed from fmt+plane, never tileConfig) */
        Wr32(wm, 0x4Cu, 0u);                              /* ubwc.stats_ctrl */
        Wr32(wm, 0x50u, 0u);                              /* ubwc.ctrl_2 */
        Wr32(wm, 0x54u, 0u);                              /* ubwc.lossy_thresh0 */
        Wr32(wm, 0x58u, 0u);                              /* ubwc.lossy_thresh1 */
        Wr32(wm, 0x5Cu, 0u);                              /* ubwc.off_lossy_var */
        Wr32(wm, 0x60u, 9u);                              /* system_cache_cfg */
    } else if (portId == 0x3000u || portId == 0x3013u) {
        SetCtxU32(ctx, 0x3810u + ((portId == 0x3013u) ? 8u : 0u) + 4u * (planeIdx & 1u), 0u);
        Wr32(wm, 0x48u, 0u);
    }

    SetCtxU8(ctx, 0x33A8u + 0x18u * portIdx, 1u);
}

/*
 * Veneer 19 target (replaces HAL_ife_update_bus_addr at 0x1CE18):
 *   Exact BUS_VER3 address programming matching qccamisp8380.sys (0x1e560..0x1e704)
 *   and cam_vfe_bus_ver3.c (adds planeOffset for multi-plane non-UBWC ports like FD 0x3004
 *   and Dual-IFE 1D stripe byte offsets, plus UBWC metaSize to image_addr).
 */
__declspec(dllexport)
void Q2qHalIfeUpdateBusAddr(void *ctx, const UCHAR *portCfg, ULONG planeIdx, PUCHAR imgBase)
{
    volatile UCHAR *busBase;
    volatile UCHAR *wm;
    ULONG portId, portIdx, wmOff, fmt, isUbwc, ifeId;
    ULONG baseIova, planeOff, stripeOff, metaAddr, imgAddr;
    ULONGLONG raw64;

    if (!ctx || !portCfg) return;
    busBase = CtxPtr(ctx, 0x190u);
    if (!busBase) return;

    portId = *(const ULONG *)(portCfg + 0xC8u);
    if (portId < 0x3000u || portId > 0x3017u || portId == 0x3009u) return;
    portIdx  = portId - 0x3000u;
    planeIdx &= 0xFFu;
    ifeId    = CtxU32(ctx, 0x160u);

    /* Dual-IFE slave skip for RDI0..2 and 2PD */
    if (CtxU8(ctx, 0x37E0u) != 0u && CtxU32(ctx, 0x37D8u) == ifeId) {
        if ((portId >= 0x3006u && portId <= 0x3008u) || portId == 0x3016u) {
            return;
        }
    }

    wmOff = CtxU32(ctx, 0x3218u + portIdx * 4u) + (planeIdx << 8);
    wm    = busBase + wmOff;
    fmt   = *(const ULONG *)(portCfg + 0xB4u);

    isUbwc = (((portId == 0x3000u || portId == 0x3013u) && fmt == 0x25u) ||
              fmt == 0x26u || fmt == 0x27u) ? 1u : 0u;
    if (isUbwc) {
        SetCtxU32(ctx, 0x376Cu, 1u);
    }

    raw64 = *(const ULONGLONG *)(portCfg + 8u * planeIdx);
    if (*(const ULONG *)(portCfg + 0x108u) == 1u) {
        if (raw64 == 0ULL) return;
        baseIova = (ULONG)(*(const ULONGLONG *)(SIZE_T)raw64);
    } else {
        baseIova = (ULONG)raw64;
    }

    planeOff  = *(const ULONG *)(portCfg + 0x18u + 4u * planeIdx);
    if (ifeId < 3u && portIdx < 24u && planeIdx < 2u && imgBase) {
        GetState(imgBase)->BasePlaneAddr[ifeId][portIdx][planeIdx] = baseIova + planeOff;
    }
    stripeOff = 0u;
    if (CtxU8(ctx, 0x37E0u) != 0u && ifeId < 3u && imgBase &&
        ((portId >= 0x3005u && portId <= 0x3012u) || portId == 0x3016u)) {
        stripeOff = GetState(imgBase)->StripeByteOff[ifeId][portIdx];
    }
    metaAddr = baseIova + planeOff + stripeOff;
    imgAddr  = isUbwc ? (metaAddr + *(const ULONG *)(portCfg + 0x30u * planeIdx + 0x38u)) : metaAddr;

    Wr32(wm, 0x04u, imgAddr);
    if (isUbwc) {
        Wr32(wm, 0x40u, metaAddr);
    }
}

/*
 * Veneer 22 target (replaces HAL_ife_update_stripe_cfg at 0x1D870):
 *   Native BUS_VER3 Dual-IFE stripe programming matching cam_vfe_bus_ver3.c:3081-3108,3409-3429
 *   and QcDeviceMFT8350.dll IFENode::ProgramStripeConfig (0x33C898):
 *     - Reads numPorts from stripeCfg+0x00 (25 for Titan 580, 19 for Titan 480).
 *     - Master [ctx+0x37DC] uses stripe block 0 (Left); Slave [ctx+0x37D8] uses block 1 (Right).
 *     - All 2D line-based WMs (0x3000..0x3004, 0x3013..0x3015, 0x3017) persist & program
 *       image_cfg_0.width = bufWidth and image_cfg_1 (h_init, +0x10) = addrOrHinit.
 *     - All 1D frame/index-based WMs (0x3005..0x3012, 0x3016) keep h_init = 0 and add
 *       addrOrHinit as StripeByteOff to image_addr (+0x04).
 */
__declspec(dllexport)
void Q2qHalIfeUpdateStripeCfg(void *ctx, const UCHAR *stripeCfg, PUCHAR imgBase)
{
    volatile UCHAR *busBase;
    volatile Q2Q_ISP_STATE *st;
    ULONG ifeId, masterId, slaveId, stripeIdx, isSlave, numPorts;
    ULONG p, pl, i;

    if (!ctx || !stripeCfg || !imgBase) return;
    busBase = CtxPtr(ctx, 0x190u);
    if (!busBase) return;

    ifeId = CtxU32(ctx, 0x160u);
    if (ifeId >= 3u) return;

    st        = GetState(imgBase);
    masterId  = CtxU32(ctx, 0x37DCu);
    slaveId   = CtxU32(ctx, 0x37D8u);
    stripeIdx = (ifeId == masterId) ? 0u : 1u;
    isSlave   = (ifeId == slaveId && masterId != slaveId) ? 1u : 0u;
    numPorts  = *(const ULONG *)(stripeCfg + 0x00u);
    if (numPorts == 0u || numPorts > 48u) numPorts = 25u;

    for (i = 0u; i < 24u; i++) {
        st->StripeByteOff[ifeId][i]  = 0u;
        st->StripeWidth[ifeId][i][0] = 0u;
        st->StripeWidth[ifeId][i][1] = 0u;
        st->StripeHinit[ifeId][i][0] = 0u;
        st->StripeHinit[ifeId][i][1] = 0u;
    }
    st->StripeChromaOff[ifeId] = 0u;

    for (p = 0u; p < numPorts; p++) {
        for (pl = 0u; pl < 3u; pl++) {
            const UCHAR *e = stripeCfg + 0x18u + ((stripeIdx * numPorts + p) * 3u + pl) * 0x10u;
            ULONG addrOrHinit = *(const ULONG *)(e + 0x00u);
            ULONG bufWidth    = *(const ULONG *)(e + 0x04u);
            ULONG portId      = *(const ULONG *)(e + 0x0Cu);
            ULONG portIdx, wmOff, curCfg0;
            volatile UCHAR *wm;

            if (portId < 0x3000u || portId > 0x3017u || portId == 0x3009u) continue;
            if (isSlave && ((portId >= 0x3006u && portId <= 0x3008u) || portId == 0x3016u)) {
                continue;
            }

            portIdx = portId - 0x3000u;
            wmOff   = CtxU32(ctx, 0x3218u + portIdx * 4u) + (pl << 8);
            wm      = busBase + wmOff;

            if ((portId >= 0x3005u && portId <= 0x3012u) || portId == 0x3016u) {
                if (pl == 0u) {
                    Wr32(wm, 0x10u, 0u);
                    st->StripeByteOff[ifeId][portIdx] = addrOrHinit;
                    if (st->BasePlaneAddr[ifeId][portIdx][0] != 0u) {
                        Wr32(wm, 0x04u, st->BasePlaneAddr[ifeId][portIdx][0] + addrOrHinit);
                    }
                }
            } else {
                ULONG validPlane = (portId == 0x3000u || portId == 0x3004u || portId == 0x3013u)
                                 ? (pl < 2u) : (pl == 0u);
                if (validPlane && bufWidth != 0u) {
                    st->StripeWidth[ifeId][portIdx][pl] = (USHORT)(bufWidth & 0xFFFFu);
                    st->StripeHinit[ifeId][portIdx][pl] = addrOrHinit;
                    st->StripeValid[ifeId] = 1u;
                    curCfg0 = Rd32(wm, 0x0Cu);
                    Wr32(wm, 0x0Cu, (curCfg0 & 0xFFFF0000u) | (bufWidth & 0xFFFFu));
                    Wr32(wm, 0x10u, addrOrHinit);
                }
            }
        }
    }
}

/*
 * Veneer 20 target (replaces HAL_ife_update_ubwc_v1 at 0x1DBA8):
 *   BUS_VER3 UBWC v1 programming (matching qccamisp8380.sys 0x1f108..0x1f320).
 */
__declspec(dllexport)
void Q2qHalIfeUpdateUbwcV1(void *ctx, const UCHAR *ubwcCfg)
{
    volatile UCHAR *busBase;
    ULONG numPorts, p, pl, isDual;

    if (!ctx || !ubwcCfg) return;
    busBase = CtxPtr(ctx, 0x190u);
    if (!busBase) return;

    numPorts = *(const ULONG *)(ubwcCfg + 0x04u);
    if (numPorts == 0u) return;
    if (numPorts > 8u) numPorts = 8u;
    isDual = (CtxU8(ctx, 0x37E0u) != 0u) ? 1u : 0u;

    for (p = 0u; p < numPorts; p++) {
        for (pl = 0u; pl < 2u; pl++) {
            const UCHAR *e = ubwcCfg + ((p * 2u) + pl) * 0x28u;
            ULONG portId = *(const ULONG *)(e + 0x08u);
            ULONG wmOff;
            volatile UCHAR *wm;
            if (portId < 0x3000u || portId > 0x3017u || portId == 0x3009u) continue;
            ULONG savedMode = (portId == 0x3000u || portId == 0x3013u)
                ? CtxU32(ctx, 0x3810u + ((portId == 0x3013u) ? 8u : 0u) + 4u * (pl & 1u))
                : 0u;
            ULONG pktPacker = *(const ULONG *)(e + 0x18u);
            ULONG rawMode = *(const ULONG *)(e + 0x1Cu);
            ULONG modeCfg = (savedMode != 0u)
                ? savedMode
                : (((rawMode & ~0x7Fu) == 0u && (rawMode & 0x3u) != 0u)
                    ? (rawMode | 0x3u)
                    : ((pl == 0u) ? 0x23u : 0x33u));
            ULONG packerCfg = (pktPacker == 3u || pktPacker == 0x0Bu)
                ? pktPacker
                : (((modeCfg & 0x70u) == 0x20u || (modeCfg & 0x70u) == 0x30u) ? 0x0Bu : 0x03u);
            wmOff = CtxU32(ctx, 0x3218u + (portId - 0x3000u) * 4u) + (pl << 8);
            wm    = busBase + wmOff;
            if (!isDual) {
                Wr32(wm, 0x10u, *(const ULONG *)(e + 0x28u)); /* h_init */
            }
            Wr32(wm, 0x18u, packerCfg);                          /* packer_cfg (3=NV12/NV12_4R, 0xB=TP10) */
            Wr32(wm, 0x44u, *(const ULONG *)(e + 0x0Cu));        /* ubwc.meta_cfg */
            Wr32(wm, 0x48u, modeCfg);                            /* ubwc.mode_cfg_0 */
            Wr32(wm, 0x50u, 0u);                                 /* ubwc.ctrl_2 */
            Wr32(wm, 0x1Cu, 0u);                                 /* ubwc.bw_limit */
            Wr32(wm, 0x60u, 9u);                                 /* system_cache_cfg */
        }
    }
}

/*
 * Veneer 21 target (replaces HAL_ife_update_ubwc_v2 at 0x1DE20):
 *   BUS_VER3 UBWC v2 programming (matching qccamisp8380.sys 0x1f328..0x1f5cc and
 *   cam_vfe_bus_ver3.c 2899..2942 / 3292..3376; prevents bw_limit=0x1 zero-BW stall).
 */
__declspec(dllexport)
void Q2qHalIfeUpdateUbwcV2(void *ctx, const UCHAR *ubwcCfg)
{
    volatile UCHAR *busBase;
    ULONG numPorts, p, pl, isDual;

    if (!ctx || !ubwcCfg) return;
    busBase = CtxPtr(ctx, 0x190u);
    if (!busBase) return;

    numPorts = *(const ULONG *)(ubwcCfg + 0x04u);
    if (numPorts == 0u) return;
    if (numPorts > 8u) numPorts = 8u;
    isDual = (CtxU8(ctx, 0x37E0u) != 0u) ? 1u : 0u;

    for (p = 0u; p < numPorts; p++) {
        for (pl = 0u; pl < 2u; pl++) {
            const UCHAR *e = ubwcCfg + ((p * 2u) + pl) * 0x50u;
            ULONG portId = *(const ULONG *)(e + 0x08u);
            ULONG wmOff, bwLim;
            volatile UCHAR *wm;
            if (portId < 0x3000u || portId > 0x3017u || portId == 0x3009u) continue;
            ULONG savedMode = (portId == 0x3000u || portId == 0x3013u)
                ? CtxU32(ctx, 0x3810u + ((portId == 0x3013u) ? 8u : 0u) + 4u * (pl & 1u))
                : 0u;
            ULONG pktPacker = *(const ULONG *)(e + 0x18u);
            ULONG rawMode = *(const ULONG *)(e + 0x1Cu);
            ULONG modeCfg = (savedMode != 0u)
                ? savedMode
                : (((rawMode & ~0x7Fu) == 0u && (rawMode & 0x3u) != 0u)
                    ? (rawMode | 0x3u)
                    : ((pl == 0u) ? 0x23u : 0x33u));
            ULONG packerCfg = (pktPacker == 3u || pktPacker == 0x0Bu)
                ? pktPacker
                : (((modeCfg & 0x70u) == 0x20u || (modeCfg & 0x70u) == 0x30u) ? 0x0Bu : 0x03u);
            wmOff = CtxU32(ctx, 0x3218u + (portId - 0x3000u) * 4u) + (pl << 8);
            wm    = busBase + wmOff;
            if (!isDual) {
                Wr32(wm, 0x10u, *(const ULONG *)(e + 0x28u)); /* h_init */
            }
            Wr32(wm, 0x18u, packerCfg);                          /* packer_cfg (3=NV12/NV12_4R, 0xB=TP10) */
            Wr32(wm, 0x44u, *(const ULONG *)(e + 0x0Cu));        /* ubwc.meta_cfg */
            Wr32(wm, 0x48u, modeCfg);                            /* ubwc.mode_cfg_0 */
            Wr32(wm, 0x4Cu, *(const ULONG *)(e + 0x38u));        /* ubwc.stats_ctrl */
            Wr32(wm, 0x50u, *(const ULONG *)(e + 0x34u));        /* ubwc.ctrl_2 */
            Wr32(wm, 0x54u, *(const ULONG *)(e + 0x3Cu));        /* ubwc.lossy_thresh0 */
            Wr32(wm, 0x58u, *(const ULONG *)(e + 0x40u));        /* ubwc.lossy_thresh1 */
            Wr32(wm, 0x5Cu, *(const ULONG *)(e + 0x44u));        /* ubwc.off_lossy_var */
            bwLim = *(const ULONG *)(e + 0x48u);
            Wr32(wm, 0x1Cu, ((bwLim >> 1) != 0u) ? bwLim : 0u);  /* ubwc.bw_limit (disable zero-limit 0x1) */
            Wr32(wm, 0x60u, 9u);                                 /* system_cache_cfg */
        }
    }
}

/*
 * Programs KMD-owned SM8350 vfe580 core_cfg_0 (+0x002C) and CAMIF epoch_irq_cfg (+0x2680)
 * that UMD CDM never writes (leaves CAMIF operating_mode=0 DISABLED and Epoch0=0).
 */
static void Q2qProgramVfe580CoreAndEpoch(void *ctx, PUCHAR imgBase)
{
    volatile UCHAR *ifeBase = CtxPtr(ctx, 0x180u);
    ULONG ifeId = CtxU32(ctx, 0x160u);
    ULONG coreCfg0, h, e0, e1;
    USHORT firstLine, lastLine;

    if (!ifeBase || ifeId >= 4u) return;

    /* Dual-IFE Master IFE0: QcDeviceMFT8350 omits vfe580 PP_CLC_CAMIF from IFE0 BL[2]; enable when missing */
    if ((Rd32(ifeBase, 0x2660u) & 0x0101u) != 0x0101u) {
        ULONG pixPat = 1u;
        if (imgBase) {
            const volatile Q2Q_ISP_STATE *st = GetState(imgBase);
            ULONG phyIdx = GetIfePhyIdx(st, ifeId);
            if (phyIdx < 6u) {
                pixPat = (ULONG)st->PhyPixPat[phyIdx];
            }
        }
        Wr32(ifeBase, 0x2668u, 0u);
        Wr32(ifeBase, 0x266Cu, 0u);
        Wr32(ifeBase, 0x2670u, 0u);
        Wr32(ifeBase, 0x2674u, 0u);
        Wr32(ifeBase, 0x2678u, 0u);
        Wr32(ifeBase, 0x267Cu, 0xFFFFFFFFu); /* irq_subsample_pattern */
        Wr32(ifeBase, 0x2660u, ((pixPat & 7u) << 24) | 0x0101u); /* en=1 | ife_out_en=1 | pix_pattern */
        Wr32(ifeBase, 0x0030u, Rd32(ifeBase, 0x0030u) | 0x10u);  /* core_cfg_1 |= MODULE_LENS_EN */
    }

    /* vfe580 core_cfg_0 (+0x002C):
     *   bits[12:11] = 01 (CAMIF ONLINE STREAMING -> 0x00000800)
     *   bits[30:27] = 0xF (downscaler R2PD enable -> 0x78000000)
     *   Dual-IFE: BIT(3)=dual_ife_pix_en, BIT(4)=pp_extern_reg_update (slave),
     *             bits[20:18]=((otherId & 3) + 1) dual_ife_sync_sel. */
    coreCfg0 = (Rd32(ifeBase, 0x002Cu) & 0x07E3E7E0u) | 0x78000800u;
    if (CtxU8(ctx, 0x37E0u) != 0u) {
        ULONG masterId = CtxU32(ctx, 0x37DCu);
        ULONG slaveId  = CtxU32(ctx, 0x37D8u);
        ULONG isSlave  = (slaveId == ifeId && masterId != ifeId) ? 1u : 0u;
        ULONG otherId  = isSlave ? masterId : slaveId;
        coreCfg0 |= (1u << 3);
        /* Do NOT set BIT(4) pp_extern_reg_update: both IFE0 & IFE1 receive direct reg_update_cmd writes */
        coreCfg0 |= (((otherId & 3u) + 1u) << 18);
    }
    Wr32(ifeBase, 0x002Cu, coreCfg0);

    /* vfe580 CAMIF epoch_irq_cfg (+0x2680): epoch0 = h/2, epoch1 = 3h/4 */
    firstLine = *(const USHORT *)((const UCHAR *)ctx + 0xB8u);
    lastLine  = *(const USHORT *)((const UCHAR *)ctx + 0xBAu);
    h = (lastLine > firstLine) ? (ULONG)(lastLine - firstLine + 1u) : CtxU32(ctx, 0x1C0u);
    if (h < 8u || h > 16384u) h = 1080u;
    e0 = h >> 1;
    e1 = (h * 3u) >> 2;
    Wr32(ifeBase, 0x2680u, ((e1 & 0x3FFFu) << 16) | (e0 & 0x3FFFu));
}

/*
 * Veneer 11 target (hook 0x16d14..0x16e23 in StreamOn):
 *   Arms top & BUS_VER3 IRQ masks, programs vfe580 core_cfg_0 & epoch_irq_cfg,
 *   enables BUS_VER3 CGC overrides, and strobes vfe580 reg_update_cmd (+0x34).
 */
__declspec(dllexport)
void Q2qHalIfeStreamOnTrigger(void *ctx, PUCHAR imgBase)
{
    volatile UCHAR *ifeBase = CtxPtr(ctx, 0x180u);
    volatile UCHAR *busBase = CtxPtr(ctx, 0x190u);
    volatile Q2Q_ISP_STATE *st = GetState(imgBase);
    ULONG rdiMask, regUpd;

    st->DiagStreamOn++;
    (void)Q2qHalIfeSetIrqMask(ctx);
    Q2qHalIfeSetBusCompMask(ctx, imgBase);
    Q2qProgramVfe580CoreAndEpoch(ctx, imgBase);

    if (busBase) {
        Wr32(busBase, 0x08u, 0x03FFFFFFu); /* cgc_ovd */
    }
    if (ifeBase) {
        rdiMask = CtxU32(ctx, 0x3640u) & 0x7u;
        /* vfe580 reg_update_cmd: BIT(0)=CAMIF | BIT(1..3)=RDI0..2 | BIT(5)=PDLIB | BIT(6)=LCR */
        regUpd = 0x00000061u | (rdiMask << 1);
        Wr32(ifeBase, 0x34u, regUpd);
    }
}

/*
 * Veneer 18 target (hook 0x16e2c after 0x17c80 enables all BUS_VER3 WMs):
 *   Refreshes BUS_VER3 comp masks, writes vfe580 core_cfg_0 (+0x002C) &
 *   epoch_irq_cfg (+0x2680), barriers, and strobes vfe580 reg_update_cmd (+0x0034)
 *   right before 0x16e60 arms CSID.
 */
__declspec(dllexport)
ULONG Q2qHalIfePostWmStreamOn(void *ctx, PUCHAR imgBase)
{
    volatile UCHAR *ifeBase = CtxPtr(ctx, 0x180u);
    volatile UCHAR *busBase = CtxPtr(ctx, 0x190u);
    ULONG ifeId = CtxU32(ctx, 0x160u);
    ULONG rdiMask, regUpd;

    /* Dual-IFE Slave: explicitly disable RDI0..2 and 2PD WMs that may have been configured during reqId=1 before isDual=1 */
    if (CtxU8(ctx, 0x37E0u) != 0u && CtxU32(ctx, 0x37D8u) == ifeId && CtxU32(ctx, 0x37DCu) != ifeId) {
        static const ULONG kSlaveSkipIdx[4] = { 6u, 7u, 8u, 0x16u };
        ULONG k;
        for (k = 0u; k < 4u; k++) {
            ULONG pidx = kSlaveSkipIdx[k];
            if (busBase) {
                Wr32(busBase, CtxU32(ctx, 0x3218u + pidx * 4u), 0u);
            }
            SetCtxU8(ctx, 0x3394u + 0x18u * pidx, 0u);
        }
        if (CtxU8(ctx, 0x33A8u + 0x18u * 0x16u) != 0u && ifeBase) {
            Wr32(ifeBase, 0xFA4u, 1u);
        }
    }

    Q2qHalIfeSetBusCompMask(ctx, imgBase);
    Q2qProgramVfe580CoreAndEpoch(ctx, imgBase);
    if (busBase) {
        Wr32(busBase, 0x08u, 0x03FFFFFFu); /* cgc_ovd */
    }
    __dmb(0xFu);
    if (ifeBase) {
        rdiMask = CtxU32(ctx, 0x3640u) & 0x7u;
        /* vfe580 reg_update_cmd: BIT(0)=CAMIF | BIT(1..3)=RDI0..2 | BIT(5)=PDLIB | BIT(6)=LCR */
        regUpd = (ifeId >= 4u) ? (0x0000001Eu | (rdiMask << 1)) : (0x0000006Fu | (rdiMask << 1));
        Wr32(ifeBase, 0x34u, regUpd);
        __dmb(0xFu);
    }
    return 0u;
}

/*
 * Veneer 12 target (hook 0x17908..0x1793b in StreamOff):
 *   Zeroes bus IRQ shadow masks, disables & clears BUS_VER3 IRQs, and resets
 *   per-IFE comp tracking in .data slack.
 */
__declspec(dllexport)
void Q2qHalIfeStreamOffBus(void *ctx, PUCHAR imgBase)
{
    volatile UCHAR *busBase = CtxPtr(ctx, 0x190u);
    volatile Q2Q_ISP_STATE *st = GetState(imgBase);
    ULONG ifeId = ClampIfeId(ctx);
    ULONG i;

    st->DiagStreamOff++;
    SetCtxU32(ctx, 0x1A4u, 0u);
    SetCtxU32(ctx, 0x1A8u, 0u);
    SetCtxU32(ctx, 0x1ACu, 0u);

    st->ExpImgComp[ifeId]    = 0u;
    st->ExpStatsComp[ifeId]  = 0u;
    st->SeenImgComp[ifeId]   = 0u;
    st->SeenStatsComp[ifeId] = 0u;
    if (ifeId < 3u) {
        st->StripeValid[ifeId] = 0u;
        for (i = 0u; i < 24u; i++) {
            st->StripeByteOff[ifeId][i]    = 0u;
            st->BasePlaneAddr[ifeId][i][0] = 0u;
            st->BasePlaneAddr[ifeId][i][1] = 0u;
            st->StripeWidth[ifeId][i][0]   = 0u;
            st->StripeWidth[ifeId][i][1]   = 0u;
            st->StripeHinit[ifeId][i][0]   = 0u;
            st->StripeHinit[ifeId][i][1]   = 0u;
        }
        st->StripeChromaOff[ifeId] = 0u;
    }

    if (busBase) {
        Wr32(busBase, 0x18u, 0u);
        Wr32(busBase, 0x1Cu, 0u);
        Wr32(busBase, 0x20u, 0xFFFFFFFFu);
        Wr32(busBase, 0x24u, 0xFFFFFFFFu);
        Wr32(busBase, 0x30u, 1u);
    }
}

/*
 * Alignment-safe & /NODEFAULTLIB-safe memory helpers (prevent MSVC /O2 from
 * synthesizing external memset/memcpy imports and avoid unaligned faults on
 * non-cached SMMU HFI shared memory).
 */
static __forceinline void ZeroMem(void *dst, ULONG len)
{
    ULONG i;
    if ((((ULONG)(ULONGLONG)dst | len) & 3u) == 0u) {
        volatile ULONG *d32 = (volatile ULONG *)dst;
        ULONG n32 = len >> 2;
        for (i = 0u; i < n32; i++) d32[i] = 0u;
    } else {
        volatile UCHAR *d8 = (volatile UCHAR *)dst;
        for (i = 0u; i < len; i++) d8[i] = 0u;
    }
}

static __forceinline void CopyMem(void *dst, const void *src, ULONG len)
{
    ULONG i;
    if ((((ULONG)(ULONGLONG)dst | (ULONG)(ULONGLONG)src | len) & 3u) == 0u) {
        volatile ULONG *d32 = (volatile ULONG *)dst;
        const ULONG *s32 = (const ULONG *)src;
        ULONG n32 = len >> 2;
        for (i = 0u; i < n32; i++) d32[i] = s32[i];
    } else {
        volatile UCHAR *d8 = (volatile UCHAR *)dst;
        const UCHAR *s8 = (const UCHAR *)src;
        for (i = 0u; i < len; i++) d8[i] = s8[i];
    }
}

static __forceinline PUCHAR RdPtrUnaligned(const void *p)
{
    const ULONG *u = (const ULONG *)p;
    ULONGLONG v = (ULONGLONG)u[0] | ((ULONGLONG)u[1] << 32);
    return (PUCHAR)v;
}

static __forceinline ULONG MapMipiDtToCsidFmt(UCHAR dt)
{
    switch (dt) {
    case 0x28u: return 1u;  /* RAW6 */
    case 0x2Au: return 2u;  /* RAW8 */
    case 0x2Bu: return 3u;  /* RAW10 */
    case 0x2Cu: return 4u;  /* RAW12 */
    case 0x2Du: return 5u;  /* RAW14 */
    case 0x2Eu: return 6u;  /* RAW16 */
    case 0x2Fu: return 7u;  /* RAW20 */
    case 0x1Eu: return 30u; /* YUV422-8 */
    case 0x1Fu: return 31u; /* YUV422-10 */
    default:    return 3u;  /* RAW10 */
    }
}

/*
 * Veneer 13 target (hook 0x189cc in csid_hal_config):
 *   Populates [hwCtx + 0x366C] from the active CSID path's MIPI CSI-2 dataType
 *   when TPG is disabled (leaves [hwCtx + 0x366C] == 0, causing Unsupported format 0).
 */
__declspec(dllexport)
void Q2qCsidFixFormat(void *hwCtx, const UCHAR *csidCfg, PUCHAR imgBase)
{
    ULONG k, fmt = 0u;

    if (!hwCtx || !csidCfg) return;
    if (imgBase) {
        ULONG ifeId = CtxU32(hwCtx, 0x160u);
        ULONG phyIdx = (ULONG)(csidCfg[1] & 7u);
        if (ifeId < 4u && phyIdx < 6u) {
            GetState(imgBase)->IfePhyIdx[ifeId] = (UCHAR)(phyIdx + 1u);
        }
    }
    if (CtxU32(hwCtx, 0x366Cu) != 0u) return;

    for (k = 0u; k < 5u; k++) {
        const UCHAR *path = csidCfg + 0x10u + k * 0x34u;
        if (path[0] != 0u) {
            fmt = MapMipiDtToCsidFmt(path[0x0Au]);
            break;
        }
    }
    if (fmt == 0u) {
        for (k = 0u; k < 5u; k++) {
            const UCHAR *path = csidCfg + 0x10u + k * 0x34u;
            if (path[0x0Au] != 0u) {
                fmt = MapMipiDtToCsidFmt(path[0x0Au]);
                break;
            }
        }
    }
    if (fmt == 0u) {
        fmt = 3u; /* RAW10 fallback */
    }

    SetCtxU32(hwCtx, 0x366Cu, fmt);
    if (imgBase) {
        GetState(imgBase)->DiagCsidFixFmt++;
    }
}

/* SC8280XP (Titan 480) -> SM8350 (Titan 580) HFI lookup tables (.rdata merged into .text) */
static const UCHAR kIpePortMap[33] = {
    0u,  1u,  2u,  3u,  4u,  5u,  6u,  7u,
    8u,  9u, 10u, 11u, 12u, 13u, 14u, 15u,
   16u, 52u, 17u, 18u, 19u, 20u, 21u, 22u,
   23u, 24u, 58u, 59u, 53u, 54u, 49u, 50u,
   51u
};

static const UCHAR kIpeCoordMap[22] = {
    0u,  1u,  2u,  3u,  4u,  5u,  6u,  7u,
    8u, 16u, 17u, 18u, 19u, 20u, 21u, 22u,
   23u, 24u, 26u, 27u, 28u, 25u
};

static const UCHAR kIpeFmtMap[17] = {
    0u,  1u,  2u,  3u,  4u,  5u,  6u,  7u,
    8u, 17u, 18u, 19u, 20u, 21u, 22u,  9u,
   23u
};

static void TranslateIpeConfigIoData(PUCHAR dst, const UCHAR *src)
{
    ULONG i;

    ZeroMem(dst, 0x1F58u);
    for (i = 0u; i < 33u; i++) {
        CopyMem(dst + (ULONG)kIpePortMap[i] * 0x60u, src + i * 0x60u, 0x60u);
    }
    CopyMem(dst + 0x1680u, src + 0x0C60u, 0x20u); /* stabilizationMargins..numExtraPasses */
    *(volatile ULONG *)(dst + 0x169Cu) = 0u;      /* numExtraPasses = 0 */
}

/*
 * Veneer 14 target (hook 0x6a6d0 in HFI IPE ConfigIO):
 *   Translates 0xEC8-byte SC8280XP _IpeConfigIo -> 0x1F60-byte SM8350 _IpeConfigIo
 *   in-place inside the 0x2000-byte HFI scratch packet buffer and sets nSize=0x1F84.
 */
__declspec(dllexport)
void Q2qHfiTranslateIpeConfigIo(PUCHAR dst, const UCHAR *src, PUCHAR imgBase)
{
    if (!dst || !src) return;

    TranslateIpeConfigIoData(dst, src);
    CopyMem(dst + 0x1F58u, src + 0x0EC0u, 8u); /* userArg */
    *(volatile ULONG *)(dst - 0x24u) = 0x1F84u; /* pkt->nSize = 0x24 + 0x1F60 */
    __dmb(0xFu);

    if (imgBase) {
        GetState(imgBase)->DiagHfiIpeCfgIo++;
    }
}

/*
 * Veneer 24 target (hook 0x21f00 before HfiSendCmd 0x69f78 for HFI MEM_MAP opcode 0x0E):
 *   Records persistent Non-CPU SMMU (iova, size, va) pools from stack [spCaller + 0xDC/0xE0]
 *   so ResolvePktIova resolves IQ-module CDM buffers that omit per-frame cam_patch_desc.
 */
__declspec(dllexport)
void Q2qHfiRecordMemMap(PUCHAR spCaller, PUCHAR imgBase)
{
    volatile Q2Q_ISP_STATE *st;
    ULONG count, i;

    if (!spCaller || !imgBase) return;
    count = *(const ULONG *)(spCaller + 0xDCu);
    if (count == 0u || count > 16u) return;

    st = GetState(imgBase);
    for (i = 0u; i < count; i++) {
        const UCHAR *ent = spCaller + 0xE0u + i * 0x14u;
        PUCHAR bd        = RdPtrUnaligned(ent + 0x00u);
        ULONG  off       = *(const ULONG *)(ent + 0x08u);
        ULONG  sz        = *(const ULONG *)(ent + 0x0Cu);
        ULONG  bIova, mapIova, freeIdx, m;
        PUCHAR bVa, mapVa;
        ULONGLONG a0, a1;

        if (!bd || sz == 0u) continue;
        bIova = (ULONG)(*(const ULONGLONG *)(bd + 0x00u));
        bVa   = *(PUCHAR const *)(bd + 0x08u);
        if (!bVa || bIova == 0u) continue;

        mapIova = bIova + off;
        mapVa   = bVa + off;
        a0      = (ULONGLONG)mapIova;
        a1      = a0 + (ULONGLONG)sz;
        freeIdx = 0xFFFFFFFFu;

        for (m = 0u; m < 64u; m++) {
            ULONG mSz = st->MemMap[m].Size;
            if (mSz != 0u) {
                ULONGLONG b0 = (ULONGLONG)st->MemMap[m].Iova;
                ULONGLONG b1 = b0 + (ULONGLONG)mSz;
                if (a0 < b1 && b0 < a1) {
                    st->MemMap[m].Iova = 0u;
                    st->MemMap[m].Size = 0u;
                    st->MemMap[m].Va   = (PUCHAR)0;
                    if (freeIdx == 0xFFFFFFFFu) freeIdx = m;
                }
            } else if (freeIdx == 0xFFFFFFFFu) {
                freeIdx = m;
            }
        }
        if (freeIdx == 0xFFFFFFFFu) {
            freeIdx = (st->MemMapCursor++) & 63u;
        }
        st->MemMap[freeIdx].Va   = mapVa;
        st->MemMap[freeIdx].Iova = mapIova;
        st->MemMap[freeIdx].Size = sz;
        st->DiagMemMap++;
    }
    __dmb(0xFu);
}

/*
 * Veneer 25/26 target (hooks 0x223d8 & 0x66a94 before HfiSendCmd 0x69f78 for MEM_UNMAP 0x0F):
 *   Invalidates unmapped SMMU ranges from MemMap[64] so stale kernel VAs never match.
 */
__declspec(dllexport)
void Q2qHfiRecordMemUnmap(const UCHAR *payload, PUCHAR imgBase)
{
    volatile Q2Q_ISP_STATE *st;
    ULONG count, i;

    if (!payload || !imgBase) return;
    count = *(const ULONG *)(payload + 0x08u);
    if (count == 0u || count > 64u) return;

    st = GetState(imgBase);
    for (i = 0u; i < count; i++) {
        ULONG uIova = *(const ULONG *)(payload + 0x0Cu + i * 8u);
        ULONG uSz   = *(const ULONG *)(payload + 0x10u + i * 8u);
        ULONGLONG a0, a1;
        ULONG m;

        if (uIova == 0u || uSz == 0u) continue;
        a0 = (ULONGLONG)uIova;
        a1 = a0 + (ULONGLONG)uSz;
        for (m = 0u; m < 64u; m++) {
            ULONG mSz = st->MemMap[m].Size;
            if (mSz != 0u) {
                ULONGLONG b0 = (ULONGLONG)st->MemMap[m].Iova;
                ULONGLONG b1 = b0 + (ULONGLONG)mSz;
                if (a0 < b1 && b0 < a1) {
                    st->MemMap[m].Iova = 0u;
                    st->MemMap[m].Size = 0u;
                    st->MemMap[m].Va   = (PUCHAR)0;
                    st->DiagMemUnmap++;
                }
            }
        }
    }
    __dmb(0xFu);
}

static PUCHAR ResolvePktIova(const UCHAR *pkt, PUCHAR imgBase, ULONG targetIova)
{
    ULONG patchOff, numPatches, cmdOff, numCmd, k;

    if (targetIova == 0u) return (PUCHAR)0;

    if (pkt) {
        patchOff   = *(const ULONG *)(pkt + 0x28u);
        numPatches = *(const ULONG *)(pkt + 0x2Cu);
        if (numPatches > 512u) numPatches = 512u;

        /* Pass 1: exact match in cam_patch_desc (bIova + srcOff == targetIova) */
        for (k = 0u; k < numPatches; k++) {
            const UCHAR *patch = pkt + 0x6Cu + patchOff + k * 0x18u;
            PUCHAR srcBd = RdPtrUnaligned(patch + 0x0Cu);
            ULONG srcOff = *(const ULONG *)(patch + 0x14u);
            if (srcBd) {
                ULONG bIova = (ULONG)(*(const ULONGLONG *)(srcBd + 0x00u));
                PUCHAR bVa  = *(PUCHAR const *)(srcBd + 0x08u);
                if (bVa && (bIova + srcOff) == targetIova) {
                    return bVa + srcOff;
                }
            }
        }

        /* Pass 2: range containment in cam_patch_desc (< 8 MiB for 4.65 MiB IPE cmd pool) */
        for (k = 0u; k < numPatches; k++) {
            const UCHAR *patch = pkt + 0x6Cu + patchOff + k * 0x18u;
            PUCHAR srcBd = RdPtrUnaligned(patch + 0x0Cu);
            if (srcBd) {
                ULONG bIova = (ULONG)(*(const ULONGLONG *)(srcBd + 0x00u));
                PUCHAR bVa  = *(PUCHAR const *)(srcBd + 0x08u);
                if (bVa && targetIova >= bIova && (targetIova - bIova) < 0x800000u) {
                    return bVa + (targetIova - bIova);
                }
            }
        }

        /* Pass 3: cmd_buf_desc array */
        cmdOff = *(const ULONG *)(pkt + 0x18u);
        numCmd = *(const ULONG *)(pkt + 0x1Cu);
        if (numCmd > 32u) numCmd = 32u;
        for (k = 0u; k < numCmd; k++) {
            const UCHAR *c = pkt + 0x6Cu + cmdOff + k * 0x1Cu;
            PUCHAR bd = RdPtrUnaligned(c + 0x00u);
            ULONG endOff = *(const ULONG *)(c + 0x08u) + *(const ULONG *)(c + 0x10u);
            if (bd) {
                ULONG bIova = (ULONG)(*(const ULONGLONG *)(bd + 0x00u));
                PUCHAR bVa  = *(PUCHAR const *)(bd + 0x08u);
                if (bVa && targetIova >= bIova && (targetIova - bIova) < endOff) {
                    return bVa + (targetIova - bIova);
                }
            }
        }
    }

    /* Pass 4: persistent HFI MEM_MAP Non-CPU SMMU pool table */
    if (imgBase) {
        volatile Q2Q_ISP_STATE *st = GetState(imgBase);
        for (k = 0u; k < 64u; k++) {
            ULONG  mIova = st->MemMap[k].Iova;
            ULONG  mSz   = st->MemMap[k].Size;
            PUCHAR mVa   = st->MemMap[k].Va;
            if (mVa && mSz != 0u && targetIova >= mIova && (targetIova - mIova) < mSz) {
                st->DiagMemMapHit++;
                return mVa + (targetIova - mIova);
            }
        }
    }

    return (PUCHAR)0;
}

static void TranslateIpeModule1d(PUCHAR dst_m, const UCHAR *src_m, ULONG ispUpscaleEn)
{
    USHORT inLen  = *(const USHORT *)(src_m + 0x000u);
    USHORT outLen = *(const USHORT *)(src_m + 0x002u);

    CopyMem(dst_m + 0x000u, src_m + 0x000u, 0x020u); /* mainScaler._1dParamsV20 */
    *(volatile ULONG *)(dst_m + 0x020u) =
        (outLen != 0u && (outLen != inLen || ispUpscaleEn != 0u)) ? 1u : 0u; /* mainScaler.enable */
    CopyMem(dst_m + 0x024u, src_m + 0x020u, 0x00Cu); /* ds4Luma, ds4Chroma, pad */
    CopyMem(dst_m + 0x030u, src_m + 0x094u, 0x090u); /* upscalerLuma + upscalerChroma */
    CopyMem(dst_m + 0x0C0u, src_m + 0x02Cu, 0x02Cu); /* chromaUp */
    CopyMem(dst_m + 0x0ECu, src_m + 0x058u, 0x00Eu); /* ltmIp */
    CopyMem(dst_m + 0x0FCu, src_m + 0x074u, 0x020u); /* gra, asf, hnr */
    CopyMem(dst_m + 0x11Cu, src_m + 0x1D0u, 0x02Cu); /* chromaUp2 */
    CopyMem(dst_m + 0x148u, src_m + 0x1FCu, 0x00Eu); /* blurDcUpscaler */
    CopyMem(dst_m + 0x156u, src_m + 0x066u, 0x008u); /* cac */
}

static ULONG TranslateIpeStripingMultiFrame(PUCHAR dst_mf, const UCHAR *src_mf)
{
    USHORT numUsed   = *(const USHORT *)(src_mf + 0x0024u);
    USHORT numMax;
    ULONG  numPasses = *(const ULONG  *)(src_mf + 0x002Cu);
    ULONG  ispUpscaleEn = *(const ULONG *)(src_mf + 0x193Cu);
    ULONG  totalSize, i, p, c, s;

    if (numUsed > 60u) numUsed = 60u;
    numMax = (numUsed > 0u) ? numUsed : 1u;
    if (numPasses > 7u) numPasses = 7u;

    totalSize = 0x2774u + (ULONG)numMax * 0x0740u;
    ZeroMem(dst_mf, totalSize);

    /* Header */
    *(volatile USHORT *)(dst_mf + 0x0000u) = *(const USHORT *)(src_mf + 0x0000u);
    for (i = 0u; i < 17u; i++) {
        *(volatile USHORT *)(dst_mf + 0x0002u + (ULONG)kIpeFmtMap[i] * 2u) =
            *(const USHORT *)(src_mf + 0x0002u + i * 2u);
    }
    *(volatile USHORT *)(dst_mf + 0x0032u) = numUsed;
    *(volatile USHORT *)(dst_mf + 0x0034u) = numMax;
    *(volatile ULONG  *)(dst_mf + 0x0038u) = totalSize;
    *(volatile ULONG  *)(dst_mf + 0x003Cu) = numPasses;

    /* Passes */
    for (p = 0u; p < numPasses; p++) {
        const UCHAR *src_p = src_mf + 0x0030u + p * 0x02ECu;
        PUCHAR       dst_p = dst_mf + 0x0040u + p * 0x0494u;
        ULONG srcStrOff, relMf, sIdx;

        TranslateIpeModule1d(dst_p, src_p, ispUpscaleEn);
        CopyMem(dst_p + 0x0160u, src_p + 0x0230u, 0x00Au); /* pdiPack */
        CopyMem(dst_p + 0x0180u, src_p + 0x023Au, 0x00Au); /* tfiPack */
        CopyMem(dst_p + 0x0198u, src_p + 0x0244u, 0x00Au); /* tfiUnpack */
        for (c = 0u; c < 22u; c++) {
            *(volatile ULONG *)(dst_p + 0x01B0u + (ULONG)kIpeCoordMap[c] * 4u) =
                *(const ULONG *)(src_p + 0x0268u + c * 4u);
        }
        *(volatile USHORT *)(dst_p + 0x022Cu) = *(const USHORT *)(src_p + 0x02C0u);
        *(volatile USHORT *)(dst_p + 0x022Eu) = *(const USHORT *)(src_p + 0x02C2u);
        *(volatile ULONG  *)(dst_p + 0x0230u) = (ULONG)(*(const USHORT *)(src_p + 0x02C4u));
        *(volatile ULONG  *)(dst_p + 0x0234u) = *(const ULONG *)(src_p + 0x02C8u);
        *(volatile USHORT *)(dst_p + 0x0240u) = (USHORT)src_p[0x02C6u];
        CopyMem(dst_p + 0x0248u, src_p + 0x02CCu, 0x00Cu);

        /* formatsOffset is POSITIVE: pass - (mf + 2) */
        if (*(const ULONG *)(src_p + 0x02E0u) != 0u) {
            *(volatile ULONG *)(dst_p + 0x0488u) = (0x0040u + p * 0x0494u) - 0x0002u;
        }
        *(volatile USHORT *)(dst_p + 0x048Cu) = *(const USHORT *)(src_p + 0x02E4u); /* numStripes */
        *(volatile USHORT *)(dst_p + 0x048Eu) = *(const USHORT *)(src_p + 0x02E6u);

        /* stripesOffset is POSITIVE: (stripesBase + sIdx * stripeStride) - pass */
        srcStrOff = *(const ULONG *)(src_p + 0x02E8u);
        relMf = srcStrOff + (0x0030u + p * 0x02ECu);
        sIdx = (relMf >= 0x1980u) ? ((relMf - 0x1980u) / 0x04A0u) : 0u;
        if (sIdx >= (ULONG)numMax) sIdx = 0u;
        *(volatile ULONG *)(dst_p + 0x0490u) =
            (0x2774u + sIdx * 0x0740u) - (0x0040u + p * 0x0494u);
    }

    /* metaData & ispConfig */
    CopyMem(dst_mf + 0x204Cu, src_mf + 0x14A4u, 0x0140u);
    CopyMem(dst_mf + 0x227Cu, src_mf + 0x15E4u, 0x0140u);
    *(volatile ULONG *)(dst_mf + 0x24D4u) = *(const ULONG *)(src_mf + 0x1724u);
    CopyMem(dst_mf + 0x24D8u, src_mf + 0x1728u, 0x016Cu);
    CopyMem(dst_mf + 0x2674u, src_mf + 0x1894u, 0x0014u);
    CopyMem(dst_mf + 0x2688u, src_mf + 0x18A8u, 0x0091u);
    CopyMem(dst_mf + 0x271Cu, src_mf + 0x193Cu, 0x001Cu);
    CopyMem(dst_mf + 0x2738u, src_mf + 0x1958u, 0x0028u);

    /* Stripes */
    for (s = 0u; s < (ULONG)numUsed; s++) {
        const UCHAR *src_s = src_mf + 0x1980u + s * 0x04A0u;
        PUCHAR       dst_s = dst_mf + 0x2774u + s * 0x0740u;

        for (c = 0u; c < 22u; c++) {
            *(volatile ULONG *)(dst_s + (ULONG)kIpeCoordMap[c] * 4u) =
                *(const ULONG *)(src_s + c * 4u);
        }
        *(volatile ULONG *)(dst_s + 0x007Cu) = *(const ULONG *)(src_s + 0x0058u);
        TranslateIpeModule1d(dst_s + 0x0080u, src_s + 0x005Cu, ispUpscaleEn);
        CopyMem(dst_s + 0x01E0u, src_s + 0x028Cu, 0x003Au); /* anr */
        CopyMem(dst_s + 0x022Cu, src_s + 0x01C8u, 0x0018u); /* tf._1dOutput */
        CopyMem(dst_s + 0x0244u, src_s + 0x02C8u, 0x005Cu); /* tf body */
        CopyMem(dst_s + 0x02DCu, src_s + 0x0350u, 0x0014u); /* lenr tail */
        *(volatile ULONG *)(dst_s + 0x02F0u) = *(const ULONG *)(src_s + 0x0364u); /* gra */
        CopyMem(dst_s + 0x02F4u, src_s + 0x0368u, 0x0010u); /* asf */
        CopyMem(dst_s + 0x0314u, src_s + 0x0378u, 0x0010u); /* hnr */
        CopyMem(dst_s + 0x0334u, src_s + 0x0388u, 0x0006u); /* hdr10Plus */
        CopyMem(dst_s + 0x033Cu, src_s + 0x0390u, 0x0050u); /* blur */
        CopyMem(dst_s + 0x038Cu, src_s + 0x03E0u, 0x004Cu); /* vse */
        *(volatile ULONG  *)(dst_s + 0x0460u) = *(const ULONG *)(src_s + 0x042Cu);
        *(volatile ULONG  *)(dst_s + 0x0464u) = (ULONG)(*(const USHORT *)(src_s + 0x0430u));
        *(volatile USHORT *)(dst_s + 0x0468u) = *(const USHORT *)(src_s + 0x0434u);
        CopyMem(dst_s + 0x046Cu, src_s + 0x032Cu, 0x0024u); /* cropStripe[3] */
        *(volatile ULONG  *)(dst_s + 0x06ACu) = (ULONG)(*(const USHORT *)(src_s + 0x0450u));
        CopyMem(dst_s + 0x06B0u, src_s + 0x0436u, 0x0014u); /* mfhdr_mac */
        CopyMem(dst_s + 0x06C4u, src_s + 0x0458u, 0x0048u); /* dsx */
    }
    return totalSize;
}

static __forceinline void CleanDcacheToPoc(PUCHAR imgBase, const void *va, ULONG len)
{
    if (imgBase && va && len) {
        ((PFN_CLEAN_DCACHE)(imgBase + FN_CLEAN_DCACHE_RVA))(va, len);
    }
}

typedef struct _Q2Q_CDM_CACHE {
    ULONG Count;
    ULONG Iova[64];
    ULONG OrigLen[64];
    ULONG NewLen[64];
} Q2Q_CDM_CACHE;

/*
 * Downgrade CDM 1.2 DMI32/DMI64 (indirect 0x0A/0x0B and inline 0x4C/0x4D, emitted by
 * QcDeviceMFT8350.dll PacketBuilder::WriteDMI) to SM8350 CDM 1.1 indirect DMI (opcode 0x01)
 * with zero buffer growth (pure CDM 1.1 commands at [0..cmdWords-1], inline LUT payloads
 * packed at [cmdWords..pos-1] within the existing lenBytes slice), truncate trailing 0x00
 * padding / 0x43216789 guard canaries / already-repacked LUT data, clean CPU D-cache to PoC,
 * and return the new command-stream byte length for hardware CDM BL submission.
 */
static ULONG SanitizeIcpCdmCmdBuf(
    const UCHAR *pkt,
    PUCHAR imgBase,
    ULONG cmdIova,
    ULONG lenBytes,
    ULONG depth,
    PUCHAR tmpScratch,
    ULONG tmpScratchCap,
    Q2Q_CDM_CACHE *cache)
{
    PUCHAR va;
    volatile ULONG *cmd;
    ULONG words, maxWords, pos, cmdWords = 0u, hasInline = 0u, newLenBytes = lenBytes, k;

    if ((!pkt && !imgBase) || cmdIova == 0u || lenBytes < 4u || lenBytes > 0x100000u || depth > 2u) {
        return lenBytes;
    }

    if (cache) {
        for (k = 0u; k < cache->Count; k++) {
            if (cache->Iova[k] == cmdIova && cache->OrigLen[k] == lenBytes) {
                return cache->NewLen[k];
            }
        }
    }

    va = ResolvePktIova(pkt, imgBase, cmdIova);
    if (!va) return lenBytes;

    cmd      = (volatile ULONG *)va;
    words    = lenBytes >> 2;
    maxWords = words;
    pos      = 0u;

    /* Pass 1: downgrade 0x0A/0x0B -> 0x01 in-place, recurse 0x05, measure inline 0x4C/0x4D */
    while (pos < maxWords) {
        ULONG w0 = cmd[pos];
        ULONG op = w0 >> 24;
        ULONG step = 0u;

        switch (op) {
        case 0x0Au: /* CDM 1.2 indirect DMI32 -> CDM 1.1 DMI (clear w0[23:16] 0x21 sentinel) */
        case 0x0Bu: /* CDM 1.2 indirect DMI64 -> CDM 1.1 DMI (clear w0[23:16] 0x21 sentinel) */
            if (3u > (maxWords - pos)) goto done_pass1;
            cmd[pos] = 0x01000000u | (w0 & 0x0000FFFFu);
            step = 3u;
            cmdWords += 3u;
            break;
        case 0x4Cu: /* CDM 1.2 inline DMI32 -> repack to CDM 1.1 indirect DMI */
        case 0x4Du: /* CDM 1.2 inline DMI64 -> repack to CDM 1.1 indirect DMI */
            {
                ULONG lutBytes = (w0 & 0xFFFFu) + 1u;
                ULONG lutWords = (lutBytes + 3u) >> 2;
                if ((3u + lutWords) > (maxWords - pos)) goto done_pass1;
                hasInline = 1u;
                step = 3u + lutWords;
                cmdWords += 3u;
            }
            break;
        case 0x01u: /* DMI (clear uninitialized w0[23:16] 0x21 sentinel & clamp repacked LUT boundary) */
            step = 3u;
            if (step > (maxWords - pos)) goto done_pass1;
            {
                ULONG dmiAddr = cmd[pos + 1u];
                if (dmiAddr > cmdIova && (dmiAddr - cmdIova) < lenBytes && ((dmiAddr - cmdIova) & 3u) == 0u) {
                    ULONG lutWord = (dmiAddr - cmdIova) >> 2;
                    if (lutWord >= (pos + 3u) && lutWord < maxWords) {
                        maxWords = lutWord;
                    }
                }
            }
            cmd[pos] = 0x01000000u | (w0 & 0x0000FFFFu);
            cmdWords += 3u;
            break;
        case 0x03u: /* REG_CONT */
            step = 2u + (w0 & 0xFFFFu);
            if (step > (maxWords - pos)) goto done_pass1;
            cmd[pos] = 0x03000000u | (w0 & 0x0000FFFFu);
            cmdWords += step;
            break;
        case 0x04u: /* REG_RANDOM */
            step = 1u + 2u * (w0 & 0xFFFFu);
            if ((w0 & 0xFFFFu) == 0u || step > (maxWords - pos)) goto done_pass1;
            cmd[pos] = 0x04000000u | (w0 & 0x0000FFFFu);
            cmdWords += step;
            break;
        case 0x05u: /* BUFF_INDIRECT */
            if (2u > (maxWords - pos)) goto done_pass1;
            {
                ULONG subLen  = (w0 & 0xFFFFFu) + 1u;
                ULONG halfCap = (tmpScratchCap >> 1) & ~31u;
                PUCHAR subTmp = (tmpScratch && halfCap >= 0x4000u) ? (tmpScratch + halfCap) : (PUCHAR)0;
                ULONG subCap  = (tmpScratch && halfCap >= 0x4000u) ? (tmpScratchCap - halfCap) : 0u;
                ULONG newSub  = SanitizeIcpCdmCmdBuf(pkt, imgBase, cmd[pos + 1u], subLen, depth + 1u, subTmp, subCap, cache);
                if (newSub >= 4u && newSub != subLen) {
                    cmd[pos] = (w0 & 0xFFF00000u) | ((newSub - 1u) & 0xFFFFFu);
                }
            }
            step = 2u;
            cmdWords += 2u;
            break;
        case 0x06u: /* GEN_IRQ */
            step = 2u;
            if (step > (maxWords - pos)) goto done_pass1;
            cmdWords += 2u;
            break;
        case 0x07u: /* WAIT_EVENT */
            step = 3u;
            if (step > (maxWords - pos)) goto done_pass1;
            cmdWords += 3u;
            break;
        case 0x08u: /* CHANGE_BASE */
            if (1u > (maxWords - pos)) goto done_pass1;
            step = 1u;
            cmdWords += 1u;
            break;
        default: /* 0x00 zero-pad, 0x43216789 guard canary, or unknown opcode -> terminate */
            goto done_pass1;
        }

        if (step == 0u || step > (maxWords - pos)) break;
        pos += step;
    }

done_pass1:
    /* Pass 2: zero-growth in-place repack of inline 0x4C/0x4D into CDM 1.1 0x01 + trailing LUTs */
    if (hasInline != 0u && tmpScratch && pos > 0u && (pos << 2) <= tmpScratchCap) {
        volatile ULONG *tmp = (volatile ULONG *)tmpScratch;
        ULONG p = 0u, cOut = 0u, lOut = cmdWords;

        while (p < pos) {
            ULONG w0 = cmd[p];
            ULONG op = w0 >> 24;
            ULONG step = 0u;

            if (op == 0x4Cu || op == 0x4Du) {
                ULONG lutBytes = (w0 & 0xFFFFu) + 1u;
                ULONG lutWords = (lutBytes + 3u) >> 2;
                tmp[cOut + 0u] = 0x01000000u | (w0 & 0x0000FFFFu);
                tmp[cOut + 1u] = cmdIova + (lOut << 2);
                tmp[cOut + 2u] = cmd[p + 2u];
                CopyMem((void *)(tmp + lOut), (const void *)(cmd + p + 3u), lutWords << 2);
                cOut += 3u;
                lOut += lutWords;
                p    += 3u + lutWords;
                continue;
            }

            switch (op) {
            case 0x01u: step = 3u; break;
            case 0x03u: step = 2u + (w0 & 0xFFFFu); break;
            case 0x04u: step = 1u + 2u * (w0 & 0xFFFFu); break;
            case 0x05u: step = 2u; break;
            case 0x06u: step = 2u; break;
            case 0x07u: step = 3u; break;
            case 0x08u: step = 1u; break;
            default:    step = 0u; break;
            }
            if (step == 0u || step > (pos - p)) break;
            CopyMem((void *)(tmp + cOut), (const void *)(cmd + p), step << 2);
            cOut += step;
            p    += step;
        }

        if (cOut > 0u && lOut <= words) {
            CopyMem(va, tmpScratch, lOut << 2);
            newLenBytes = cOut << 2;
        }
    } else if (cmdWords > 0u && (cmdWords << 2) < lenBytes) {
        newLenBytes = cmdWords << 2;
    }

    CleanDcacheToPoc(imgBase, va, lenBytes);
    if (cache && cache->Count < 64u) {
        ULONG idx = cache->Count++;
        cache->Iova[idx]    = cmdIova;
        cache->OrigLen[idx] = lenBytes;
        cache->NewLen[idx]  = newLenBytes;
    }
    return newLenBytes;
}

/*
 * Sanitize referenced CDM command buffers in-place (preserving Non-CPU SMMU IOVAs,
 * repacking 0x4C/0x4D inline DMI -> 0x01 indirect DMI with updated progW1 BL length,
 * and cleaning CPU D-cache to PoC) and relocate the CDMProgramArray header into the
 * Cortex-A5-mapped HFI ring slot while preserving SM8350 iqModuleId & isArbitrated.
 */
static ULONG RelocateCdmProgArrayFromVa(
    const UCHAR *pkt,
    PUCHAR imgBase,
    const UCHAR *arrVa,
    ULONG fallbackIova,
    PUCHAR slotVa,
    ULONG slotIova,
    ULONG *pScratchOff,
    ULONG scratchLimit,
    PUCHAR tmpScratch,
    ULONG tmpScratchCap,
    Q2Q_CDM_CACHE *cache)
{
    ULONG numProgs, j, hdrBytes, arrOff;
    PUCHAR dstArr;
    ULONG newW1Arr[32];

    if (!arrVa) return 0u;

    numProgs = *(const ULONG *)(arrVa + 0x04u);
    if (numProgs == 0u || numProgs > 32u) return 0u;

    for (j = 0u; j < numProgs; j++) {
        ULONG progIova = *(const ULONG *)(arrVa + 0x08u + 0x18u * j);
        ULONG progW1   = *(const ULONG *)(arrVa + 0x0Cu + 0x18u * j);
        ULONG lenBytes = ((progW1 >> 12) & 0xFFFFFu) + 1u;
        ULONG newLen;
        if (progIova == 0u) return 0u;
        newLen = SanitizeIcpCdmCmdBuf(pkt, imgBase, progIova, lenBytes, 0u, tmpScratch, tmpScratchCap, cache);
        if (newLen < 4u) newLen = lenBytes;
        newW1Arr[j] = (((newLen - 1u) & 0xFFFFFu) << 12) | (progW1 & 0xFFFu);
    }

    if (slotVa && pScratchOff) {
        arrOff   = (*pScratchOff + 31u) & ~31u;
        hdrBytes = (8u + 0x18u * numProgs + 31u) & ~31u;
        if (hdrBytes <= scratchLimit && arrOff <= (scratchLimit - hdrBytes)) {
            dstArr       = slotVa + arrOff;
            *pScratchOff = arrOff + hdrBytes;
            ZeroMem(dstArr, hdrBytes);
            *(volatile ULONG *)(dstArr + 0x00u) = 0u; /* nextPtr = 0 */
            *(volatile ULONG *)(dstArr + 0x04u) = numProgs;
            for (j = 0u; j < numProgs; j++) {
                PUCHAR dstEntry = dstArr + 0x08u + 0x18u * j;
                *(volatile ULONG *)(dstEntry + 0x00u) = *(const ULONG *)(arrVa + 0x08u + 0x18u * j); /* progIova */
                *(volatile ULONG *)(dstEntry + 0x04u) = newW1Arr[j];                                 /* progW1 (updated BL len) */
                *(volatile ULONG *)(dstEntry + 0x08u) = *(const ULONG *)(arrVa + 0x10u + 0x18u * j); /* iqModuleId */
                *(volatile ULONG *)(dstEntry + 0x0Cu) = 0u;                                          /* cookie = 0 (always run) */
                *(volatile ULONG *)(dstEntry + 0x10u) = *(const ULONG *)(arrVa + 0x18u + 0x18u * j); /* isArbitrated */
                *(volatile ULONG *)(dstEntry + 0x14u) = *(const ULONG *)(arrVa + 0x1Cu + 0x18u * j); /* reserved */
            }
            __dmb(0xFu);
            return slotIova + arrOff;
        }
    }

    return fallbackIova;
}

/*
 * Convert relative CDM program array offset in _IpeFrameProcessData to a Cortex-A5-mapped
 * SM8350 ICP CPU SMMU IOVA pointer (0u when empty/absent), relocating only the
 * CDMProgramArray header into HFI ring scratch memory while sanitizing CDM commands in-place.
 */
static ULONG TranslateAndRelocateCdmProgArray(
    const UCHAR *pkt,
    PUCHAR imgBase,
    const UCHAR *srcCdmBase,
    ULONG cdmBaseIova,
    ULONG relOff,
    ULONG allowZeroOff,
    PUCHAR slotVa,
    ULONG slotIova,
    ULONG *pScratchOff,
    ULONG scratchLimit,
    PUCHAR tmpScratch,
    ULONG tmpScratchCap,
    Q2Q_CDM_CACHE *cache)
{
    const UCHAR *arrVa;

    if (cdmBaseIova == 0u || relOff > 0x10000u) return 0u;
    if (relOff == 0u && !allowZeroOff) return 0u;

    arrVa = srcCdmBase ? (srcCdmBase + relOff) : ResolvePktIova(pkt, imgBase, cdmBaseIova + relOff);
    if (!arrVa) return 0u;

    return RelocateCdmProgArrayFromVa(
        pkt, imgBase, arrVa, cdmBaseIova + relOff, slotVa, slotIova, pScratchOff, scratchLimit, tmpScratch, tmpScratchCap, cache);
}

/*
 * Veneer 15 target (hook 0x68610 BEFORE the w8==0 deferred-fence vs w8!=0 immediate branch):
 *   Translates BOTH deferred-fence and immediate indirect BPS (opcode 2: 0xE38 -> 0xE70) and
 *   IPE (opcode 6: 0x57D0 -> 0x85E0 plus CDMProgramArray headers at +0x8600..+0xBFFF and
 *   _IpeStripingLibOutMultiFrame at +0xC000..+0x29A73) ProcessFrame payloads into an 8x252 KiB
 *   Cortex-A5-mapped SMMU ring at [bb8+0xB50]+0x402000..+0x5FA000 (< 0xC01000) and updates
 *   [wrapper+0x224C] with the translated ICP IOVA.
 */
__declspec(dllexport)
void Q2qHfiTranslateProcessFrame(PUCHAR spCaller, PUCHAR imgBase)
{
    PUCHAR ctx, wrapper, bb8, baseVa, cmdEntry, cmdBufDesc, cmdBufVa, slotVa;
    ULONGLONG baseIova;
    const UCHAR *src;
    const UCHAR *pkt;
    volatile Q2Q_ISP_STATE *st;
    ULONG opcode, slot, slotIova, scratchOff, scratchLimit;
    Q2Q_CDM_CACHE cdmCache;

    if (!spCaller || !imgBase) return;

    ctx     = *(PUCHAR const *)(spCaller + 0x20u);
    wrapper = *(PUCHAR const *)(spCaller + 0x30u);
    if (!ctx || !wrapper) return;

    opcode = (*(const ULONG *)(ctx + 0x0Cu) == 1u) ? 2u : 6u;

    bb8 = *(PUCHAR const *)(imgBase + 0x45BB8u);
    if (!bb8) return;

    baseVa   = *(PUCHAR const *)(bb8 + 0x0B50u);
    baseIova = *(const ULONGLONG *)(bb8 + 0x0B58u);
    if (!baseVa || !baseIova) return;

    pkt = *(const UCHAR *const *)(wrapper + 0x2018u);
    if (!pkt) pkt = *(const UCHAR *const *)(spCaller + 0x58u);

    cmdEntry   = *(PUCHAR const *)(spCaller + 0xD0u);
    cmdBufDesc = *(PUCHAR const *)(spCaller + 0xF8u);
    if ((!cmdEntry || !cmdBufDesc) && pkt && *(const ULONG *)(pkt + 0x1Cu) > 0u) {
        cmdEntry   = (PUCHAR)(pkt + 0x6Cu + *(const ULONG *)(pkt + 0x18u));
        cmdBufDesc = RdPtrUnaligned(cmdEntry + 0x00u);
    }
    if (!cmdEntry || !cmdBufDesc) return;

    cmdBufVa = *(PUCHAR const *)(cmdBufDesc + 0x08u);
    if (!cmdBufVa) return;

    src = cmdBufVa + *(const ULONG *)(cmdEntry + 0x08u);
    st  = GetState(imgBase);
    cdmCache.Count = 0u;

    slot     = ((ULONG)(++st->HfiRingIdx)) & 7u;
    slotVa   = baseVa + 0x402000u + slot * 0x3F000u;
    slotIova = (ULONG)(baseIova + 0x402000ULL + (ULONGLONG)slot * 0x3F000ULL);

    if (opcode == 2u) {
        ULONG bpsArrIova = *(const ULONG *)(src + 0x0020u);
        const UCHAR *bpsArrVa = ResolvePktIova(pkt, imgBase, bpsArrIova);
        if (!bpsArrVa && bpsArrIova != 0u) {
            bpsArrVa = src + 0x0E38u;
        }

        scratchOff   = 0x1000u;
        scratchLimit = 0x2000u;

        ZeroMem(slotVa, 0x0E70u);
        CopyMem(slotVa, src, 0x0C34u);
        CopyMem(slotVa + 0x0E68u, src + 0x0E30u, 8u); /* userArg */

        if (bpsArrVa) {
            *(volatile ULONG *)(slotVa + 0x0020u) = RelocateCdmProgArrayFromVa(
                pkt, imgBase, bpsArrVa, bpsArrIova, slotVa, slotIova, &scratchOff, scratchLimit,
                slotVa + 0x2000u, 0x3D000u, &cdmCache);
        }

        CleanDcacheToPoc(imgBase, slotVa, scratchOff);
        *(ULONG *)(wrapper + 0x224Cu) = slotIova;
        __dmb(0xFu);
        st->DiagHfiBpsProc++;
    } else {
        ULONG numFs, f, i, reCfgValid, stripIova, cdmBaseIova, stripSz = 0u;
        const UCHAR *srcCdmBase;
        PUCHAR src_mf;
        PUCHAR cdmTmp = slotVa + 0x2B000u;
        ULONG  cdmCap = 0x14000u;

        scratchOff   = 0x8600u;
        scratchLimit = 0xC000u;

        ZeroMem(slotVa, 0x8600u);
        CopyMem(slotVa + 0x0000u, src + 0x0000u, 0x0020u); /* stripingPtr..iqSettingsPtr */
        *(volatile ULONG *)(slotVa + 0x0020u) = 0u;        /* cdmBaseIova = 0 (direct IOVAs below) */
        CopyMem(slotVa + 0x0098u, src + 0x0064u, 0x0014u); /* requestId..numFrameSetsInBatch */

        cdmBaseIova = *(const ULONG *)(src + 0x0020u);
        srcCdmBase  = ResolvePktIova(pkt, imgBase, cdmBaseIova);
        if (!srcCdmBase && cdmBaseIova != 0u) {
            srcCdmBase = src + 0x57D0u;
        }

        /* Translate exact 18-slot _IpeFrameProcessData CDM array offsets (0x24..0x5F 1:1, 0x60..0x6B Blur=0, LENR 0x60..0x68->0x6C..0x74, DSX->0x84) */
        *(volatile ULONG *)(slotVa + 0x0024u) = TranslateAndRelocateCdmProgArray(pkt, imgBase, srcCdmBase, cdmBaseIova, *(const ULONG *)(src + 0x0024u), 0u, slotVa, slotIova, &scratchOff, scratchLimit, cdmTmp, cdmCap, &cdmCache); /* ANR PPS */
        *(volatile ULONG *)(slotVa + 0x0028u) = TranslateAndRelocateCdmProgArray(pkt, imgBase, srcCdmBase, cdmBaseIova, *(const ULONG *)(src + 0x0028u), 0u, slotVa, slotIova, &scratchOff, scratchLimit, cdmTmp, cdmCap, &cdmCache); /* TF/MAIN PPS */
        *(volatile ULONG *)(slotVa + 0x002Cu) = TranslateAndRelocateCdmProgArray(pkt, imgBase, srcCdmBase, cdmBaseIova, *(const ULONG *)(src + 0x002Cu), 1u, slotVa, slotIova, &scratchOff, scratchLimit, cdmTmp, cdmCap, &cdmCache); /* PreLTM[0] (off 0 valid) */
        *(volatile ULONG *)(slotVa + 0x0030u) = TranslateAndRelocateCdmProgArray(pkt, imgBase, srcCdmBase, cdmBaseIova, *(const ULONG *)(src + 0x0030u), 0u, slotVa, slotIova, &scratchOff, scratchLimit, cdmTmp, cdmCap, &cdmCache); /* PreLTM[1] */
        *(volatile ULONG *)(slotVa + 0x0034u) = TranslateAndRelocateCdmProgArray(pkt, imgBase, srcCdmBase, cdmBaseIova, *(const ULONG *)(src + 0x0034u), 0u, slotVa, slotIova, &scratchOff, scratchLimit, cdmTmp, cdmCap, &cdmCache); /* PreLTM[2] */
        *(volatile ULONG *)(slotVa + 0x0038u) = TranslateAndRelocateCdmProgArray(pkt, imgBase, srcCdmBase, cdmBaseIova, *(const ULONG *)(src + 0x0038u), 0u, slotVa, slotIova, &scratchOff, scratchLimit, cdmTmp, cdmCap, &cdmCache); /* PreLTM[3] */
        *(volatile ULONG *)(slotVa + 0x003Cu) = TranslateAndRelocateCdmProgArray(pkt, imgBase, srcCdmBase, cdmBaseIova, *(const ULONG *)(src + 0x003Cu), 0u, slotVa, slotIova, &scratchOff, scratchLimit, cdmTmp, cdmCap, &cdmCache); /* PostLTM[0] */
        *(volatile ULONG *)(slotVa + 0x0040u) = TranslateAndRelocateCdmProgArray(pkt, imgBase, srcCdmBase, cdmBaseIova, *(const ULONG *)(src + 0x0040u), 0u, slotVa, slotIova, &scratchOff, scratchLimit, cdmTmp, cdmCap, &cdmCache); /* PostLTM[1] */
        *(volatile ULONG *)(slotVa + 0x0044u) = TranslateAndRelocateCdmProgArray(pkt, imgBase, srcCdmBase, cdmBaseIova, *(const ULONG *)(src + 0x0044u), 0u, slotVa, slotIova, &scratchOff, scratchLimit, cdmTmp, cdmCap, &cdmCache); /* PostLTM[2] */
        *(volatile ULONG *)(slotVa + 0x0048u) = TranslateAndRelocateCdmProgArray(pkt, imgBase, srcCdmBase, cdmBaseIova, *(const ULONG *)(src + 0x0048u), 0u, slotVa, slotIova, &scratchOff, scratchLimit, cdmTmp, cdmCap, &cdmCache); /* PostLTM[3] */
        *(volatile ULONG *)(slotVa + 0x004Cu) = TranslateAndRelocateCdmProgArray(pkt, imgBase, srcCdmBase, cdmBaseIova, *(const ULONG *)(src + 0x004Cu), 0u, slotVa, slotIova, &scratchOff, scratchLimit, cdmTmp, cdmCap, &cdmCache); /* DsxDc4 */
        *(volatile ULONG *)(slotVa + 0x0050u) = TranslateAndRelocateCdmProgArray(pkt, imgBase, srcCdmBase, cdmBaseIova, *(const ULONG *)(src + 0x0050u), 0u, slotVa, slotIova, &scratchOff, scratchLimit, cdmTmp, cdmCap, &cdmCache); /* DsxDc16 */
        *(volatile ULONG *)(slotVa + 0x0054u) = TranslateAndRelocateCdmProgArray(pkt, imgBase, srcCdmBase, cdmBaseIova, *(const ULONG *)(src + 0x0054u), 0u, slotVa, slotIova, &scratchOff, scratchLimit, cdmTmp, cdmCap, &cdmCache); /* DsxDc64 */
        *(volatile ULONG *)(slotVa + 0x0058u) = TranslateAndRelocateCdmProgArray(pkt, imgBase, srcCdmBase, cdmBaseIova, *(const ULONG *)(src + 0x0058u), 0u, slotVa, slotIova, &scratchOff, scratchLimit, cdmTmp, cdmCap, &cdmCache); /* MFHDR[0] */
        *(volatile ULONG *)(slotVa + 0x005Cu) = TranslateAndRelocateCdmProgArray(pkt, imgBase, srcCdmBase, cdmBaseIova, *(const ULONG *)(src + 0x005Cu), 0u, slotVa, slotIova, &scratchOff, scratchLimit, cdmTmp, cdmCap, &cdmCache); /* MFHDR[1] */
        /* slotVa + 0x0060..0x0068 (BlurMain/Dc4/Dc16) stay 0 */
        *(volatile ULONG *)(slotVa + 0x006Cu) = TranslateAndRelocateCdmProgArray(pkt, imgBase, srcCdmBase, cdmBaseIova, *(const ULONG *)(src + 0x0060u), 0u, slotVa, slotIova, &scratchOff, scratchLimit, cdmTmp, cdmCap, &cdmCache); /* LENR[0] */
        *(volatile ULONG *)(slotVa + 0x0070u) = TranslateAndRelocateCdmProgArray(pkt, imgBase, srcCdmBase, cdmBaseIova, *(const ULONG *)(src + 0x0064u), 0u, slotVa, slotIova, &scratchOff, scratchLimit, cdmTmp, cdmCap, &cdmCache); /* LENR[1] */
        *(volatile ULONG *)(slotVa + 0x0074u) = TranslateAndRelocateCdmProgArray(pkt, imgBase, srcCdmBase, cdmBaseIova, *(const ULONG *)(src + 0x0068u), 0u, slotVa, slotIova, &scratchOff, scratchLimit, cdmTmp, cdmCap, &cdmCache); /* LENR[2] */
        {
            ULONG dsxRelOff = *(const ULONG *)(src + 0x56C8u);
            if (dsxRelOff != 0u) {
                ULONG dsxBaseIova = *(const ULONG *)(src + 0x56C4u);
                const UCHAR *dsxBaseVa;
                if (dsxBaseIova == 0u) dsxBaseIova = cdmBaseIova;
                dsxBaseVa = (dsxBaseIova == cdmBaseIova) ? srcCdmBase : ResolvePktIova(pkt, imgBase, dsxBaseIova);
                *(volatile ULONG *)(slotVa + 0x0084u) = TranslateAndRelocateCdmProgArray(
                    pkt, imgBase, dsxBaseVa, dsxBaseIova, dsxRelOff, 0u,
                    slotVa, slotIova, &scratchOff, scratchLimit, cdmTmp, cdmCap, &cdmCache);
            }
        }

        numFs = *(const ULONG *)(src + 0x0074u);
        if (numFs > 16u) numFs = 16u;
        for (f = 0u; f < numFs; f++) {
            const UCHAR *src_fs = src + 0x0078u + f * 0x0478u;
            PUCHAR       dst_fs = slotVa + 0x00ACu + f * 0x0628u;
            for (i = 0u; i < 33u; i++) {
                CopyMem(dst_fs + (ULONG)kIpePortMap[i] * 0x10u, src_fs + i * 0x10u, 0x10u);
            }
            *(volatile ULONG *)(dst_fs + 0x03C0u) = TranslateAndRelocateCdmProgArray(pkt, imgBase, srcCdmBase, cdmBaseIova, *(const ULONG *)(src_fs + 0x0210u), 0u, slotVa, slotIova, &scratchOff, scratchLimit, cdmTmp, cdmCap, &cdmCache); /* ICA1 */
            *(volatile ULONG *)(dst_fs + 0x03C4u) = TranslateAndRelocateCdmProgArray(pkt, imgBase, srcCdmBase, cdmBaseIova, *(const ULONG *)(src_fs + 0x0214u), 0u, slotVa, slotIova, &scratchOff, scratchLimit, cdmTmp, cdmCap, &cdmCache); /* ICA2 */
            CopyMem(dst_fs + 0x03C8u, src_fs + 0x0218u, 0x0260u); /* icaGeoParameters */
        }

        reCfgValid = *(const ULONG *)(src + 0x47F8u);
        *(volatile ULONG *)(slotVa + 0x632Cu) = reCfgValid;
        if (reCfgValid != 0u) {
            TranslateIpeConfigIoData(slotVa + 0x6330u, src + 0x47FCu);
        }
        *(volatile ULONG *)(slotVa + 0x8288u) = 0u;       /* extraPassRunMask = 0 */
        CopyMem(slotVa + 0x85D8u, src + 0x57C8u, 8u);     /* userArg */

        stripIova = *(const ULONG *)(src + 0x0000u);
        src_mf = ResolvePktIova(pkt, imgBase, stripIova);
        if (src_mf) {
            stripSz = TranslateIpeStripingMultiFrame(slotVa + 0xC000u, src_mf);
            *(volatile ULONG *)(slotVa + 0x0000u) = slotIova + 0xC000u;
            st->DiagHfiStripOk++;
        } else {
            st->DiagHfiStripMiss++;
        }

        {
            ULONG cleanSz = (stripSz > 0u) ? (0xC000u + stripSz) : scratchOff;
            CleanDcacheToPoc(imgBase, slotVa, cleanSz);
        }
        *(ULONG *)(wrapper + 0x224Cu) = slotIova;
        __dmb(0xFu);
        st->DiagHfiIpeProc++;
    }
}

/*
 * Veneer 17 target (hook 0x13e20 in DAL_ife_mgr_control uidControl == 0x802):
 *   Translates SM8350 CSLIFEDevAcquireInfo Ver2 (0x98 + N*0x28, emitted by
 *   QcDeviceMFT8350.dll CopyResourcesToVer2 0x333070) in-place into Ver1
 *   (0x6C + N*0x20, expected by qccamisp8350.sys 0x13e20..0x144b8).
 */
__declspec(dllexport)
ULONG Q2qIfeTranslateAcquireVer2(PUCHAR inBuf, ULONG inSize, PUCHAR imgBase)
{
    ULONG numOut, hdr[27], k, i, phyResId, phyIdx, pixPat;

    if (!inBuf || inSize < 0x98u) return inSize;
    phyResId = *(const ULONG *)(inBuf + 0x00u);
    pixPat   = *(const ULONG *)(inBuf + 0x38u);
    phyIdx   = (phyResId >= 0x4001u && phyResId <= 0x4006u) ? (phyResId - 0x4001u) : 6u;
    if (imgBase) {
        volatile Q2Q_ISP_STATE *st = GetState(imgBase);
        st->LastAcquirePhyId = phyResId;
        if (phyIdx < 6u) {
            st->PhyFullW[phyIdx]  = 0u;
            st->PhyFullH[phyIdx]  = 0u;
            st->PhyDispW[phyIdx]  = 0u;
            st->PhyDispH[phyIdx]  = 0u;
            st->PhyPixPat[phyIdx] = (UCHAR)(pixPat & 7u);
        }
    }
    numOut = *(const ULONG *)(inBuf + 0x78u);
    if (numOut > 24u || inSize != (0x98u + numOut * 0x28u)) {
        return inSize;
    }

    hdr[0] = *(const ULONG *)(inBuf + 0x00u); /* csiphyResourceId (0x4001..0x4006) */
    hdr[1] = *(const ULONG *)(inBuf + 0x04u); /* laneType */
    hdr[2] = *(const ULONG *)(inBuf + 0x08u); /* laneNum */
    hdr[3] = *(const ULONG *)(inBuf + 0x0Cu); /* laneCfg */
    hdr[4] = *(const ULONG *)(inBuf + 0x10u); /* vc[0] */
    hdr[5] = *(const ULONG *)(inBuf + 0x20u); /* dt[0] (e.g. 0x2B RAW10) */
    for (k = 0u; k < 16u; k++) {
        /* format, testPattern, dualIsp, left/right/line crops, height, sensorClk, batchSize, dspMode, hbiCnt */
        hdr[6u + k] = *(const ULONG *)(inBuf + 0x34u + k * 4u);
    }
    hdr[22] = *(const ULONG *)(inBuf + 0x90u); /* swCdm */
    hdr[23] = 0u;                              /* tpgEnabled = 0 for real sensors */
    hdr[24] = 0u;                              /* tpgMode = 0 */
    hdr[25] = *(const ULONG *)(inBuf + 0x84u); /* extra res field */
    hdr[26] = numOut;                          /* numOutPorts */

    CopyMem(inBuf, hdr, 0x6Cu);

    for (i = 0u; i < numOut; i++) {
        const ULONG *src = (const ULONG *)(inBuf + 0x98u + i * 0x28u);
        volatile ULONG *dst = (volatile ULONG *)(inBuf + 0x6Cu + i * 0x20u);
        ULONG p0 = src[0], p1 = src[1], p2 = src[2], p3 = src[3];
        ULONG p4 = src[4], p5 = src[5], p6 = src[6];
        if (imgBase && phyIdx < 6u) {
            volatile Q2Q_ISP_STATE *st = GetState(imgBase);
            if (p0 == 0x3000u) {
                st->PhyFullW[phyIdx] = (USHORT)(p2 & 0xFFFFu);
                st->PhyFullH[phyIdx] = (USHORT)(p3 & 0xFFFFu);
            } else if (p0 == 0x3013u) {
                st->PhyDispW[phyIdx] = (USHORT)(p2 & 0xFFFFu);
                st->PhyDispH[phyIdx] = (USHORT)(p3 & 0xFFFFu);
            }
        }
        dst[0] = p0; dst[1] = p1; dst[2] = p2; dst[3] = p3;
        dst[4] = p4; dst[5] = p5; dst[6] = p6; dst[7] = 0u;
    }

    __dmb(0xFu);
    if (imgBase) {
        GetState(imgBase)->DiagAcquireVer2++;
    }
    return 0x6Cu + numOut * 0x20u;
}
