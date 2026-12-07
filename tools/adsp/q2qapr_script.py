"""Compile a q2qapr v2 step script (src/q2qapr/q2qapr_engine.inc) and decode its results (2026-12-06, microphone front).

  q2qapr_script.py build <name> <out.bin>       write the named script (SCRIPTS below) as the REG_BINARY Parameters\\Script
  q2qapr_script.py decode <regs.bin> [mmio.bin] print the (id, value) pairs and the MMIO records of a run

APR/AFE constants: include/linux/soc/qcom/apr.h, sound/soc/qcom/qdsp6/q6afe.c (GPL-2.0, Linux) and the q2q DT
(firmware/dt/q2q-bitj-merged.dts: audio-ref-clk ids 0x30B VA core, 0x310 VA npl, 0x30C TX core, 19.2 MHz; bolero
clk-rsc va_mclk_mode_muxsel 0x033A0000, fs-gen-sequence on the VA macro 0x03370000; hw votes = q6core vote_lpass_core_hw /
vote_lpass_audio_hw -> AFE_CMD_REMOTE_LPASS_CORE_HW_VOTE_REQUEST blocks 3 MACRO and 4 DCODEC).
"""
import struct
import sys

OP_APR, OP_RD, OP_WR, OP_DELAY, OP_RMW, OP_READY, OP_CLEANUP = 1, 2, 3, 4, 5, 6, 0xFF
F_STOP = 1
NONE = 0xFFFF

APR_HDR_FIELD_SEQ = 0x0250
DOM_ADSP, DOM_APPS = 4, 5
SVC_CORE, SVC_AFE, SVC_ASM, SVC_ADM = 3, 4, 7, 8

AFE_SVC_CMD_SET_PARAM = 0x000100F3
AFE_PORT_CMD_SET_PARAM_V2 = 0x000100EF
AFE_PORT_CMD_DEVICE_START = 0x000100E5
AFE_PORT_CMD_DEVICE_STOP = 0x000100E6
AFE_VOTE = 0x000100F4
AFE_DEVOTE = 0x000100F6
AFE_MODULE_CLOCK_SET, AFE_PARAM_ID_CLOCK_SET = 0x0001028F, 0x00010290
AFE_MODULE_AUDIO_DEV_INTERFACE = 0x0001020C
AFE_PARAM_ID_CODEC_DMA_CONFIG = 0x000102B8

CLK_VA_CORE, CLK_TX_CORE, CLK_TX_NPL, CLK_VA_NPL = 0x30B, 0x30C, 0x30D, 0x310
HW_MACRO, HW_DCODEC = 3, 4
VA = 0x03370000
VA_MUXSEL = 0x033A0000
LPI_TLMM = 0x033C0000

_token = [0x1000]


def rec(op, data=b'', flags=0):
    data = bytes(data)
    pad = (-len(data)) % 4
    return struct.pack('<HHI', op, flags, len(data)) + data + b'\0' * pad


V5 = True   # q2qapr v5 (ap5+): 16-byte APR step header with a second patch; ap2-ap4 scripts were built with the 12-byte header


def apr(svc, opcode, payload=b'', wait_ms=1500, save=NONE, patch=NONE, patch_off=0, flags=F_STOP, port=0, patch2=NONE, patch2_off=0,
        sport=None, token=None):
    _token[0] += 1
    hdr = struct.pack('<HHBBHBBHII', APR_HDR_FIELD_SEQ, 20 + len(payload), svc, DOM_APPS, port if sport is None else sport, svc,
                      DOM_ADSP, port, _token[0] if token is None else token, opcode)
    head = struct.pack('<IHHI', wait_ms, save, patch, patch_off)
    if V5:
        head += struct.pack('<HH', patch2, patch2_off)
    return rec(OP_APR, head + hdr + payload, flags)


def afe_svc_param(module, param, data):
    # afe_svc_cmd_set_param (payload size, addr lsw/msw 0 = in band, mem map 0) + afe_port_param_data_v2 + data
    return struct.pack('<IIII', 12 + len(data), 0, 0, 0) + struct.pack('<IIHH', module, param, len(data), 0) + data


def clock(clk_id, hz, enable=True, flags=F_STOP):
    data = struct.pack('<IIIHHI', 1, clk_id, hz if enable else 0, 1, 0, 1 if enable else 0)
    return apr(SVC_AFE, AFE_SVC_CMD_SET_PARAM, afe_svc_param(AFE_MODULE_CLOCK_SET, AFE_PARAM_ID_CLOCK_SET, data), flags=flags)


def vote(block, name, slot):
    return apr(SVC_AFE, AFE_VOTE, struct.pack('<I8s', block, name.encode()[:7]), save=slot)


def devote(block, slot):
    # afe_cmd_remote_lpass_core_hw_devote_request {block, handle}: the handle (payload offset 4) comes from Slot[slot]
    return apr(SVC_AFE, AFE_DEVOTE, struct.pack('<II', block, 0), patch=slot, patch_off=20 + 4, flags=0)


def rd(phys, count=1, flags=F_STOP):
    return rec(OP_RD, struct.pack('<QI', phys, count), flags)


def wr(phys, value, flags=F_STOP):
    return rec(OP_WR, struct.pack('<QI', phys, value), flags)


def rmw(phys, mask, value, flags=F_STOP):
    return rec(OP_RMW, struct.pack('<QII', phys, mask, value), flags)


def delay(ms):
    return rec(OP_DELAY, struct.pack('<I', ms))


def ready(ms=8000):
    return rec(OP_READY, struct.pack('<I', ms), F_STOP)


def cleanup():
    return rec(OP_CLEANUP)


def script_ap2():
    """Plan step 3: LPASS hw votes + VA clocks (Android bolero-clk-rsc order for va-clk-mux-select 1), then READ-ONLY dumps of
    the VA mux select, the VA macro registers and the DMIC LPI pads. Only writes: the muxsel (1 = VA core from the island
    clock, as bolero_clk_rsc_mux1_clk_request) and its restore in the cleanup."""
    s = [ready(8000),
         vote(HW_MACRO, 'LPASSMC', 0),
         vote(HW_DCODEC, 'LPASSDC', 1),
         clock(CLK_TX_CORE, 19200000),
         clock(CLK_VA_CORE, 19200000),
         clock(CLK_VA_NPL, 19200000),
         delay(10),
         rd(VA_MUXSEL, 1),
         rmw(VA_MUXSEL, 0x1, 0x1),
         rd(VA + 0x000, 64),          # CLK_RST_CTRL, TOP_CSR (DMIC0-3 CTL, DMIC_CFG, CORE_ID 0xC0-0xCC)
         rd(VA + 0x100, 8),           # INP_MUX ADC_MUX0-3
         rd(VA + 0x400, 12),          # TX0 path
         rd(VA + 0x480, 12),          # TX1 path
         rd(LPI_TLMM + 0x6000, 2),    # LPI gpio6 (dmic01 clk) cfg/io
         rd(LPI_TLMM + 0x7000, 2),    # LPI gpio7 (dmic01 data)
         rd(LPI_TLMM + 0x8000, 2),
         rd(LPI_TLMM + 0x9000, 2),
         rd(LPI_TLMM + 0xa000, 2),
         rd(LPI_TLMM + 0xb000, 2),
         cleanup(),
         rmw(VA_MUXSEL, 0x1, 0x0),
         clock(CLK_VA_NPL, 19200000, False, 0),
         clock(CLK_VA_CORE, 19200000, False, 0),
         clock(CLK_TX_CORE, 19200000, False, 0),
         devote(HW_DCODEC, 1),
         devote(HW_MACRO, 0)]
    return b''.join(s)


TX = 0x03220000


def script_ap4():
    """ap4 (after ap3: AVCS answers state 1 with 32-byte reply headers, AFE answers BASIC_RSP): plan step 3 again, read only on the
    codec. LPASS hw votes (MACRO 3, DCODEC 4), clocks TX core 0x30C + TX npl 0x30D (the main mic path is TX DEC0 <- DMIC1,
    mixer_paths.xml 'main-mic', AFE port TX_CDC_DMA_TX_3) and VA core 0x30B + VA npl 0x310 (DMIC clocks live in VA TOP_CSR on
    bolero 2.1), all at 19.2 MHz as the DT audio-ref-clk nodes; no muxsel write (bolero-clk-rsc does not write it for VA_CORE_CLK).
    Then dumps of VA/TX macro registers and DMIC LPI pads; cleanup = clocks off + devotes."""
    s = [ready(8000),
         vote(HW_MACRO, 'LPASSMC', 0),
         vote(HW_DCODEC, 'LPASSDC', 1),
         clock(CLK_TX_CORE, 19200000),
         clock(CLK_TX_NPL, 19200000),
         clock(CLK_VA_CORE, 19200000),
         clock(CLK_VA_NPL, 19200000),
         delay(10),
         rd(VA_MUXSEL, 1),
         rd(VA + 0x000, 64),
         rd(VA + 0x100, 8),
         rd(VA + 0x400, 12),
         rd(TX + 0x000, 64),
         rd(TX + 0x100, 16),
         rd(TX + 0x400, 12),
         rd(TX + 0x480, 12),
         rd(LPI_TLMM + 0x6000, 2),
         rd(LPI_TLMM + 0x7000, 2),
         rd(LPI_TLMM + 0x8000, 2),
         rd(LPI_TLMM + 0x9000, 2),
         rd(LPI_TLMM + 0xa000, 2),
         rd(LPI_TLMM + 0xb000, 2),
         cleanup(),
         clock(CLK_VA_NPL, 19200000, False, 0),
         clock(CLK_VA_CORE, 19200000, False, 0),
         clock(CLK_TX_NPL, 19200000, False, 0),
         clock(CLK_TX_CORE, 19200000, False, 0),
         devote(HW_DCODEC, 1),
         devote(HW_MACRO, 0)]
    return b''.join(s)


OP_SHMEM, OP_SHMDUMP = 7, 8
AFE_MAP, AFE_UNMAP = 0x000100EA, 0x000100EC
AFE_PORT_CMD_GET_PARAM_V2 = 0x000100F0
PORT_TX3 = 0xB037            # AFE_PORT_ID_TX_CODEC_DMA_TX_3 (mixer_paths 'audio-record' -> MultiMedia1 <- TX_CDC_DMA_TX_3)


def shmem(size):
    return rec(OP_SHMEM, struct.pack('<I', size), F_STOP)


def shmdump(off, n):
    return rec(OP_SHMDUMP, struct.pack('<II', off, n))


CDC_BITS = [16]   # ap19: the default bit width of the codec DMA port config


def cdc_dma_cfg(rate=48000, bits=None, ch=1, mask=0x1):
    bits = CDC_BITS[0] if bits is None else bits
    return struct.pack('<IIHHHH', 1, rate, bits, 0, ch, mask)


def port_set_param(port, module, param, data, flags=F_STOP):
    # afe_port_cmd_set_param_v2 {port, payload_size, lsw, msw, handle} + afe_port_param_data_v2 + data (in band)
    body = struct.pack('<HHIII', port, 12 + len(data), 0, 0, 0) + struct.pack('<IIHH', module, param, len(data), 0) + data
    return apr(SVC_AFE, AFE_PORT_CMD_SET_PARAM_V2, body, flags=flags)


def port_get_param(port, module, param, size, oob=False, flags=F_STOP):
    # afe_port_cmd_get_param_v2 {port, payload_size, mem hdr lsw/msw/handle, module, param, param_hdr_v1 {module, param, size, rsvd}}
    body = struct.pack('<HHIIIII', port, 12 + size, 0, 1 if oob else 0, 0, module, param) + struct.pack('<IIHH', module, param, size, 0)
    if oob:   # buffer PA low from Slot[6] (offset 20+4), map handle from Slot[5] (offset 20+12); msw 1 = SID 0x1801 (msm-audio-ion)
        return apr(SVC_AFE, AFE_PORT_CMD_GET_PARAM_V2, body, patch=6, patch_off=24, patch2=5, patch2_off=32, flags=flags)
    return apr(SVC_AFE, AFE_PORT_CMD_GET_PARAM_V2, body, flags=flags)


def script_ap5():
    """ap5, plan step 5a (data path to Windows memory), no codec or clock change: (1) CODEC_DMA config of TX_CDC_DMA_TX_3 set
    in band and read back in band (AFE param path); (2) 4 KB contiguous non-cached buffer below 4 GB, AFE shared memory map
    (pool SHMEM8_4K 3, physical, msw 1 = SID 0x1801 as msm-audio-ion with smmu-sid-mask 0xF), and the same GET_PARAM out of band:
    the ADSP must WRITE the parameter into Windows memory (dump of the first 64 bytes before/after); cleanup = unmap."""
    s = [ready(8000),
         port_set_param(PORT_TX3, AFE_MODULE_AUDIO_DEV_INTERFACE, AFE_PARAM_ID_CODEC_DMA_CONFIG, cdc_dma_cfg()),
         port_get_param(PORT_TX3, AFE_MODULE_AUDIO_DEV_INTERFACE, AFE_PARAM_ID_CODEC_DMA_CONFIG, 16, flags=0),
         shmem(4096),
         shmdump(0, 64),
         apr(SVC_AFE, AFE_MAP, struct.pack('<HHIIII', 3, 1, 0, 0, 1, 4096), save=5, patch=6, patch_off=28),
         port_get_param(PORT_TX3, AFE_MODULE_AUDIO_DEV_INTERFACE, AFE_PARAM_ID_CODEC_DMA_CONFIG, 16, oob=True, flags=0),
         delay(20),
         shmdump(0, 64),
         cleanup(),
         apr(SVC_AFE, AFE_UNMAP, struct.pack('<I', 0), patch=5, patch_off=20, flags=0),
         shmdump(0, 64)]
    return b''.join(s)


AFE_PORT_CMD_DEVICE_START_ = 0x000100E5


DEC0_GAIN = [0x12]   # TX_DEC0 volume, signed dB (-84..+40); 0x12 = +18 dB (ap6-ap19, am1-am3); q2qmic 0.1.1: +40 dB


def codec_on():
    """Android order for 'main-mic' (TX DEC0 <- DMIC1) on bolero 2.1 (realme GT SM8350 audio-kernel tx-macro.c/bolero-cdc.c,
    DT bolero-clk-rsc fs-gen-sequence): FS generation in the VA macro, TX MCLK, mux, DMIC clock in VA TOP_CSR, decimator."""
    return [
        # LPI pads (DT dmic01_*_active): gpio6 clk func1 + OE + out high, gpio7 data func1 input
        rmw(LPI_TLMM + 0x6000, 0x23F, 0x204), rmw(LPI_TLMM + 0x6004, 0x2, 0x2),
        rmw(LPI_TLMM + 0x7000, 0x23C, 0x004),
        # fs-gen-sequence (VA 0x3000 = VA+0): MCLK_CONTROL |1, FS_CNT 3 then 1, TOP_CFG0 FS_BROADCAST |2
        rmw(VA + 0x000, 0x1, 0x1), rmw(VA + 0x004, 0x3, 0x3), rmw(VA + 0x004, 0x3, 0x1), rmw(VA + 0x080, 0x2, 0x2),
        # TX MCLK: FREQ_MCLK 9.6 MHz, MCLK_CONTROL, FS_CNT
        rmw(TX + 0x090, 0x1, 0x1), rmw(TX + 0x000, 0x1, 0x1), rmw(TX + 0x004, 0x1, 0x1),
        # TX DMIC MUX0 = DMIC1 (ADC_MUX0_CFG0[7:4] = 2), DEC0 MUX = MSM_DMIC (ADC_MUX0_CFG1 = 0), TX0 CFG0 ADC_DMIC_SEL
        rmw(TX + 0x100, 0xF0, 0x20), rmw(TX + 0x104, 0x3, 0x0), rmw(TX + 0x404, 0x80, 0x80),
        # DMIC clock: VA DMIC_CFG reset off, DMIC0_CTL div (TX 2.4 MHz -> DIV_4 = 2) then enable
        rmw(VA + 0x094, 0x80, 0x00), rmw(VA + 0x084, 0x0E, 0x04), rmw(VA + 0x084, 0x01, 0x01),
        # hw_params 48 kHz (TX0_TX_PATH_CTL[3:0] = 4), DEC PRE_PMU: mode 0, PGA mute
        rmw(TX + 0x400, 0x0F, 0x04), rmw(TX + 0x404, 0x06, 0x00), rmw(TX + 0x400, 0x10, 0x10),
        # POST_PMU: CLK_EN, HPF gate off, HPF 150 Hz + cutoff change pulse, gain TX_DEC0 Volume 102 = +18 dB (0x12)
        rmw(TX + 0x400, 0x20, 0x20), rmw(TX + 0x418, 0x01, 0x00), delay(1),
        rmw(TX + 0x404, 0x60, 0x40), rmw(TX + 0x418, 0x03, 0x02), rmw(TX + 0x418, 0x03, 0x00), rmw(TX + 0x418, 0x03, 0x01), delay(6),
        wr(TX + 0x40C, DEC0_GAIN[0]), delay(40),
        rmw(TX + 0x400, 0x10, 0x00)]   # unmute


def codec_off():
    return [rmw(TX + 0x400, 0x10, 0x10, 0), rmw(TX + 0x400, 0x20, 0x00, 0), rmw(TX + 0x404, 0x06, 0x00, 0),
            rmw(VA + 0x084, 0x01, 0x00, 0), rmw(VA + 0x084, 0x0E, 0x00, 0),
            rmw(TX + 0x004, 0x1, 0x0, 0), rmw(TX + 0x000, 0x1, 0x0, 0),
            rmw(VA + 0x080, 0x2, 0x0, 0), rmw(VA + 0x004, 0x3, 0x0, 0), rmw(VA + 0x000, 0x1, 0x0, 0),
            rmw(LPI_TLMM + 0x6004, 0x2, 0x0, 0), rmw(LPI_TLMM + 0x6000, 0x23F, 0x001, 0), rmw(LPI_TLMM + 0x7000, 0x23C, 0x000, 0)]


def sample_gpio7(n=32):
    return [rd(LPI_TLMM + 0x7004, 1, 0) for _ in range(n)]


def script_ap6():
    """ap6, plan steps 4+5a: votes + clocks (ap4), codec on for the main mic (DMIC1 -> TX DEC0), AFE port TX_CDC_DMA_TX_3
    (0xB037) CODEC_DMA config 48 kHz/16 bit/1 ch mask 0x1 + DEVICE_START, 300 ms, register dumps and 32 reads of the DMIC data pad
    (LPI gpio7 IN: toggling = DMIC clocked and talking); cleanup: DEVICE_STOP, codec off, clocks off, devotes."""
    s = [ready(8000),
         vote(HW_MACRO, 'LPASSMC', 0), vote(HW_DCODEC, 'LPASSDC', 1),
         clock(CLK_TX_CORE, 19200000), clock(CLK_TX_NPL, 19200000), clock(CLK_VA_CORE, 19200000), clock(CLK_VA_NPL, 19200000),
         delay(10)]
    s += sample_gpio7(8)
    s += codec_on()
    s += [port_set_param(PORT_TX3, AFE_MODULE_AUDIO_DEV_INTERFACE, AFE_PARAM_ID_CODEC_DMA_CONFIG, cdc_dma_cfg()),
          apr(SVC_AFE, AFE_PORT_CMD_DEVICE_START_, struct.pack('<HH', PORT_TX3, 0), wait_ms=3000),
          delay(300),
          rd(VA + 0x000, 40), rd(TX + 0x000, 64), rd(TX + 0x100, 4), rd(TX + 0x400, 12),
          rd(LPI_TLMM + 0x6000, 2), rd(LPI_TLMM + 0x7000, 2)]
    s += sample_gpio7(32)
    s += [cleanup(),
          apr(SVC_AFE, AFE_PORT_CMD_DEVICE_STOP, struct.pack('<HH', PORT_TX3, 0), wait_ms=3000, flags=0)]
    s += codec_off()
    s += [clock(CLK_VA_NPL, 19200000, False, 0), clock(CLK_VA_CORE, 19200000, False, 0),
          clock(CLK_TX_NPL, 19200000, False, 0), clock(CLK_TX_CORE, 19200000, False, 0),
          devote(HW_DCODEC, 1), devote(HW_MACRO, 0)]
    return b''.join(s)


OP_ASMREAD = 9
ASM_STREAM_CMD_OPEN_READ_V3 = 0x00010DB4
ASM_STREAM_CMD_SET_ENCDEC_PARAM = 0x00010C10
ASM_PARAM_ID_ENCDEC_ENC_CFG_BLK_V2 = 0x00010DA3
ASM_MEDIA_FMT_MULTI_CHANNEL_PCM_V2 = 0x00010DA5
ASM_STREAM_POSTPROC_TOPO_ID_NONE = 0x00010C68
ASM_CMD_SHARED_MEM_MAP_REGIONS, ASM_CMD_SHARED_MEM_UNMAP_REGIONS = 0x00010D92, 0x00010D94
ASM_SESSION_CMD_RUN_V2, ASM_DATA_CMD_READ_V2 = 0x00010DAA, 0x00010DAC
ASM_STREAM_CMD_CLOSE, ASM_SESSION_CMD_PAUSE = 0x00010BCD, 0x00010BD3   # ap7: CMD_CLOSE (0x100CD) is the q6asm enum, not the opcode
ADM_CMD_DEVICE_OPEN_V5, ADM_CMD_DEVICE_CLOSE_V5, ADM_CMD_MATRIX_MAP_ROUTINGS_V5 = 0x00010326, 0x00010327, 0x00010325
NULL_COPP_TOPOLOGY, ADM_PATH_LIVE_REC, ADM_MATRIX_ID_AUDIO_TX = 0x00010312, 2, 1
SESSION = 1
SPORT = (SESSION << 8) | 1       # ASM session 1, stream 1 (src_port = dest_port, as q6asm)
READ_BYTES = 1920                 # 20 ms of 48 kHz mono 16 bit


def asmread(count, nbytes=READ_BYTES, wait_ms=500, handle_slot=4):
    _token[0] += 0x100
    tmpl = struct.pack('<HHBBHBBHII', APR_HDR_FIELD_SEQ, 40, SVC_ASM, DOM_APPS, SPORT, SVC_ASM, DOM_ADSP, SPORT, 0x8000, ASM_DATA_CMD_READ_V2)
    tmpl += struct.pack('<IIIII', 0, 1, 0, nbytes, 0)   # lsw (engine: Slot[6]), msw 1 = SID 0x1801, handle (engine), size, seq (engine)
    return rec(OP_ASMREAD, struct.pack('<IIIHH', count, nbytes, wait_ms, handle_slot, 0) + tmpl, F_STOP)


def asm_capture_on():
    """q6asm open_read + q6routing (ADM COPP + matrix) + PCM enc cfg + map + run, upstream sound/soc/qcom/qdsp6 order."""
    enc = struct.pack('<IIIIHHIHH8B', ASM_PARAM_ID_ENCDEC_ENC_CFG_BLK_V2, 28, 0, 20, 1, 16, 48000, 1, 0, 3, 0, 0, 0, 0, 0, 0, 0)   # 36 B: param_size 28, blk 20
    return [
        apr(SVC_ASM, ASM_STREAM_CMD_OPEN_READ_V3,
            struct.pack('<IIIIHH', 0, 0, ASM_STREAM_POSTPROC_TOPO_ID_NONE, ASM_MEDIA_FMT_MULTI_CHANNEL_PCM_V2, 16, 0), port=SPORT),
        apr(SVC_ADM, ADM_CMD_DEVICE_OPEN_V5,
            struct.pack('<HHHHIHHI8B', 0, ADM_PATH_LIVE_REC, PORT_TX3, 0xFFFF, NULL_COPP_TOPOLOGY, 1, 16, 48000, 3, 0, 0, 0, 0, 0, 0, 0),
            port=PORT_TX3, sport=PORT_TX3, save=0x103, wait_ms=3000),   # Slot[3] = copp id (reply word 1)
        apr(SVC_ADM, ADM_CMD_MATRIX_MAP_ROUTINGS_V5, struct.pack('<IIHHHH', ADM_MATRIX_ID_AUDIO_TX, 1, SESSION, 1, 0, 0),
            patch=3, patch_off=20 + 12, wait_ms=3000),
        # ap8: the AFE port must run (msm_dai_q6 prepare -> afe_port_start) before the ASM session (ap7: no READ_DONE without it)
        apr(SVC_AFE, AFE_PORT_CMD_DEVICE_START_, struct.pack('<HH', PORT_TX3, 0), wait_ms=3000),
        apr(SVC_ASM, ASM_STREAM_CMD_SET_ENCDEC_PARAM, enc, port=SPORT),
        apr(SVC_ASM, ASM_CMD_SHARED_MEM_MAP_REGIONS, struct.pack('<HHIIII', 3, 1, 0, 0, 1, 8192), save=4, patch=6, patch_off=28,
            token=(SESSION << 8) | 1),
        apr(SVC_ASM, ASM_SESSION_CMD_RUN_V2, struct.pack('<III', 0, 0, 0), port=SPORT, wait_ms=3000)]


def asm_capture_off():
    return [apr(SVC_ASM, ASM_SESSION_CMD_PAUSE, b'', port=SPORT, flags=0, wait_ms=3000),
            apr(SVC_ASM, ASM_STREAM_CMD_CLOSE, b'', port=SPORT, flags=0, wait_ms=3000),
            # ADM close: dest_port (header offset 10) = copp id; the u32 patch also zeroes the low half of the token
            apr(SVC_ADM, ADM_CMD_DEVICE_CLOSE_V5, b'', patch=3, patch_off=10, sport=PORT_TX3, flags=0, wait_ms=3000),
            apr(SVC_ASM, ASM_CMD_SHARED_MEM_UNMAP_REGIONS, struct.pack('<I', 0), patch=4, patch_off=20, flags=0)]


def script_ap7():
    """ap7, plan step 5: ap6 (votes, clocks, codec main mic, AFE TX_CDC_DMA_TX_3 config + start) + ASM capture session 1 through an
    ADM COPP (NULL topology) on 0xB037, shared 8 KB buffer (SID 0x1801 bits, proven in ap5), 250 reads of 20 ms (~5 s) with peak and
    mean square per read and the PCM in \SystemRoot\Temp\q2qapr-capture.pcm; cleanup closes everything in reverse."""
    s = [ready(8000),
         vote(HW_MACRO, 'LPASSMC', 0), vote(HW_DCODEC, 'LPASSDC', 1),
         clock(CLK_TX_CORE, 19200000), clock(CLK_TX_NPL, 19200000), clock(CLK_VA_CORE, 19200000), clock(CLK_VA_NPL, 19200000),
         delay(10)]
    s += codec_on()
    s += [port_set_param(PORT_TX3, AFE_MODULE_AUDIO_DEV_INTERFACE, AFE_PARAM_ID_CODEC_DMA_CONFIG, cdc_dma_cfg()),
          shmem(8192)]
    s += asm_capture_on()
    s += [asmread(250)]
    s += [cleanup()]
    s += asm_capture_off()
    s += [apr(SVC_AFE, AFE_PORT_CMD_DEVICE_STOP, struct.pack('<HH', PORT_TX3, 0), wait_ms=3000, flags=0)]
    s += codec_off()
    s += [clock(CLK_VA_NPL, 19200000, False, 0), clock(CLK_VA_CORE, 19200000, False, 0),
          clock(CLK_TX_NPL, 19200000, False, 0), clock(CLK_TX_CORE, 19200000, False, 0),
          devote(HW_DCODEC, 1), devote(HW_MACRO, 0)]
    return b''.join(s)


def asmread_nf(count):
    r = asmread(count)
    return r[:2] + struct.pack('<H', 0) + r[4:]   # flags 0: a short phase does not stop the script


def pads_dmic23_on():
    # DT dmic23 (LPI gpio8 clk / gpio9 data, func1 as dmic01) + VA DMIC1_CTL (pair 2-3) div 4, on
    return [rmw(LPI_TLMM + 0x8000, 0x23F, 0x204), rmw(LPI_TLMM + 0x8004, 0x2, 0x2), rmw(LPI_TLMM + 0x9000, 0x23C, 0x004),
            rmw(VA + 0x088, 0x0E, 0x04), rmw(VA + 0x088, 0x01, 0x01)]


def pads_dmic23_off():
    return [rmw(VA + 0x088, 0x0F, 0x00, 0), rmw(LPI_TLMM + 0x8004, 0x2, 0x0, 0), rmw(LPI_TLMM + 0x8000, 0x23F, 0x001, 0),
            rmw(LPI_TLMM + 0x9000, 0x23C, 0x000, 0)]


def pad_samples():
    return [rd(LPI_TLMM + 0x6004, 1, 0) for _ in range(8)] + [rd(LPI_TLMM + 0x7004, 1, 0) for _ in range(8)]


def script_ap9():
    """ap9 (after ap8: 49 READ_DONE with all-zero PCM, then no reply at all): q2qapr v8 (an rx intent per reply) and the ap8 capture
    split in phases of 25 reads (0.5 s) on DEC0 with TX DMIC MUX0 = DMIC1 (main-mic), DMIC0, DMIC3 (sub-mic, pair 2-3 clocked
    and padded), DMIC2, with register and pad samples in between; GET_STATE in the cleanup tells whether APR is still alive."""
    s = [ready(8000),
         vote(HW_MACRO, 'LPASSMC', 0), vote(HW_DCODEC, 'LPASSDC', 1),
         clock(CLK_TX_CORE, 19200000), clock(CLK_TX_NPL, 19200000), clock(CLK_VA_CORE, 19200000), clock(CLK_VA_NPL, 19200000),
         delay(10)]
    s += codec_on()
    s += pads_dmic23_on()
    s += [port_set_param(PORT_TX3, AFE_MODULE_AUDIO_DEV_INTERFACE, AFE_PARAM_ID_CODEC_DMA_CONFIG, cdc_dma_cfg()),
          shmem(8192)]
    s += asm_capture_on()
    s += [asmread_nf(25)] + pad_samples() + [rd(VA + 0x080, 8), rd(TX + 0x000, 4), rd(TX + 0x100, 2), rd(TX + 0x400, 12)]
    for dmic in (0, 3, 2):
        s += [rmw(TX + 0x100, 0xF0, (dmic + 1) << 4), asmread_nf(25)]
    s += pad_samples()
    s += [cleanup(), apr(SVC_CORE, AVCS_GET_STATE_, b'', flags=0, wait_ms=1000)]
    s += asm_capture_off()
    s += [apr(SVC_AFE, AFE_PORT_CMD_DEVICE_STOP, struct.pack('<HH', PORT_TX3, 0), wait_ms=3000, flags=0)]
    s += pads_dmic23_off() + codec_off()
    s += [clock(CLK_VA_NPL, 19200000, False, 0), clock(CLK_VA_CORE, 19200000, False, 0),
          clock(CLK_TX_NPL, 19200000, False, 0), clock(CLK_TX_CORE, 19200000, False, 0),
          devote(HW_DCODEC, 1), devote(HW_MACRO, 0), apr(SVC_CORE, AVCS_GET_STATE_, b'', flags=0, wait_ms=1000)]
    return b''.join(s)


OP_SMEM = 10
SMEM_SSR_REASON_LPASS = 423      # Linux qcom_q6v5 / remoteproc: smem item of the ADSP failure reason


def smem(item, n=256):
    return rec(OP_SMEM, struct.pack('<II', item, n))


def script_ap10():
    """ap10 (after ap9: capture stalls after exactly 49 reads (~1 s) in both trials and the DSP no longer answers GET_STATE): the
    ap8 capture unchanged (main mic DMIC1 -> DEC0, 250 reads) + READ-ONLY reads of SMEM item 423 (ADSP failure reason) before the
    capture and in the cleanup, and GET_STATE after the stall."""
    s = [ready(8000), smem(SMEM_SSR_REASON_LPASS),
         vote(HW_MACRO, 'LPASSMC', 0), vote(HW_DCODEC, 'LPASSDC', 1),
         clock(CLK_TX_CORE, 19200000), clock(CLK_TX_NPL, 19200000), clock(CLK_VA_CORE, 19200000), clock(CLK_VA_NPL, 19200000),
         delay(10)]
    s += codec_on()
    s += [port_set_param(PORT_TX3, AFE_MODULE_AUDIO_DEV_INTERFACE, AFE_PARAM_ID_CODEC_DMA_CONFIG, cdc_dma_cfg()),
          shmem(8192)]
    s += asm_capture_on()
    s += [asmread(250)]
    s += [cleanup(), apr(SVC_CORE, AVCS_GET_STATE_, b'', flags=0, wait_ms=1000), delay(500), smem(SMEM_SSR_REASON_LPASS)]
    s += asm_capture_off()
    s += [apr(SVC_AFE, AFE_PORT_CMD_DEVICE_STOP, struct.pack('<HH', PORT_TX3, 0), wait_ms=3000, flags=0)]
    s += codec_off()
    s += [clock(CLK_VA_NPL, 19200000, False, 0), clock(CLK_VA_CORE, 19200000, False, 0),
          clock(CLK_TX_NPL, 19200000, False, 0), clock(CLK_TX_CORE, 19200000, False, 0),
          devote(HW_DCODEC, 1), devote(HW_MACRO, 0), smem(SMEM_SSR_REASON_LPASS)]
    return b''.join(s)


def pad_in(gpio, n=8):
    # LPI pad register +4: bit0 = pad input level, bit1 = direction/out (both kernels agree on these two bits)
    return [rd(LPI_TLMM + gpio * 0x1000 + 4, 1, 0) for _ in range(n)]


def pad_cfg(gpio, mask, value):
    return rmw(LPI_TLMM + gpio * 0x1000, mask, value, 0)


def pad_dir(gpio, value):
    return rmw(LPI_TLMM + gpio * 0x1000 + 4, 0x2, value, 0)


def dmic01_div(div):
    # bolero_dmic_clk_enable divider change: DMIC_CFG freq-change bit 0 for pair 0-1, DMIC0_CTL[3:1], bit cleared
    return [rmw(VA + 0x094, 0x01, 0x01, 0), rmw(VA + 0x084, 0x0E, div << 1, 0), rmw(VA + 0x094, 0x01, 0x00, 0),
            rd(VA + 0x084, 1, 0), rd(VA + 0x094, 1, 0)]


def script_ap11():
    """ap11 (q2qapr v10: the ap8-ap10 stall was the driver's 64-reply table). Same capture as ap8/ap10 (main mic DMIC1 -> TX DEC0,
    TX_CDC_DMA_TX_3, ASM session) in phases of reads, each after ONE change, to locate the zero samples:
      A  50 reads unchanged (the fix: more than 49 reads) + pad input samples of the DMIC clock (LPI gpio6) and data (gpio7);
      B  input path of the pads: gpio6 as GPIO with pull-up in the three bit-9 / +4 bit-1 combinations (1/1 drives high in both
         kernels' readings; 1/0 and 0/1 tell which bit is the output enable), then back to dmic1_clk and 16 input samples
         (a running 2.4 MHz clock reads as a mix of 0 and 1);
      C  data pad pulls during the capture: pull-up 25 reads, pull-down 25 reads, then up/down every 2 reads (a deserializer that
         samples the pad turns each pull change into a step: non-zero PCM even with a dead microphone);
      D  DMIC clock divider of pair 0-1: DIV_8 (2.4 MHz from 19.2 MHz) 50 reads, DIV_16 50 reads, back to DIV_4.
    Cleanup as ap10 + GET_STATE."""
    s = [ready(8000),
         vote(HW_MACRO, 'LPASSMC', 0), vote(HW_DCODEC, 'LPASSDC', 1),
         clock(CLK_TX_CORE, 19200000), clock(CLK_TX_NPL, 19200000), clock(CLK_VA_CORE, 19200000), clock(CLK_VA_NPL, 19200000),
         delay(10)]
    s += codec_on()
    s += [port_set_param(PORT_TX3, AFE_MODULE_AUDIO_DEV_INTERFACE, AFE_PARAM_ID_CODEC_DMA_CONFIG, cdc_dma_cfg()),
          shmem(8192)]
    s += asm_capture_on()
    # A
    s += [asmread_nf(50)] + pad_in(6, 16) + pad_in(7, 16) + [rd(LPI_TLMM + 0x6000, 1, 0), rd(LPI_TLMM + 0x7000, 1, 0)]
    # B: gpio6 GPIO (func 0) with pull-up; (bit9, +4 bit1) = (1,1), (1,0), (0,1); restore func1, no pull, (1,1)
    s += [pad_cfg(6, 0x23F, 0x203), pad_dir(6, 0x2)] + pad_in(6, 4)
    s += [pad_dir(6, 0x0)] + pad_in(6, 4)
    s += [pad_cfg(6, 0x200, 0x000), pad_dir(6, 0x2)] + pad_in(6, 4)
    s += [pad_cfg(6, 0x23F, 0x204), pad_dir(6, 0x2), rd(LPI_TLMM + 0x6000, 2, 0)] + pad_in(6, 16)
    s += [asmread_nf(10)]
    # C: data pad gpio7 (func1 input) pulls
    s += [pad_cfg(7, 0x3, 0x3)] + pad_in(7, 4) + [asmread_nf(25)] + pad_in(7, 4)
    s += [pad_cfg(7, 0x3, 0x1)] + pad_in(7, 4) + [asmread_nf(25)] + pad_in(7, 4)
    for _ in range(4):
        s += [pad_cfg(7, 0x3, 0x3), asmread_nf(2), pad_cfg(7, 0x3, 0x1), asmread_nf(2)]
    s += [rd(LPI_TLMM + 0x7000, 2, 0)]
    # D: divider of the DMIC0/1 clock
    s += dmic01_div(4) + [asmread_nf(50)] + pad_in(6, 16) + pad_in(7, 16)
    s += dmic01_div(5) + [asmread_nf(50)] + pad_in(6, 16) + pad_in(7, 16)
    s += dmic01_div(2) + [rd(VA + 0x000, 2, 0), rd(VA + 0x080, 6, 0), rd(TX + 0x000, 2, 0), rd(TX + 0x090, 1, 0), rd(TX + 0x100, 2, 0),
                          rd(TX + 0x400, 12, 0)]
    s += [cleanup(), apr(SVC_CORE, AVCS_GET_STATE_, b'', flags=0, wait_ms=1000)]
    s += asm_capture_off()
    s += [apr(SVC_AFE, AFE_PORT_CMD_DEVICE_STOP, struct.pack('<HH', PORT_TX3, 0), wait_ms=3000, flags=0)]
    s += codec_off()
    s += [clock(CLK_VA_NPL, 19200000, False, 0), clock(CLK_VA_CORE, 19200000, False, 0),
          clock(CLK_TX_NPL, 19200000, False, 0), clock(CLK_TX_CORE, 19200000, False, 0),
          devote(HW_DCODEC, 1), devote(HW_MACRO, 0), apr(SVC_CORE, AVCS_GET_STATE_, b'', flags=0, wait_ms=1000)]
    return b''.join(s)


def pads_pair_on(clk, data, ctl):
    # DT dmicNN_clk_active (func1, output-high, 2 mA, no pull) / dmicNN_data_active (func1, input, pull kept from sleep: down)
    # + VA TOP_CSR DMICn_CTL div 4 then enable (bolero_dmic_clk_enable)
    return [pad_cfg(clk, 0x23F, 0x204), pad_dir(clk, 0x2), pad_cfg(data, 0x23F, 0x005),
            rmw(VA + ctl, 0x0E, 0x04, 0), rmw(VA + ctl, 0x01, 0x01, 0)]


def pads_pair_off(clk, data, ctl):
    return [rmw(VA + ctl, 0x0F, 0x00, 0), pad_dir(clk, 0x0), pad_cfg(clk, 0x23F, 0x001), pad_cfg(data, 0x23F, 0x001)]


def script_ap12():
    """ap12 (after ap11: the PDM input of TX DEC0 follows the data pad - pull changes on LPI gpio7 give full-scale steps - so
    decimator, codec DMA, ADM, ASM and the Windows buffer all work; with the pull fixed the samples are 0: no microphone drives
    the line). One variable per phase: the DMIC line feeding DEC0 (TX DMIC MUX0), 25 reads each, with the three DT pad pairs
    and VA DMIC clocks of pairs 0-1 (gpio6/7, DMIC0_CTL), 2-3 (gpio8/9, DMIC1_CTL) and 4-5 (gpio12/13, DMIC2_CTL) on:
    DMIC1 (main-mic), DMIC0, DMIC3 (sub-mic), DMIC2, DMIC5 (3rd-mic), DMIC4; clock pad input samples per pair."""
    s = [ready(8000),
         vote(HW_MACRO, 'LPASSMC', 0), vote(HW_DCODEC, 'LPASSDC', 1),
         clock(CLK_TX_CORE, 19200000), clock(CLK_TX_NPL, 19200000), clock(CLK_VA_CORE, 19200000), clock(CLK_VA_NPL, 19200000),
         delay(10)]
    s += codec_on()
    s += pads_pair_on(8, 9, 0x088) + pads_pair_on(12, 13, 0x08C)
    s += [port_set_param(PORT_TX3, AFE_MODULE_AUDIO_DEV_INTERFACE, AFE_PARAM_ID_CODEC_DMA_CONFIG, cdc_dma_cfg()),
          shmem(8192)]
    s += asm_capture_on()
    s += [rd(VA + 0x080, 6, 0), rd(LPI_TLMM + 0x8000, 2, 0), rd(LPI_TLMM + 0x9000, 2, 0), rd(LPI_TLMM + 0xC000, 2, 0),
          rd(LPI_TLMM + 0xD000, 2, 0)]
    for dmic in (1, 0, 3, 2, 5, 4):
        s += [rmw(TX + 0x100, 0xF0, (dmic + 1) << 4, 0), asmread_nf(25)]
        clk = {0: 6, 1: 6, 2: 8, 3: 8, 4: 12, 5: 12}[dmic]
        s += pad_in(clk, 8) + pad_in(clk + 1, 8)
    s += [rmw(TX + 0x100, 0xF0, 0x20, 0)]
    s += [cleanup(), apr(SVC_CORE, AVCS_GET_STATE_, b'', flags=0, wait_ms=1000)]
    s += asm_capture_off()
    s += [apr(SVC_AFE, AFE_PORT_CMD_DEVICE_STOP, struct.pack('<HH', PORT_TX3, 0), wait_ms=3000, flags=0)]
    s += pads_pair_off(12, 13, 0x08C) + pads_pair_off(8, 9, 0x088) + codec_off()
    s += [clock(CLK_VA_NPL, 19200000, False, 0), clock(CLK_VA_CORE, 19200000, False, 0),
          clock(CLK_TX_NPL, 19200000, False, 0), clock(CLK_TX_CORE, 19200000, False, 0),
          devote(HW_DCODEC, 1), devote(HW_MACRO, 0), apr(SVC_CORE, AVCS_GET_STATE_, b'', flags=0, wait_ms=1000)]
    return b''.join(s)


TLMM = 0x0F100000                 # APPS TLMM, GPIO n at +0x1000*n (pinctrl@f000000 + REG_BASE 0x100000); bit 11 eGPIO present,
                                  # bit 12 eGPIO enable (1 = the APPS TLMM owns the pad, 0 = the LPASS LPI TLMM does; pinctrl-lahaina)


def tlmm_dump(first=168, last=182):
    # LPI gpio n <-> TLMM 168 + n (DT cdc_dmic01 qcom,tlmm-pins 174/175 = LPI 6/7, dmic23 177 = LPI 9, dmic45 180 = LPI 12)
    return [rd(TLMM + 0x1000 * n, 2, 0) for n in range(first, last + 1)]


def script_ap13():
    """ap13 (after ap12: all six DMIC lines give exact zeros while the PDM input follows LPI pad pulls, and the DMIC clock pads read
    0 in dmic*_clk). Hypothesis: the APPS TLMM owns the eGPIO pads (CFG bit 12 set by the Windows side), so the LPASS LPI TLMM
    function (dmic1_clk) never reaches the pad. READ the APPS TLMM CFG/IO of GPIO 168-182 (LPI 0-14), then ONE change: clear bit 12
    of GPIO 174/175 (LPI 6/7, DMIC0/1 pair: pad to the LPASS LPI TLMM, the pinctrl-lahaina owner rule) and capture DMIC1 50 reads +
    DMIC0 25 reads with clock-pad samples; TLMM read again. Bit 12 is not set back (next reboot resets it; nothing in Windows uses
    these pads)."""
    s = [ready(8000), ] + tlmm_dump() + [
         vote(HW_MACRO, 'LPASSMC', 0), vote(HW_DCODEC, 'LPASSDC', 1),
         clock(CLK_TX_CORE, 19200000), clock(CLK_TX_NPL, 19200000), clock(CLK_VA_CORE, 19200000), clock(CLK_VA_NPL, 19200000),
         delay(10)]
    s += codec_on()
    s += [port_set_param(PORT_TX3, AFE_MODULE_AUDIO_DEV_INTERFACE, AFE_PARAM_ID_CODEC_DMA_CONFIG, cdc_dma_cfg()),
          shmem(8192)]
    s += asm_capture_on()
    s += [asmread_nf(25)] + pad_in(6, 8)
    s += [rmw(TLMM + 0x1000 * 174, 0x1000, 0x0, 0), rmw(TLMM + 0x1000 * 175, 0x1000, 0x0, 0)]
    s += pad_in(6, 16) + pad_in(7, 16) + [asmread_nf(50)]
    s += [rmw(TX + 0x100, 0xF0, 0x10, 0), asmread_nf(25), rmw(TX + 0x100, 0xF0, 0x20, 0)]
    s += pad_in(6, 16) + pad_in(7, 16) + tlmm_dump(174, 175)
    s += [cleanup(), apr(SVC_CORE, AVCS_GET_STATE_, b'', flags=0, wait_ms=1000)]
    s += asm_capture_off()
    s += [apr(SVC_AFE, AFE_PORT_CMD_DEVICE_STOP, struct.pack('<HH', PORT_TX3, 0), wait_ms=3000, flags=0)]
    s += codec_off()
    s += [clock(CLK_VA_NPL, 19200000, False, 0), clock(CLK_VA_CORE, 19200000, False, 0),
          clock(CLK_TX_NPL, 19200000, False, 0), clock(CLK_TX_CORE, 19200000, False, 0),
          devote(HW_DCODEC, 1), devote(HW_MACRO, 0), apr(SVC_CORE, AVCS_GET_STATE_, b'', flags=0, wait_ms=1000)]
    return b''.join(s)


def tlmm_in(n, k):
    return [rd(TLMM + 0x1000 * n + 4, 1, 0) for _ in range(k)]


def script_ap14():
    """ap14 (after ap13: GPIO 174/175 CFG 0x801 = eGPIO present, owned by LPASS; the APPS TLMM IN of 174 read 1 once after the
    capture while the LPI IN bit of gpio6 reads 0 in func1). READ-ONLY on the pads: APPS TLMM IN of 174 (DMIC0/1 clock) and 175
    (data) sampled 48 times with the DMIC0/1 clock on, 24 times with VA DMIC0_CTL enable cleared (the only change, restored), and
    again on; DMIC1 capture 25 reads before and after."""
    s = [ready(8000), vote(HW_MACRO, 'LPASSMC', 0), vote(HW_DCODEC, 'LPASSDC', 1),
         clock(CLK_TX_CORE, 19200000), clock(CLK_TX_NPL, 19200000), clock(CLK_VA_CORE, 19200000), clock(CLK_VA_NPL, 19200000),
         delay(10)] + tlmm_in(174, 16) + tlmm_in(175, 16)
    s += codec_on()
    s += [port_set_param(PORT_TX3, AFE_MODULE_AUDIO_DEV_INTERFACE, AFE_PARAM_ID_CODEC_DMA_CONFIG, cdc_dma_cfg()),
          shmem(8192)]
    s += asm_capture_on()
    s += [asmread_nf(25)] + tlmm_in(174, 48) + tlmm_in(175, 48)
    s += [rmw(VA + 0x084, 0x01, 0x00, 0)] + tlmm_in(174, 24) + tlmm_in(175, 24) + [rmw(VA + 0x084, 0x01, 0x01, 0)]
    s += tlmm_in(174, 24) + tlmm_in(175, 24) + [asmread_nf(25)]
    s += [cleanup(), apr(SVC_CORE, AVCS_GET_STATE_, b'', flags=0, wait_ms=1000)]
    s += asm_capture_off()
    s += [apr(SVC_AFE, AFE_PORT_CMD_DEVICE_STOP, struct.pack('<HH', PORT_TX3, 0), wait_ms=3000, flags=0)]
    s += codec_off()
    s += [clock(CLK_VA_NPL, 19200000, False, 0), clock(CLK_VA_CORE, 19200000, False, 0),
          clock(CLK_TX_NPL, 19200000, False, 0), clock(CLK_TX_CORE, 19200000, False, 0),
          devote(HW_DCODEC, 1), devote(HW_MACRO, 0), apr(SVC_CORE, AVCS_GET_STATE_, b'', flags=0, wait_ms=1000)]
    return b''.join(s)


OP_I2C = 11
PMIC = 0x59                       # s2mpb02 on both i2c-gpio buses: 0 = main (gpio78/79), 1 = sub (gpio76/77)


def i2c(bus, op, reg, val=0, addr=PMIC):
    return rec(OP_I2C, struct.pack('<BBBBB3x', bus, op, addr, reg, val))


def pmic_dump(bus):
    return [i2c(bus, 0, r) for r in [0x00] + list(range(0x0D, 0x13)) + list(range(0x1E, 0x30))]


def mics_sweep(n=10):
    s = []
    for dmic, data in ((1, 175), (3, 177), (5, 181)):
        s += [rmw(TX + 0x100, 0xF0, (dmic + 1) << 4, 0), asmread_nf(n)] + tlmm_in(data, 8)
    return s + [rmw(TX + 0x100, 0xF0, 0x20, 0)]


def script_ap15():
    """ap15 (after ap14: the DMIC0/1 clock toggles on the pad (APPS TLMM IN of GPIO 174) but the data pad stays 0: the microphones
    do not answer; the audio DT has no microphone supply, so it is a rail Android keeps always-on). q2qapr v11 (I2C step).
    READ-ONLY dump of both s2mpb02 (ID, buck/buck-boost CTRL 0x0D-0x12, LDO1-18 CTRL 0x1E-0x2F), then one rail at a time, each put
    back to its exact old value before the next: the always-on DT rails without a driver consumer that are off under Windows
    (vsel = (mV - 600) / 25 | enable bit 7, as LDO11 for the S Pen): sub L12 2.9 V (0xDC), sub L18 3.3 V (0xEC), main L8 1.8 V (0xB0,
    AKM hall dvdd). Per phase DMIC1 / DMIC3 / DMIC5 10 reads each with all three pad pairs and VA DMIC clocks on + data pad samples
    (APPS TLMM IN of GPIO 175 / 177 / 181)."""
    s = [ready(8000)] + pmic_dump(0) + pmic_dump(1) + [
         vote(HW_MACRO, 'LPASSMC', 0), vote(HW_DCODEC, 'LPASSDC', 1),
         clock(CLK_TX_CORE, 19200000), clock(CLK_TX_NPL, 19200000), clock(CLK_VA_CORE, 19200000), clock(CLK_VA_NPL, 19200000),
         delay(10)]
    s += codec_on()
    s += pads_pair_on(8, 9, 0x088) + pads_pair_on(12, 13, 0x08C)
    s += [port_set_param(PORT_TX3, AFE_MODULE_AUDIO_DEV_INTERFACE, AFE_PARAM_ID_CODEC_DMA_CONFIG, cdc_dma_cfg()),
          shmem(8192)]
    s += asm_capture_on()
    s += mics_sweep()
    for bus, reg, val in ((1, 0x29, 0xDC), (1, 0x2F, 0xEC), (0, 0x25, 0xB0)):
        s += [i2c(bus, 2, reg, val), delay(50)] + mics_sweep() + [i2c(bus, 3, reg), i2c(bus, 0, reg)]
    s += [cleanup(), i2c(1, 3, 0x29), i2c(1, 3, 0x2F), i2c(0, 3, 0x25), apr(SVC_CORE, AVCS_GET_STATE_, b'', flags=0, wait_ms=1000)]
    s += asm_capture_off()
    s += [apr(SVC_AFE, AFE_PORT_CMD_DEVICE_STOP, struct.pack('<HH', PORT_TX3, 0), wait_ms=3000, flags=0)]
    s += pads_pair_off(12, 13, 0x08C) + pads_pair_off(8, 9, 0x088) + codec_off()
    s += [clock(CLK_VA_NPL, 19200000, False, 0), clock(CLK_VA_CORE, 19200000, False, 0),
          clock(CLK_TX_NPL, 19200000, False, 0), clock(CLK_TX_CORE, 19200000, False, 0),
          devote(HW_DCODEC, 1), devote(HW_MACRO, 0), apr(SVC_CORE, AVCS_GET_STATE_, b'', flags=0, wait_ms=1000)]
    return b''.join(s)


def script_ap16():
    """ap16 (Android ground truth 2026-12-07: AudioRecord MIC gives real level, no regulator changes while recording, same DMIC1 ->
    DEC0 route; always-on rails without consumer in Android: pm8350c L12 1.8 V / L9 2.9 V (RPMh), s2mpb02 main BB 3.5 V and sub BB
    3.3 V). Variable of the trial: L12C + L9C voted on by the ADSP PEP file (RADS.bin + PMICVREGVOTE, hook side). Here:
      A  DMIC1/3/5 sweep (10 reads each) + 100 reads of DMIC1 with the PEP rails on;
      B  + sub BB 3.3 V (BB1CTRL2 0x10 = 0x38, then BB1CTRL1 0x0F = 0xD8: enable 0xC0), sweep, both restored to the exact old values;
      C  + main BB 3.5 V (BB1CTRL2 already 0x48; 0x0F = 0xD8), sweep, restored.
    READ of both BB register pairs first; cleanup as ap15 (restores repeated after cleanup())."""
    s = [ready(8000), i2c(0, 0, 0x0F), i2c(0, 0, 0x10), i2c(1, 0, 0x0F), i2c(1, 0, 0x10),
         vote(HW_MACRO, 'LPASSMC', 0), vote(HW_DCODEC, 'LPASSDC', 1),
         clock(CLK_TX_CORE, 19200000), clock(CLK_TX_NPL, 19200000), clock(CLK_VA_CORE, 19200000), clock(CLK_VA_NPL, 19200000),
         delay(10)]
    s += codec_on()
    s += pads_pair_on(8, 9, 0x088) + pads_pair_on(12, 13, 0x08C)
    s += [port_set_param(PORT_TX3, AFE_MODULE_AUDIO_DEV_INTERFACE, AFE_PARAM_ID_CODEC_DMA_CONFIG, cdc_dma_cfg()),
          shmem(8192)]
    s += asm_capture_on()
    s += mics_sweep() + [asmread_nf(100)]
    s += [i2c(1, 2, 0x10, 0x38), i2c(1, 2, 0x0F, 0xD8), delay(50)] + mics_sweep() +          [i2c(1, 3, 0x0F), i2c(1, 3, 0x10), i2c(1, 0, 0x0F), i2c(1, 0, 0x10)]
    s += [i2c(0, 2, 0x0F, 0xD8), delay(50)] + mics_sweep() + [i2c(0, 3, 0x0F), i2c(0, 0, 0x0F)]
    s += [cleanup(), i2c(1, 3, 0x0F), i2c(1, 3, 0x10), i2c(0, 3, 0x0F), apr(SVC_CORE, AVCS_GET_STATE_, b'', flags=0, wait_ms=1000)]
    s += asm_capture_off()
    s += [apr(SVC_AFE, AFE_PORT_CMD_DEVICE_STOP, struct.pack('<HH', PORT_TX3, 0), wait_ms=3000, flags=0)]
    s += pads_pair_off(12, 13, 0x08C) + pads_pair_off(8, 9, 0x088) + codec_off()
    s += [clock(CLK_VA_NPL, 19200000, False, 0), clock(CLK_VA_CORE, 19200000, False, 0),
          clock(CLK_TX_NPL, 19200000, False, 0), clock(CLK_TX_CORE, 19200000, False, 0),
          devote(HW_DCODEC, 1), devote(HW_MACRO, 0), apr(SVC_CORE, AVCS_GET_STATE_, b'', flags=0, wait_ms=1000)]
    return b''.join(s)


def script_ap17():
    """ap17 (after ap16b: with the PEP votes of pm8350c L12 1.8 V + L9 2.9 V the DMICs answer: DMIC1/3/5 noise floors rms 6/11/16;
    the s2mpb02 BB rails changed nothing). Hook variable: only L12C in the ADSP PEP file. Here: DMIC1/3/5 sweep + 150 reads of DMIC1,
    no I2C, no rail writes."""
    s = [ready(8000),
         vote(HW_MACRO, 'LPASSMC', 0), vote(HW_DCODEC, 'LPASSDC', 1),
         clock(CLK_TX_CORE, 19200000), clock(CLK_TX_NPL, 19200000), clock(CLK_VA_CORE, 19200000), clock(CLK_VA_NPL, 19200000),
         delay(10)]
    s += codec_on()
    s += pads_pair_on(8, 9, 0x088) + pads_pair_on(12, 13, 0x08C)
    s += [port_set_param(PORT_TX3, AFE_MODULE_AUDIO_DEV_INTERFACE, AFE_PARAM_ID_CODEC_DMA_CONFIG, cdc_dma_cfg()),
          shmem(8192)]
    s += asm_capture_on()
    s += mics_sweep() + [asmread_nf(150)]
    s += [cleanup(), apr(SVC_CORE, AVCS_GET_STATE_, b'', flags=0, wait_ms=1000)]
    s += asm_capture_off()
    s += [apr(SVC_AFE, AFE_PORT_CMD_DEVICE_STOP, struct.pack('<HH', PORT_TX3, 0), wait_ms=3000, flags=0)]
    s += pads_pair_off(12, 13, 0x08C) + pads_pair_off(8, 9, 0x088) + codec_off()
    s += [clock(CLK_VA_NPL, 19200000, False, 0), clock(CLK_VA_CORE, 19200000, False, 0),
          clock(CLK_TX_NPL, 19200000, False, 0), clock(CLK_TX_CORE, 19200000, False, 0),
          devote(HW_DCODEC, 1), devote(HW_MACRO, 0), apr(SVC_CORE, AVCS_GET_STATE_, b'', flags=0, wait_ms=1000)]
    return b''.join(s)


def script_ap18():
    """ap18 (sound test with the operator): ap17 (only L12C voted in the ADSP PEP file) with 500 reads (10 s, the 1 MB PCM buffer of q2qapr holds 546) of DMIC1 after the
    sweep; the operator talks / taps near the phone during the capture (about 3 min after the restart)."""
    s = script_ap17()
    old = asmread_nf(150)
    assert s.count(old) == 1
    return s.replace(old, asmread_nf(500))


AVCS_GET_STATE_ = 0x0001290C
def script_ap19():
    """ap19 (am3: the endpoint works but the user hears it very low and with a seam every 20 ms; the q2qapr PCM of ap18b has the same
    seam at a fixed phase inside each DSP frame, so it is DSP side). Variable: the codec DMA port TX_CDC_DMA_TX_3 at 24 bit, as Android
    (tinymix: TX_CDC_DMA_TX_3 S24_LE); ADM COPP / ASM stay 16 bit (the COPP converts). ap18 otherwise (sweep + 500 reads of DMIC1)."""
    CDC_BITS[0] = 24
    try:
        return script_ap18()
    finally:
        CDC_BITS[0] = 16


OP_STREAM = 12


def stream(nbytes=READ_BYTES, nbuf=4, stride=2048, handle_slot=4):
    """q2qmic only (src/q2qmic/q2qmic_apr.c DoStream): nbuf ASM reads kept queued, each READ_DONE copied to the WaveRT buffer and
    re-queued until the stream stops; same READ_V2 template as asmread()."""
    tmpl = struct.pack('<HHBBHBBHII', APR_HDR_FIELD_SEQ, 40, SVC_ASM, DOM_APPS, SPORT, SVC_ASM, DOM_ADSP, SPORT, 0x9000, ASM_DATA_CMD_READ_V2)
    tmpl += struct.pack('<IIIII', 0, 1, 0, nbytes, 0)
    return rec(OP_STREAM, struct.pack('<IIIHH', nbytes, nbuf, stride, handle_slot, 0) + tmpl, F_STOP)


def script_mic(gain=0x12):
    """q2qmic capture session (2026-12-07): the ap17 sequence for DMIC1 only (no DMIC2-5 pads, no sweep) with the STREAM step in place of
    the fixed reads; cleanup as ap17."""
    s = [ready(8000),
         vote(HW_MACRO, 'LPASSMC', 0), vote(HW_DCODEC, 'LPASSDC', 1),
         clock(CLK_TX_CORE, 19200000), clock(CLK_TX_NPL, 19200000), clock(CLK_VA_CORE, 19200000), clock(CLK_VA_NPL, 19200000),
         delay(10)]
    DEC0_GAIN[0] = gain
    try:
        s += codec_on()
    finally:
        DEC0_GAIN[0] = 0x12
    s += [port_set_param(PORT_TX3, AFE_MODULE_AUDIO_DEV_INTERFACE, AFE_PARAM_ID_CODEC_DMA_CONFIG, cdc_dma_cfg()),
          shmem(8192)]
    s += asm_capture_on()
    s += [stream()]   # q2qmic 0.1.1: script_mic(gain=0x28)
    s += [cleanup()]
    s += asm_capture_off()
    s += [apr(SVC_AFE, AFE_PORT_CMD_DEVICE_STOP, struct.pack('<HH', PORT_TX3, 0), wait_ms=3000, flags=0)]
    s += codec_off()
    s += [clock(CLK_VA_NPL, 19200000, False, 0), clock(CLK_VA_CORE, 19200000, False, 0),
          clock(CLK_TX_NPL, 19200000, False, 0), clock(CLK_TX_CORE, 19200000, False, 0),
          devote(HW_DCODEC, 1), devote(HW_MACRO, 0)]
    return b''.join(s)


SCRIPTS = {'ap2': script_ap2, 'ap4': script_ap4, 'ap5': script_ap5, 'ap6': script_ap6, 'ap7': script_ap7, 'ap8': script_ap7,
           'ap9': script_ap9, 'ap10': script_ap10, 'ap11': script_ap11, 'ap12': script_ap12, 'ap13': script_ap13, 'ap14': script_ap14, 'ap15': script_ap15, 'ap16': script_ap16, 'ap17': script_ap17, 'ap18': script_ap18, 'mic': script_mic, 'ap19': script_ap19}

NAMES = {0x01: 'result', 0x10: 'ifaces st', 0x11: 'ifaces n', 0x12: 'open dev', 0x13: 'query if', 0x14: 'if size/ver',
         0x15: 'script read st', 0x16: 'script len', 0x17: 'if deref fn',
         **{0x18 + i: 'if fn[%d]' % i for i in range(12)}, 0x20: 'glink_open', 0x21: 'wait connected', 0x22: 'intent err',
         0x23: 'intents', 0x30: 'tx token', 0x31: 'tx ret', 0x32: 'state seen', 0x33: 'state', 0x34: 'last rx op',
         0x40: 'EVENT', 0x41: 'rx intent req size', 0x42: 'remote intent', 0x43: 'tx_done', 0x44: 'rx count',
         0x45: 'intent req ret', 0x50: 'close', 0x51: 'wait local disc', 0x52: 'close confirmed', 0x60: 'apr token',
         0x61: 'apr tx', 0x62: 'reply op', 0x63: 'reply w0', 0x64: 'reply w1', 0x65: 'CLEANUP at', 0x66: 'step',
         0x67: 'step ok', 0x68: 'failed step+1', 0x6E: 'bad record at', 0x6F: 'bad pkt len', 0x6D: 'shm op without buffer',
         0x70: 'shm PA lo', 0x71: 'shm PA hi', 0x72: 'shm size', 0x73: 'shm mapped<<8|unmapped', 0x74: 'shm LEFT ALLOCATED', 0x4B: 'remote intents', 0x80: 'read size', 0x81: 'peak', 0x82: 'mean square', 0x83: 'read tx err',
         0x84: 'read timeout at', 0x85: 'bad frame', 0x86: 'reads ok', 0x87: 'pcm file st', 0x88: 'pcm bytes', 0x4C: 'extra intents', 0x90: 'smem bad magic', 0x91: 'smem part size', 0x92: 'smem free uncached',
         0x93: 'smem bad canary at', 0x94: 'smem item size', 0x95: 'smem item<<8|found'}


def decode(regs, mmio=None):
    for i in range(0, len(regs) - 7, 8):
        k, v = struct.unpack_from('<II', regs, i)
        extra = ''
        if k == 0x66:
            extra = ' (idx %d op %d)' % (v >> 16, v & 0xFFFF)
        print('%02x %-18s %08x%s' % (k, NAMES.get(k, '?'), v, extra))
    if mmio:
        o = 0
        while o + 12 <= len(mmio):
            phys, n = struct.unpack_from('<QI', mmio, o)
            vals = struct.unpack_from('<%dI' % n, mmio, o + 12)
            kind = 'WR ' if phys >> 63 else ('RMW' if (phys >> 62) & 1 else ('SHM' if (phys >> 61) & 1 else ('SMEM' if (phys >> 60) & 1 else ('I2C' if (phys >> 59) & 1 else 'RD '))))
            if kind == 'SMEM':
                txt = b''.join(struct.pack('<I', x) for x in vals).split(bytes(1))[0]
                print('SMEM item %d: %r' % (phys & 0xFFFF, txt.decode('ascii', 'replace')))
            else:
                print(kind, '%08x' % (phys & 0x0FFFFFFFFFFFFFFF), ' '.join('%08x' % x for x in vals))
            o += 12 + 4 * n


def main():
    if sys.argv[1] == 'build':
        data = SCRIPTS[sys.argv[2]]()
        open(sys.argv[3], 'wb').write(data)
        print('script', sys.argv[2], len(data), 'bytes')
    elif sys.argv[1] == 'decode':
        decode(open(sys.argv[2], 'rb').read(), open(sys.argv[3], 'rb').read() if len(sys.argv) > 3 else None)


if __name__ == '__main__':
    main()
