// q2q_miccap (2026-12-07, microphone front): WASAPI check of the q2qmic capture endpoint from a trial hook or a shell.
//   q2q_miccap list                              every capture endpoint (all states): name, state, id; default endpoint; mix format
//   q2q_miccap cap <seconds> <out.wav> [match]   shared-mode capture from the active capture endpoint whose name contains <match>
//                                                (default "Fold3"; "default" = default endpoint): level per 100 ms (rms / peak in
//                                                16-bit units), summary (quiet p10 / median / p90 / max), silent-flag packets, WAV.
// Exit code: 0 ok, 2 no endpoint, 3 WASAPI error (HRESULT printed).
#define NOMINMAX
#include <windows.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <functiondiscoverykeys_devpkey.h>
#include <stdio.h>
#include <math.h>
#include <vector>
#include <algorithm>
#include <string>

#define CHECK(x) do { HRESULT _h = (x); if (FAILED(_h)) { printf("FAIL %s hr=0x%08lx\n", #x, (unsigned long)_h); return 3; } } while (0)

static std::wstring Name(IMMDevice *d)
{
    IPropertyStore *ps = nullptr;
    std::wstring n = L"?";
    if (SUCCEEDED(d->OpenPropertyStore(STGM_READ, &ps))) {
        PROPVARIANT v; PropVariantInit(&v);
        if (SUCCEEDED(ps->GetValue(PKEY_Device_FriendlyName, &v)) && v.vt == VT_LPWSTR) n = v.pwszVal;
        PropVariantClear(&v);
        ps->Release();
    }
    return n;
}

static void PrintFormat(const WAVEFORMATEX *f)
{
    printf("  format tag 0x%04x ch %u rate %lu bits %u align %u", f->wFormatTag, f->nChannels, f->nSamplesPerSec, f->wBitsPerSample, f->nBlockAlign);
    if (f->wFormatTag == WAVE_FORMAT_EXTENSIBLE) {
        const WAVEFORMATEXTENSIBLE *x = (const WAVEFORMATEXTENSIBLE *)f;
        printf(" valid %u float %d", x->Samples.wValidBitsPerSample, x->SubFormat.Data1 == 3);
    }
    printf("\n");
}

static int List(IMMDeviceEnumerator *en)
{
    IMMDeviceCollection *c = nullptr;
    UINT n = 0;
    CHECK(en->EnumAudioEndpoints(eCapture, DEVICE_STATEMASK_ALL, &c));
    c->GetCount(&n);
    printf("capture endpoints: %u\n", n);
    for (UINT i = 0; i < n; i++) {
        IMMDevice *d = nullptr;
        if (FAILED(c->Item(i, &d))) continue;
        DWORD st = 0; LPWSTR id = nullptr;
        d->GetState(&st); d->GetId(&id);
        printf("endpoint %u state %lu name \"%ls\" id %ls\n", i, st, Name(d).c_str(), id ? id : L"?");
        if (st == DEVICE_STATE_ACTIVE) {
            IAudioClient *ac = nullptr;
            if (SUCCEEDED(d->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, (void **)&ac))) {
                WAVEFORMATEX *mf = nullptr;
                if (SUCCEEDED(ac->GetMixFormat(&mf))) { PrintFormat(mf); CoTaskMemFree(mf); }
                ac->Release();
            }
        }
        CoTaskMemFree(id);
        d->Release();
    }
    c->Release();
    IMMDevice *def = nullptr;
    if (SUCCEEDED(en->GetDefaultAudioEndpoint(eCapture, eConsole, &def))) { printf("default capture: \"%ls\"\n", Name(def).c_str()); def->Release(); }
    else printf("default capture: none\n");
    return n ? 0 : 2;
}

static void WriteWav(const char *path, const std::vector<short> &s, DWORD rate)
{
    FILE *f = fopen(path, "wb");
    if (!f) { printf("cannot write %s\n", path); return; }
    DWORD data = (DWORD)(s.size() * 2), riff = 36 + data, fmt = 16, br = rate * 2;
    WORD pcm = 1, ch = 1, align = 2, bits = 16;
    fwrite("RIFF", 1, 4, f); fwrite(&riff, 4, 1, f); fwrite("WAVEfmt ", 1, 8, f); fwrite(&fmt, 4, 1, f);
    fwrite(&pcm, 2, 1, f); fwrite(&ch, 2, 1, f); fwrite(&rate, 4, 1, f); fwrite(&br, 4, 1, f); fwrite(&align, 2, 1, f); fwrite(&bits, 2, 1, f);
    fwrite("data", 1, 4, f); fwrite(&data, 4, 1, f);
    if (!s.empty()) fwrite(s.data(), 2, s.size(), f);
    fclose(f);
}

static int Capture(IMMDeviceEnumerator *en, double seconds, const char *out, const wchar_t *match)
{
    IMMDevice *dev = nullptr;
    if (_wcsicmp(match, L"default") == 0) {
        CHECK(en->GetDefaultAudioEndpoint(eCapture, eConsole, &dev));
    } else {
        IMMDeviceCollection *c = nullptr; UINT n = 0;
        CHECK(en->EnumAudioEndpoints(eCapture, DEVICE_STATE_ACTIVE, &c));
        c->GetCount(&n);
        for (UINT i = 0; i < n && !dev; i++) {
            IMMDevice *d = nullptr;
            if (SUCCEEDED(c->Item(i, &d))) { if (wcsstr(Name(d).c_str(), match)) dev = d; else d->Release(); }
        }
        c->Release();
    }
    if (!dev) { printf("no active capture endpoint matching \"%ls\"\n", match); return 2; }
    printf("endpoint \"%ls\"\n", Name(dev).c_str());
    IAudioClient *ac = nullptr;
    CHECK(dev->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, (void **)&ac));
    WAVEFORMATEX *mf = nullptr;
    CHECK(ac->GetMixFormat(&mf));
    PrintFormat(mf);
    bool isFloat = mf->wFormatTag == WAVE_FORMAT_IEEE_FLOAT ||
                   (mf->wFormatTag == WAVE_FORMAT_EXTENSIBLE && ((WAVEFORMATEXTENSIBLE *)mf)->SubFormat.Data1 == 3);
    UINT ch = mf->nChannels, rate = mf->nSamplesPerSec, bits = mf->wBitsPerSample;
    CHECK(ac->Initialize(AUDCLNT_SHAREMODE_SHARED, 0, 10000000, 0, mf, nullptr));
    IAudioCaptureClient *cc = nullptr;
    CHECK(ac->GetService(__uuidof(IAudioCaptureClient), (void **)&cc));
    SYSTEMTIME t0; GetSystemTime(&t0);
    ULONGLONG tick0 = GetTickCount64();
    CHECK(ac->Start());
    printf("start %02u:%02u:%02u.%03u UTC (tick %llu)\n", t0.wHour, t0.wMinute, t0.wSecond, t0.wMilliseconds, tick0);
    std::vector<short> pcm;
    size_t want = (size_t)(seconds * rate);
    unsigned silentPk = 0, discPk = 0, packets = 0;
    while (pcm.size() < want && GetTickCount64() - tick0 < (ULONGLONG)(seconds * 1000) + 5000) {
        Sleep(10);
        UINT32 next = 0;
        if (FAILED(cc->GetNextPacketSize(&next))) break;
        while (next) {
            BYTE *data; UINT32 frames; DWORD flags;
            if (FAILED(cc->GetBuffer(&data, &frames, &flags, nullptr, nullptr))) { next = 0; break; }
            packets++;
            if (flags & AUDCLNT_BUFFERFLAGS_SILENT) silentPk++;
            if (flags & AUDCLNT_BUFFERFLAGS_DATA_DISCONTINUITY) discPk++;
            for (UINT32 i = 0; i < frames; i++) {
                double v = 0;
                if (!(flags & AUDCLNT_BUFFERFLAGS_SILENT)) {
                    if (isFloat && bits == 32) v = ((float *)data)[i * ch] * 32768.0;
                    else if (bits == 16) v = ((short *)data)[i * ch];
                    else if (bits == 32) v = ((int *)data)[i * ch] / 65536.0;
                }
                if (v > 32767) v = 32767; if (v < -32768) v = -32768;
                pcm.push_back((short)lrint(v));
            }
            cc->ReleaseBuffer(frames);
            if (FAILED(cc->GetNextPacketSize(&next))) next = 0;
        }
    }
    ac->Stop();
    printf("captured %zu frames (%.2f s) in %llu ms, packets %u, silent-flag %u, discontinuity %u\n", pcm.size(), pcm.size() / (double)rate,
           GetTickCount64() - tick0, packets, silentPk, discPk);
    std::vector<double> rmsv;
    size_t win = rate / 10;
    for (size_t i = 0; i + win <= pcm.size(); i += win) {
        double sq = 0; int peak = 0;
        for (size_t k = i; k < i + win; k++) { sq += (double)pcm[k] * pcm[k]; peak = std::max(peak, abs((int)pcm[k])); }
        double r = sqrt(sq / win);
        rmsv.push_back(r);
        printf("%6.1f s rms %8.1f peak %5d\n", i / (double)rate, r, peak);
    }
    if (!rmsv.empty()) {
        std::vector<double> s = rmsv;
        std::sort(s.begin(), s.end());
        double q = s[s.size() / 10];
        size_t loud = 0;
        for (double r : rmsv) if (r > 3 * q) loud++;
        printf("summary windows %zu rms quiet(p10) %.1f median %.1f p90 %.1f max %.1f, windows >3x quiet %zu\n", s.size(), q, s[s.size() / 2],
               s[s.size() * 9 / 10], s.back(), loud);
    }
    WriteWav(out, pcm, rate);
    CoTaskMemFree(mf);
    cc->Release(); ac->Release(); dev->Release();
    return pcm.empty() ? 3 : 0;
}

int wmain(int argc, wchar_t **argv)
{
    setvbuf(stdout, nullptr, _IONBF, 0);
    if (argc < 2) { printf("usage: q2q_miccap list | cap <seconds> <out.wav> [match]\n"); return 1; }
    CHECK(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
    IMMDeviceEnumerator *en = nullptr;
    CHECK(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator), (void **)&en));
    int r = 1;
    if (_wcsicmp(argv[1], L"list") == 0) r = List(en);
    else if (_wcsicmp(argv[1], L"cap") == 0 && argc >= 4) {
        char out[MAX_PATH];
        WideCharToMultiByte(CP_ACP, 0, argv[3], -1, out, MAX_PATH, nullptr, nullptr);
        r = Capture(en, _wtof(argv[2]), out, argc >= 5 ? argv[4] : L"Fold3");
    }
    en->Release();
    CoUninitialize();
    return r;
}
