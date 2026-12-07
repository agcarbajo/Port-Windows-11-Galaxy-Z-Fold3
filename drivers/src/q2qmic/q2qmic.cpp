/* SPDX-License-Identifier: GPL-2.0-only
 * q2qmic (2026-12-07, microphone front): PortCls WaveRT capture miniport for the Galaxy Z Fold3 (q2q) main microphone.
 *
 * Root-enumerated adapter (Root\Q2qMic) with two subdevices:
 *   Topology: pin 0 = microphone (bridge, KSNODETYPE_MICROPHONE, in) -> pin 1 = bridge out, no nodes (software volume);
 *   Wave:     pin 0 = capture host pin (out, sink, 48 kHz 16-bit mono PCM only), pin 1 = bridge in, one ADC node.
 * Physical connection Topology pin 1 -> Wave pin 1, so the audio endpoint builder makes one capture endpoint (Microphone).
 * The data comes from the ADSP through our own APR client (q2qmic_apr.c, the engine of src/q2qapr): stream RUN starts a capture
 * session thread (votes, clocks, DMIC1 -> TX DEC0, CODEC_DMA 0xB037, ASM/ADM capture) whose 20 ms ASM reads are copied into the
 * WaveRT cyclic buffer by Q2qMicSink; the position is the byte count written. PAUSE/STOP ask the session to stop (it runs its
 * cleanup); the stream destructor waits for it. One stream at a time. The ADSP itself (Samsung image, PIL, PEP file with the
 * pm8350c L12 vote that powers the microphones) is armed outside this driver.
 * 0.1.4: TX_DEC0 +24 dB (silence floor ~ Android's) and the software gain from the registry (SoftwareGainDb, default 18).
 * 0.1.3: +6 dB software gain (saturated); smoothed position 30 ms behind the data (am5: stale ring data read at each 20 ms join).
 * 0.1.1: WaveRT buffer at least 200 ms (broke IAudioClient::Initialize, am4); 0.1.2: requested size kept; sizes recorded (0xA0/0xA1).
 */
#define PC_IMPLEMENTATION 1
#define _NEW_DELETE_OPERATORS_
extern "C" {
#include <ntddk.h>
}
#include <initguid.h>
#include <portcls.h>
#include <stdunk.h>
#include <ksmedia.h>

#define Q2Q_TAG 'cimQ'
#define Q2Q_RATE 48000
#define Q2Q_BITS 16
#define Q2Q_CH 1
#define Q2Q_LAG 2880ull   /* 30 ms */

extern "C" {
void Q2qMicAprInit(PDRIVER_OBJECT drv);
NTSTATUS Q2qMicSessionStart(void);
void Q2qMicSessionStop(BOOLEAN wait);
void Q2qMicSink(const UCHAR *pcm, ULONG bytes);
void Q2qMicNote(ULONG id, ULONG value);
DRIVER_INITIALIZE DriverEntry;
}

void *__cdecl operator new(size_t n, POOL_FLAGS f, ULONG tag) { return ExAllocatePool2(f, n, tag); }
void __cdecl operator delete(void *p, POOL_FLAGS, ULONG) { if (p) ExFreePool(p); }
void __cdecl operator delete(void *p, size_t) { if (p) ExFreePool(p); }
void __cdecl operator delete[](void *p) { if (p) ExFreePool(p); }
void __cdecl operator delete[](void *p, size_t) { if (p) ExFreePool(p); }

/* ---------------------------------------------------------------- descriptors */
static KSDATARANGE_AUDIO StreamRange = {
    { sizeof(KSDATARANGE_AUDIO), 0, 0, 0, STATICGUIDOF(KSDATAFORMAT_TYPE_AUDIO), STATICGUIDOF(KSDATAFORMAT_SUBTYPE_PCM),
      STATICGUIDOF(KSDATAFORMAT_SPECIFIER_WAVEFORMATEX) },
    Q2Q_CH, Q2Q_BITS, Q2Q_BITS, Q2Q_RATE, Q2Q_RATE
};
static PKSDATARANGE StreamRanges[] = { (PKSDATARANGE)&StreamRange };
static KSDATARANGE BridgeRange = {
    sizeof(KSDATARANGE), 0, 0, 0, STATICGUIDOF(KSDATAFORMAT_TYPE_AUDIO), STATICGUIDOF(KSDATAFORMAT_SUBTYPE_ANALOG),
    STATICGUIDOF(KSDATAFORMAT_SPECIFIER_NONE)
};
static PKSDATARANGE BridgeRanges[] = { &BridgeRange };

static PCPIN_DESCRIPTOR WavePins[] = {
    { 1, 1, 0, NULL, { 0, NULL, 0, NULL, 1, StreamRanges, KSPIN_DATAFLOW_OUT, KSPIN_COMMUNICATION_SINK,
                       &KSCATEGORY_AUDIO, &KSAUDFNAME_RECORDING_CONTROL, 0 } },
    { 0, 0, 0, NULL, { 0, NULL, 0, NULL, 1, BridgeRanges, KSPIN_DATAFLOW_IN, KSPIN_COMMUNICATION_NONE,
                       &KSNODETYPE_MICROPHONE, NULL, 0 } },
};
static PCNODE_DESCRIPTOR WaveNodes[] = { { 0, NULL, &KSNODETYPE_ADC, NULL } };
static PCCONNECTION_DESCRIPTOR WaveConnections[] = {
    { PCFILTER_NODE, 1, 0, 1 },   /* bridge pin -> ADC in */
    { 0, 0, PCFILTER_NODE, 0 },   /* ADC out -> host pin */
};
static const GUID WaveCategories[] = { STATICGUIDOF(KSCATEGORY_AUDIO), STATICGUIDOF(KSCATEGORY_CAPTURE), STATICGUIDOF(KSCATEGORY_REALTIME) };
static PCFILTER_DESCRIPTOR WaveFilter = {
    0, NULL, sizeof(PCPIN_DESCRIPTOR), SIZEOF_ARRAY(WavePins), WavePins, sizeof(PCNODE_DESCRIPTOR), SIZEOF_ARRAY(WaveNodes),
    WaveNodes, SIZEOF_ARRAY(WaveConnections), WaveConnections, SIZEOF_ARRAY(WaveCategories), WaveCategories
};

static PCPIN_DESCRIPTOR TopoPins[] = {
    { 0, 0, 0, NULL, { 0, NULL, 0, NULL, 1, BridgeRanges, KSPIN_DATAFLOW_IN, KSPIN_COMMUNICATION_NONE,
                       &KSNODETYPE_MICROPHONE, NULL, 0 } },
    { 0, 0, 0, NULL, { 0, NULL, 0, NULL, 1, BridgeRanges, KSPIN_DATAFLOW_OUT, KSPIN_COMMUNICATION_NONE,
                       &KSCATEGORY_AUDIO, NULL, 0 } },
};
static PCCONNECTION_DESCRIPTOR TopoConnections[] = { { PCFILTER_NODE, 0, PCFILTER_NODE, 1 } };
static const GUID TopoCategories[] = { STATICGUIDOF(KSCATEGORY_AUDIO), STATICGUIDOF(KSCATEGORY_TOPOLOGY) };
static PCFILTER_DESCRIPTOR TopoFilter = {
    0, NULL, sizeof(PCPIN_DESCRIPTOR), SIZEOF_ARRAY(TopoPins), TopoPins, sizeof(PCNODE_DESCRIPTOR), 0, NULL,
    SIZEOF_ARRAY(TopoConnections), TopoConnections, SIZEOF_ARRAY(TopoCategories), TopoCategories
};

static BOOLEAN FormatOk(PKSDATAFORMAT f)
{
    PWAVEFORMATEX w;
    if (!f || f->FormatSize < sizeof(KSDATAFORMAT_WAVEFORMATEX)) return FALSE;
    if (!IsEqualGUIDAligned(f->MajorFormat, KSDATAFORMAT_TYPE_AUDIO) ||
        !IsEqualGUIDAligned(f->Specifier, KSDATAFORMAT_SPECIFIER_WAVEFORMATEX)) return FALSE;
    w = &((PKSDATAFORMAT_WAVEFORMATEX)f)->WaveFormatEx;
    if (w->nChannels != Q2Q_CH || w->nSamplesPerSec != Q2Q_RATE || w->wBitsPerSample != Q2Q_BITS || w->nBlockAlign != 2) return FALSE;
    if (w->wFormatTag == WAVE_FORMAT_PCM) return (BOOLEAN)IsEqualGUIDAligned(f->SubFormat, KSDATAFORMAT_SUBTYPE_PCM);
    if (w->wFormatTag == WAVE_FORMAT_EXTENSIBLE && w->cbSize >= 22 &&
        f->FormatSize >= sizeof(KSDATAFORMAT) + sizeof(WAVEFORMATEXTENSIBLE)) {
        PWAVEFORMATEXTENSIBLE x = (PWAVEFORMATEXTENSIBLE)w;
        return (BOOLEAN)(IsEqualGUIDAligned(x->SubFormat, KSDATAFORMAT_SUBTYPE_PCM) && x->Samples.wValidBitsPerSample == Q2Q_BITS);
    }
    return FALSE;
}

/* ---------------------------------------------------------------- stream */
class CStream : public IMiniportWaveRTStream, public CUnknown {
public:
    DECLARE_STD_UNKNOWN();
    DEFINE_STD_CONSTRUCTOR(CStream);
    ~CStream();
    IMP_IMiniportWaveRTStream;
    NTSTATUS Init(PPORTWAVERTSTREAM port);
    void Sink(const UCHAR *pcm, ULONG bytes);
private:
    PPORTWAVERTSTREAM m_Port;
    PMDL m_Mdl;
    PUCHAR m_Va;
    ULONG m_Size;
    ULONGLONG m_Written;
    ULONGLONG m_FirstQpc, m_FirstWritten, m_LastPos;   /* 0.1.3: smoothed position */
    KSSTATE m_State;
};

static KSPIN_LOCK SinkLock;
/* 0.1.4: software gain after the codec, Services\q2qmic\Parameters\SoftwareGainDb (0..30 dB, default Q2Q_SWGAIN_DB), read at
   every stream start so it can be tuned without a rebuild or a reboot (next recording). Q8 factors of 0..30 dB: */
static const USHORT GainQ8[31] = { 256, 287, 322, 362, 406, 455, 511, 573, 643, 722, 810, 908, 1019, 1144, 1283, 1440, 1615, 1812, 2033, 2282, 2560, 2872, 3223, 3616, 4057, 4552, 5108, 5731, 6430, 7215, 8095 };
#define Q2Q_SWGAIN_DB 18
static volatile LONG SwGainQ8 = 0;
static UNICODE_STRING SvcPath;
static WCHAR SvcPathBuf[256];

static VOID ReadGain(VOID)
{
    RTL_QUERY_REGISTRY_TABLE q[2];
    ULONG db = Q2Q_SWGAIN_DB, def = Q2Q_SWGAIN_DB;
    WCHAR path[300];
    if (SvcPath.Length && SvcPath.Length / sizeof(WCHAR) < 280) {
        RtlZeroMemory(path, sizeof(path));
        RtlCopyMemory(path, SvcPath.Buffer, SvcPath.Length);
        RtlCopyMemory(path + SvcPath.Length / sizeof(WCHAR), L"\\Parameters", 11 * sizeof(WCHAR));
        RtlZeroMemory(q, sizeof(q));
        q[0].Flags = RTL_QUERY_REGISTRY_DIRECT | RTL_QUERY_REGISTRY_TYPECHECK;
        q[0].Name = (PWSTR)L"SoftwareGainDb";
        q[0].EntryContext = &db;
        q[0].DefaultType = (REG_DWORD << RTL_QUERY_REGISTRY_TYPECHECK_SHIFT) | REG_DWORD;
        q[0].DefaultData = &def;
        q[0].DefaultLength = sizeof(def);
        if (!NT_SUCCESS(RtlQueryRegistryValues(RTL_REGISTRY_ABSOLUTE | RTL_REGISTRY_OPTIONAL, path, q, NULL, NULL))) db = def;
    }
    if (db > 30) db = 30;
    InterlockedExchange(&SwGainQ8, GainQ8[db]);
}
static CStream *SinkStream;
static volatile LONG StreamCount;

void Q2qMicSink(const UCHAR *pcm, ULONG bytes)
{
    KIRQL irql;
    KeAcquireSpinLock(&SinkLock, &irql);
    if (SinkStream) SinkStream->Sink(pcm, bytes);
    KeReleaseSpinLock(&SinkLock, irql);
}

void CStream::Sink(const UCHAR *pcm, ULONG bytes)
{
    /* under SinkLock */
    ULONG pos, first;
    if (!m_Va || !m_Size || m_State != KSSTATE_RUN || bytes > m_Size) return;
    pos = (ULONG)(m_Written % m_Size);
    first = m_Size - pos < bytes ? m_Size - pos : bytes;
    /* software gain (0.1.3: fixed +6 dB; 0.1.4: SoftwareGainDb), saturated; whole samples (pos and bytes are even) */
    for (ULONG k = 0; k + 1 < bytes; k += 2) {
        LONG v = ((LONG)*(const SHORT *)(pcm + k) * SwGainQ8) / 256;
        if (v > 32767) v = 32767; else if (v < -32768) v = -32768;
        *(SHORT *)(m_Va + (k < first ? pos + k : k - first)) = (SHORT)v;
    }
    if (!m_FirstQpc) { m_FirstQpc = (ULONGLONG)KeQueryPerformanceCounter(NULL).QuadPart; m_FirstWritten = m_Written; }
    m_Written += bytes;
}

NTSTATUS CStream::Init(PPORTWAVERTSTREAM port)
{
    KIRQL irql;
    m_Port = port;
    m_Port->AddRef();
    m_State = KSSTATE_STOP;
    KeAcquireSpinLock(&SinkLock, &irql);
    SinkStream = this;
    KeReleaseSpinLock(&SinkLock, irql);
    return STATUS_SUCCESS;
}

CStream::~CStream()
{
    KIRQL irql;
    Q2qMicSessionStop(TRUE);
    KeAcquireSpinLock(&SinkLock, &irql);
    if (SinkStream == this) SinkStream = NULL;
    KeReleaseSpinLock(&SinkLock, irql);
    if (m_Mdl) {
        if (m_Va) m_Port->UnmapAllocatedPages(m_Va, m_Mdl);
        m_Port->FreePagesFromMdl(m_Mdl);
    }
    if (m_Port) m_Port->Release();
    InterlockedDecrement(&StreamCount);
}

STDMETHODIMP_(NTSTATUS) CStream::NonDelegatingQueryInterface(_In_ REFIID iid, _COM_Outptr_ PVOID *obj)
{
    if (IsEqualGUIDAligned(iid, IID_IUnknown)) *obj = PVOID(PUNKNOWN(PMINIPORTWAVERTSTREAM(this)));
    else if (IsEqualGUIDAligned(iid, IID_IMiniportWaveRTStream)) *obj = PVOID(PMINIPORTWAVERTSTREAM(this));
    else { *obj = NULL; return STATUS_INVALID_PARAMETER; }
    PUNKNOWN(*obj)->AddRef();
    return STATUS_SUCCESS;
}

STDMETHODIMP_(NTSTATUS) CStream::SetFormat(_In_ PKSDATAFORMAT f) { return FormatOk(f) ? STATUS_SUCCESS : STATUS_INVALID_PARAMETER; }

STDMETHODIMP_(NTSTATUS) CStream::SetState(_In_ KSSTATE s)
{
    KIRQL irql;
    NTSTATUS st = STATUS_SUCCESS;
    if (s == KSSTATE_RUN && m_State != KSSTATE_RUN) {
        KeAcquireSpinLock(&SinkLock, &irql);
        m_State = KSSTATE_RUN;
        KeReleaseSpinLock(&SinkLock, irql);
        ReadGain();
        st = Q2qMicSessionStart();   /* the position stays put until the ADSP delivers the first 20 ms */
        if (!NT_SUCCESS(st)) {
            KeAcquireSpinLock(&SinkLock, &irql);
            m_State = KSSTATE_PAUSE;
            KeReleaseSpinLock(&SinkLock, irql);
        }
        return st;
    }
    if (s != KSSTATE_RUN && m_State == KSSTATE_RUN) Q2qMicSessionStop(FALSE);
    KeAcquireSpinLock(&SinkLock, &irql);
    m_State = s;
    if (s == KSSTATE_STOP) { m_Written = 0; m_FirstQpc = 0; m_FirstWritten = 0; m_LastPos = 0; }
    KeReleaseSpinLock(&SinkLock, irql);
    return st;
}

STDMETHODIMP_(NTSTATUS) CStream::GetPosition(_Out_ PKSAUDIO_POSITION p)
{
    KIRQL irql;
    KeAcquireSpinLock(&SinkLock, &irql);
    /* 0.1.3 (am5: the engine read up to a frame past the reported position and got stale ring data at every 20 ms join): the
       position advances smoothly at 96000 B/s from the first frame, Q2Q_LAG behind it, never past the bytes written and never back */
    {
        LARGE_INTEGER f, now = KeQueryPerformanceCounter(&f);
        ULONGLONG pos = 0;
        if (m_FirstQpc && f.QuadPart) {
            ULONGLONG el = ((ULONGLONG)(now.QuadPart - (LONGLONG)m_FirstQpc) * (Q2Q_RATE * 2ull)) / (ULONGLONG)f.QuadPart;
            el &= ~1ull;
            pos = m_FirstWritten + el > Q2Q_LAG ? m_FirstWritten + el - Q2Q_LAG : 0;
            if (pos > m_Written) pos = m_Written;
            if (m_Written - pos > (ULONGLONG)m_Size * 3 / 4) {   /* too far behind the writes: resync one lag behind */
                pos = m_Written > Q2Q_LAG ? m_Written - Q2Q_LAG : 0;
                m_FirstQpc = (ULONGLONG)now.QuadPart; m_FirstWritten = pos + Q2Q_LAG;
            }
            if (pos < m_LastPos) pos = m_LastPos;
            m_LastPos = pos;
        }
        p->PlayOffset = m_Size ? pos % m_Size : 0;
    }
    p->WriteOffset = p->PlayOffset;
    KeReleaseSpinLock(&SinkLock, irql);
    return STATUS_SUCCESS;
}

STDMETHODIMP_(NTSTATUS) CStream::AllocateAudioBuffer(_In_ ULONG req, _Out_ PMDL *mdl, _Out_ ULONG *actual, _Out_ ULONG *offset,
                                                      _Out_ MEMORY_CACHING_TYPE *cache)
{
    PHYSICAL_ADDRESS high;
    KIRQL irql;
    ULONG size = (req + 1) & ~1u;
    *mdl = NULL; *actual = 0; *offset = 0; *cache = MmCached;
    /* 0.1.1 forced >= 200 ms here: the audio engine then failed IAudioClient::Initialize (0x8007001F, am4); 0.1.2 keeps the request */
    Q2qMicNote(0xA0, req);
    Q2qMicNote(0xA1, size);
    if (m_Mdl || size == 0 || size > Q2Q_RATE * 2 * 2) return STATUS_INVALID_PARAMETER;   /* at most 2 s */
    high.QuadPart = -1;
    PMDL m = m_Port->AllocatePagesForMdl(high, size);
    if (!m) return STATUS_INSUFFICIENT_RESOURCES;
    PUCHAR va = (PUCHAR)m_Port->MapAllocatedPages(m, MmCached);
    if (!va) { m_Port->FreePagesFromMdl(m); return STATUS_INSUFFICIENT_RESOURCES; }
    RtlZeroMemory(va, size);
    KeAcquireSpinLock(&SinkLock, &irql);
    m_Mdl = m; m_Va = va; m_Size = size; m_Written = 0; m_FirstQpc = 0; m_FirstWritten = 0; m_LastPos = 0;
    KeReleaseSpinLock(&SinkLock, irql);
    *mdl = m; *actual = size;
    return STATUS_SUCCESS;
}

STDMETHODIMP_(VOID) CStream::FreeAudioBuffer(_In_opt_ PMDL mdl, _In_ ULONG size)
{
    KIRQL irql;
    PUCHAR va;
    UNREFERENCED_PARAMETER(size);
    if (!mdl || mdl != m_Mdl) return;
    KeAcquireSpinLock(&SinkLock, &irql);
    va = m_Va; m_Va = NULL; m_Size = 0; m_Mdl = NULL;
    KeReleaseSpinLock(&SinkLock, irql);
    if (va) m_Port->UnmapAllocatedPages(va, mdl);
    m_Port->FreePagesFromMdl(mdl);
}

STDMETHODIMP_(VOID) CStream::GetHWLatency(_Out_ KSRTAUDIO_HWLATENCY *l)
{
    l->FifoSize = 1920 * 4;   /* the queued ASM reads */
    l->ChipsetDelay = 0;
    l->CodecDelay = 0;
}

STDMETHODIMP_(NTSTATUS) CStream::GetPositionRegister(_Out_ KSRTAUDIO_HWREGISTER *r) { UNREFERENCED_PARAMETER(r); return STATUS_NOT_SUPPORTED; }
STDMETHODIMP_(NTSTATUS) CStream::GetClockRegister(_Out_ KSRTAUDIO_HWREGISTER *r) { UNREFERENCED_PARAMETER(r); return STATUS_NOT_SUPPORTED; }

/* ---------------------------------------------------------------- wave miniport */
class CWave : public IMiniportWaveRT, public CUnknown {
public:
    DECLARE_STD_UNKNOWN();
    DEFINE_STD_CONSTRUCTOR(CWave);
    ~CWave() { if (m_Port) m_Port->Release(); }
    IMP_IMiniportWaveRT;
private:
    PPORTWAVERT m_Port;
};

STDMETHODIMP_(NTSTATUS) CWave::NonDelegatingQueryInterface(_In_ REFIID iid, _COM_Outptr_ PVOID *obj)
{
    if (IsEqualGUIDAligned(iid, IID_IUnknown)) *obj = PVOID(PUNKNOWN(PMINIPORTWAVERT(this)));
    else if (IsEqualGUIDAligned(iid, IID_IMiniport)) *obj = PVOID(PMINIPORT(this));
    else if (IsEqualGUIDAligned(iid, IID_IMiniportWaveRT)) *obj = PVOID(PMINIPORTWAVERT(this));
    else { *obj = NULL; return STATUS_INVALID_PARAMETER; }
    PUNKNOWN(*obj)->AddRef();
    return STATUS_SUCCESS;
}

STDMETHODIMP_(NTSTATUS) CWave::Init(_In_ PUNKNOWN adapter, _In_ PRESOURCELIST res, _In_ PPORTWAVERT port)
{
    UNREFERENCED_PARAMETER(adapter);
    UNREFERENCED_PARAMETER(res);
    m_Port = port;
    m_Port->AddRef();
    return STATUS_SUCCESS;
}

STDMETHODIMP_(NTSTATUS) CWave::GetDescription(_Out_ PPCFILTER_DESCRIPTOR *d) { *d = &WaveFilter; return STATUS_SUCCESS; }

STDMETHODIMP_(NTSTATUS) CWave::DataRangeIntersection(_In_ ULONG pin, _In_ PKSDATARANGE range, _In_ PKSDATARANGE mine, _In_ ULONG outLen,
                                                    _Out_writes_bytes_to_opt_(outLen, *resLen) PVOID res, _Out_ PULONG resLen)
{
    UNREFERENCED_PARAMETER(pin); UNREFERENCED_PARAMETER(range); UNREFERENCED_PARAMETER(mine);
    UNREFERENCED_PARAMETER(outLen); UNREFERENCED_PARAMETER(res); UNREFERENCED_PARAMETER(resLen);
    return STATUS_NOT_IMPLEMENTED;   /* the PortCls default handler builds the 48 kHz / 16 bit / mono format */
}

STDMETHODIMP_(NTSTATUS) CWave::GetDeviceDescription(_Out_ PDEVICE_DESCRIPTION d)
{
    RtlZeroMemory(d, sizeof(*d));
    d->Version = DEVICE_DESCRIPTION_VERSION;
    d->Master = TRUE;
    d->ScatterGather = TRUE;
    d->Dma32BitAddresses = TRUE;
    d->InterfaceType = PCIBus;
    d->MaximumLength = 0xFFFFFFFF;
    return STATUS_SUCCESS;
}

STDMETHODIMP_(NTSTATUS) CWave::NewStream(_Out_ PMINIPORTWAVERTSTREAM *out, _In_ PPORTWAVERTSTREAM port, _In_ ULONG pin, _In_ BOOLEAN capture,
                                        _In_ PKSDATAFORMAT f)
{
    *out = NULL;
    if (pin != 0 || !capture || !FormatOk(f)) return STATUS_INVALID_PARAMETER;
    if (InterlockedIncrement(&StreamCount) > 1) { InterlockedDecrement(&StreamCount); return STATUS_INSUFFICIENT_RESOURCES; }
    CStream *s = new (POOL_FLAG_NON_PAGED, Q2Q_TAG) CStream(NULL);
    if (!s) { InterlockedDecrement(&StreamCount); return STATUS_INSUFFICIENT_RESOURCES; }
    s->AddRef();
    NTSTATUS st = s->Init(port);
    if (NT_SUCCESS(st)) st = s->QueryInterface(IID_IMiniportWaveRTStream, (PVOID *)out);
    s->Release();   /* the destructor decrements StreamCount when the last reference goes */
    return st;
}

/* ---------------------------------------------------------------- topology miniport */
class CTopo : public IMiniportTopology, public CUnknown {
public:
    DECLARE_STD_UNKNOWN();
    DEFINE_STD_CONSTRUCTOR(CTopo);
    ~CTopo() {}
    IMP_IMiniportTopology;
};

STDMETHODIMP_(NTSTATUS) CTopo::NonDelegatingQueryInterface(_In_ REFIID iid, _COM_Outptr_ PVOID *obj)
{
    if (IsEqualGUIDAligned(iid, IID_IUnknown)) *obj = PVOID(PUNKNOWN(PMINIPORTTOPOLOGY(this)));
    else if (IsEqualGUIDAligned(iid, IID_IMiniport)) *obj = PVOID(PMINIPORT(this));
    else if (IsEqualGUIDAligned(iid, IID_IMiniportTopology)) *obj = PVOID(PMINIPORTTOPOLOGY(this));
    else { *obj = NULL; return STATUS_INVALID_PARAMETER; }
    PUNKNOWN(*obj)->AddRef();
    return STATUS_SUCCESS;
}

STDMETHODIMP_(NTSTATUS) CTopo::Init(_In_ PUNKNOWN adapter, _In_ PRESOURCELIST res, _In_ PPORTTOPOLOGY port)
{
    UNREFERENCED_PARAMETER(adapter); UNREFERENCED_PARAMETER(res); UNREFERENCED_PARAMETER(port);
    return STATUS_SUCCESS;
}

STDMETHODIMP_(NTSTATUS) CTopo::GetDescription(_Out_ PPCFILTER_DESCRIPTOR *d) { *d = &TopoFilter; return STATUS_SUCCESS; }

STDMETHODIMP_(NTSTATUS) CTopo::DataRangeIntersection(_In_ ULONG pin, _In_ PKSDATARANGE range, _In_ PKSDATARANGE mine, _In_ ULONG outLen,
                                                    _Out_writes_bytes_to_opt_(outLen, *resLen) PVOID res, _Out_ PULONG resLen)
{
    UNREFERENCED_PARAMETER(pin); UNREFERENCED_PARAMETER(range); UNREFERENCED_PARAMETER(mine);
    UNREFERENCED_PARAMETER(outLen); UNREFERENCED_PARAMETER(res); UNREFERENCED_PARAMETER(resLen);
    return STATUS_NOT_IMPLEMENTED;
}

/* ---------------------------------------------------------------- adapter */
static NTSTATUS AddSubdevice(PDEVICE_OBJECT dev, PIRP irp, PRESOURCELIST res, REFCLSID portClass, PUNKNOWN miniport, PCWSTR name,
                             PPORT *portOut)
{
    PPORT port = NULL;
    NTSTATUS st = PcNewPort(&port, portClass);
    if (NT_SUCCESS(st)) st = port->Init(dev, irp, miniport, NULL, res);
    if (NT_SUCCESS(st)) st = PcRegisterSubdevice(dev, (PWSTR)name, port);
    if (!NT_SUCCESS(st)) { if (port) port->Release(); return st; }
    *portOut = port;
    return st;
}

static NTSTATUS StartDevice(PDEVICE_OBJECT dev, PIRP irp, PRESOURCELIST res)
{
    PPORT topoPort = NULL, wavePort = NULL;
    NTSTATUS st;
    CTopo *topo = new (POOL_FLAG_NON_PAGED, Q2Q_TAG) CTopo(NULL);
    CWave *wave = new (POOL_FLAG_NON_PAGED, Q2Q_TAG) CWave(NULL);
    if (!topo || !wave) {
        if (topo) delete topo;
        if (wave) delete wave;
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    topo->AddRef();
    wave->AddRef();
    st = AddSubdevice(dev, irp, res, CLSID_PortTopology, PUNKNOWN(PMINIPORTTOPOLOGY(topo)), L"Topology", &topoPort);
    if (NT_SUCCESS(st)) st = AddSubdevice(dev, irp, res, CLSID_PortWaveRT, PUNKNOWN(PMINIPORTWAVERT(wave)), L"Wave", &wavePort);
    if (NT_SUCCESS(st)) st = PcRegisterPhysicalConnection(dev, PUNKNOWN(topoPort), 1, PUNKNOWN(wavePort), 1);
    if (topoPort) topoPort->Release();
    if (wavePort) wavePort->Release();
    topo->Release();
    wave->Release();
    return st;
}

static NTSTATUS AddDevice(PDRIVER_OBJECT drv, PDEVICE_OBJECT pdo)
{
    return PcAddAdapterDevice(drv, pdo, PCPFNSTARTDEVICE(StartDevice), 4, 0);
}

extern "C" NTSTATUS DriverEntry(PDRIVER_OBJECT drv, PUNICODE_STRING path)
{
    KeInitializeSpinLock(&SinkLock);
    SinkStream = NULL;
    SvcPath.Buffer = SvcPathBuf; SvcPath.Length = 0; SvcPath.MaximumLength = sizeof(SvcPathBuf);
    if (path && path->Length < sizeof(SvcPathBuf)) RtlCopyUnicodeString(&SvcPath, path);
    ReadGain();
    StreamCount = 0;
    Q2qMicAprInit(drv);
    return PcInitializeAdapterDriver(drv, path, PDRIVER_ADD_DEVICE(AddDevice));
}
