// Drives the effect DLL the way the audio engine does, without installing it.
// usage: apo_test JamesDspApo.dll assets
#include "Settings.h"
#include "Shared.h"
#include <audioenginebaseapo.h>
#include <audiomediatype.h>
#include <ks.h>
#include <ksmedia.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <vector>

static int failures = 0;
static void check(bool ok, const char* what, double got = 0)
{
    std::printf("%s %-58s %g\n", ok ? "ok  " : "FAIL", what, got);
    std::fflush(stdout);
    failures += !ok;
}

// Just enough of a media type: only the uncompressed description is used.
struct MediaType : IAudioMediaType {
    UNCOMPRESSEDAUDIOFORMAT f{};
    MediaType(unsigned channels, float rate, bool isFloat = true)
    {
        f.guidFormatType = isFloat ? KSDATAFORMAT_SUBTYPE_IEEE_FLOAT : KSDATAFORMAT_SUBTYPE_PCM;
        f.dwSamplesPerFrame = channels;
        f.dwBytesPerSampleContainer = isFloat ? 4 : 2;
        f.dwValidBitsPerSample = isFloat ? 32 : 16;
        f.fFramesPerSecond = rate;
    }
    STDMETHODIMP QueryInterface(REFIID, void**) override { return E_NOINTERFACE; }
    STDMETHODIMP_(ULONG) AddRef() override { return 1; }
    STDMETHODIMP_(ULONG) Release() override { return 1; }
    STDMETHODIMP IsCompressedFormat(BOOL* c) override { *c = FALSE; return S_OK; }
    STDMETHODIMP IsEqual(IAudioMediaType*, DWORD*) override { return E_NOTIMPL; }
    STDMETHODIMP_(const WAVEFORMATEX*) GetAudioFormat() override { return nullptr; }
    STDMETHODIMP GetUncompressedAudioFormat(UNCOMPRESSEDAUDIOFORMAT* out) override { *out = f; return S_OK; }
};

static void writeSettings(const std::wstring& folder, const std::string& text)
{
    std::filesystem::path p = std::filesystem::path(folder) / kSettingsFile, t = p;
    t += L".tmp";
    std::ofstream(t, std::ios::binary) << text;
    // The effect may be reading the old one at this moment; the program
    // waits for it in the same way.
    for (int i = 0; i < 20 && !MoveFileExW(t.c_str(), p.c_str(), MOVEFILE_REPLACE_EXISTING); i++) {
        if (i == 19)
            std::printf("     the settings were not replaced: error %lu\n", GetLastError());
        Sleep(10);
    }
}

int wmain(int argc, wchar_t** argv)
{
    if (argc < 3)
        return 2;
    wchar_t temp[MAX_PATH];
    GetTempPathW(MAX_PATH, temp);
    std::wstring folder = std::wstring(temp) + L"jamesdsp_apo_prueba_\u00f1";
    std::filesystem::remove_all(folder);
    std::filesystem::create_directories(folder);
    std::filesystem::copy(argv[2], folder, std::filesystem::copy_options::recursive);
    SetEnvironmentVariableW(L"JAMESDSP_DATA", folder.c_str());
    writeSettings(folder, "powered_on=true\noutput_postgain=-6\nversion=1\n");

    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    HMODULE dll = LoadLibraryW(argv[1]);
    check(dll != nullptr, "the DLL loads", GetLastError());
    if (!dll)
        return 1;
    auto getClass = (HRESULT(STDAPICALLTYPE*)(REFCLSID, REFIID, void**))GetProcAddress(dll, "DllGetClassObject");
    auto canUnload = (HRESULT(STDAPICALLTYPE*)())GetProcAddress(dll, "DllCanUnloadNow");
    IClassFactory* f = nullptr;
    check(getClass && SUCCEEDED(getClass(CLSID_JamesDspApo, IID_PPV_ARGS(&f))), "class factory");

    IAudioProcessingObject* apo = nullptr;
    IAudioProcessingObjectRT* rt = nullptr;
    IAudioProcessingObjectConfiguration* conf = nullptr;
    IAudioSystemEffects* fx = nullptr;
    check(SUCCEEDED(f->CreateInstance(nullptr, IID_PPV_ARGS(&apo))), "create");
    check(SUCCEEDED(apo->QueryInterface(IID_PPV_ARGS(&rt))) && SUCCEEDED(apo->QueryInterface(IID_PPV_ARGS(&conf)))
              && SUCCEEDED(apo->QueryInterface(IID_PPV_ARGS(&fx))), "interfaces");
    IUnknown *u1 = nullptr, *u2 = nullptr;
    apo->QueryInterface(IID_PPV_ARGS(&u1));
    fx->QueryInterface(IID_PPV_ARGS(&u2));
    check(u1 == u2, "one identity");
    u1->Release();
    u2->Release();

    APO_REG_PROPERTIES* reg = nullptr;
    check(SUCCEEDED(apo->GetRegistrationProperties(&reg)) && reg->clsid == CLSID_JamesDspApo, "registration");
    CoTaskMemFree(reg);

    APOInitSystemEffects2 init{};
    init.APOInit = {sizeof init, CLSID_JamesDspApo};
    check(SUCCEEDED(apo->Initialize(sizeof init, (BYTE*)&init)), "initialize");

    MediaType pcm(2, 48000, false), stereo(2, 48000), six(6, 48000);
    IAudioMediaType* answer = nullptr;
    check(apo->IsInputFormatSupported(nullptr, &stereo, &answer) == S_OK && answer == &stereo, "float accepted");
    check(FAILED(apo->IsInputFormatSupported(nullptr, &pcm, &answer)), "integers refused");
    check(apo->IsOutputFormatSupported(&stereo, &six, &answer) == S_FALSE && answer == &stereo, "output follows input");

    for (unsigned channels : {1u, 2u, 6u, 8u})
        for (float rate : {44100.f, 48000.f, 96000.f, 192000.f}) {
            MediaType type(channels, rate);
            const unsigned frames = (unsigned)std::ceil(rate / 100);
            std::vector<float> buffer(frames * channels), other(frames * channels);
            APO_CONNECTION_DESCRIPTOR in{APO_CONNECTION_BUFFER_TYPE_EXTERNAL, (UINT_PTR)buffer.data(), frames, &type, 0},
                out{APO_CONNECTION_BUFFER_TYPE_EXTERNAL, (UINT_PTR)other.data(), frames, &type, 0};
            APO_CONNECTION_DESCRIPTOR *pin = &in, *pout = &out;
            LARGE_INTEGER a, b, q;
            QueryPerformanceFrequency(&q);
            QueryPerformanceCounter(&a);
            HRESULT hr = conf->LockForProcess(1, &pin, 1, &pout);
            QueryPerformanceCounter(&b);
            double peak[2] = {0, 0};
            bool inPlace = channels != 2; // both ways are used by Windows
            for (int block = 0; SUCCEEDED(hr) && block < 60; block++) {
                for (unsigned i = 0; i < frames; i++)
                    for (unsigned c = 0; c < channels; c++)
                        buffer[i * channels + c] = 0.5f * (float)std::sin(6.2831853 * 1000 * (block * frames + i) / rate);
                APO_CONNECTION_PROPERTY pi{(UINT_PTR)buffer.data(), frames, BUFFER_VALID, 0},
                    po{inPlace ? pi.pBuffer : (UINT_PTR)other.data(), 0, BUFFER_INVALID, 0};
                APO_CONNECTION_PROPERTY *ppi = &pi, *ppo = &po;
                rt->APOProcess(1, &ppi, 1, &ppo);
                float* result = (float*)po.pBuffer;
                if (block > 40)
                    for (unsigned i = 0; i < frames; i++) {
                        peak[0] = std::max(peak[0], (double)std::fabs(result[i * channels]));
                        peak[1] = std::max(peak[1], (double)std::fabs(result[i * channels + channels - 1]));
                    }
            }
            char name[100];
            sprintf_s(name, "%u ch %6.0f Hz, -6 dB (lock %.0f ms)", channels, rate, 1000.0 * (b.QuadPart - a.QuadPart) / q.QuadPart);
            check(SUCCEEDED(hr) && std::fabs(peak[0] - 0.2506) < 0.01, name, peak[0]);
            if (channels > 2)
                check(std::fabs(peak[1] - 0.5) < 0.01, "  other channels are left alone", peak[1]);
            check(SUCCEEDED(conf->UnlockForProcess()), "  unlock");
        }

    // Changes of the file while it plays, silence and tails.
    {
        std::vector<float> buffer(960);
        APO_CONNECTION_DESCRIPTOR d{APO_CONNECTION_BUFFER_TYPE_EXTERNAL, (UINT_PTR)buffer.data(), 480, &stereo, 0};
        APO_CONNECTION_DESCRIPTOR* pd = &d;
        check(SUCCEEDED(conf->LockForProcess(1, &pd, 1, &pd)), "lock in place");
        UINT32 lastFlags = 0;
        auto play = [&](int blocks, float level, APO_BUFFER_FLAGS flags) {
            double peak = 0;
            for (int block = 0; block < blocks; block++) {
                for (unsigned i = 0; i < 480; i++)
                    buffer[i * 2] = buffer[i * 2 + 1] = level * (float)std::sin(6.2831853 * 1000 * i / 48000);
                APO_CONNECTION_PROPERTY p{(UINT_PTR)buffer.data(), 480, flags, 0};
                APO_CONNECTION_PROPERTY* pp = &p;
                rt->APOProcess(1, &pp, 1, &pp);
                lastFlags = p.u32BufferFlags;
                peak = 0;
                if (p.u32BufferFlags == BUFFER_VALID)
                    for (float v : buffer)
                        peak = std::max(peak, (double)std::fabs(v));
                Sleep(2);
            }
            return peak;
        };
        check(std::fabs(play(50, 0.5f, BUFFER_VALID) - 0.2506) < 0.01, "settings at the start");
        writeSettings(folder, "powered_on=true\noutput_postgain=-12\nversion=2\n");
        double p = play(150, 0.5f, BUFFER_VALID);
        check(std::fabs(p - 0.1256) < 0.01, "a change of the file is followed", p);
        writeSettings(folder, "powered_on=false\noutput_postgain=-12\nversion=3\n");
        p = play(150, 0.5f, BUFFER_VALID);
        check(std::fabs(p - 0.5) < 0.001, "powered off", p);
        writeSettings(folder, "powered_on=true\nreverb_enable=true\nreverb_preset=0\nliveprog_enable=true\n"
                              "liveprog_file=Liveprog/stereowide.eel\nversion=4\n");
        play(200, 0.5f, BUFFER_VALID);
        p = play(5, 0, BUFFER_SILENT);
        check(p > 1e-4 && lastFlags == BUFFER_VALID, "the echo goes on in silence", p);
        for (int i = 0; i < 40 && lastFlags != BUFFER_SILENT; i++)
            play(100, 0, BUFFER_SILENT);
        check(lastFlags == BUFFER_SILENT, "and it rests afterwards");

        HANDLE m = OpenFileMappingW(FILE_MAP_READ, FALSE, kStatusMapping);
        if (!m)
            m = OpenFileMappingW(FILE_MAP_READ, FALSE, kStatusMapping + 7);
        auto* status = m ? (const ApoStatus*)MapViewOfFile(m, FILE_MAP_READ, 0, 0, sizeof(ApoStatus)) : nullptr;
        check(status && status->magic == kStatusMagic && status->slots[0].running == 1
                  && status->slots[0].settingsVersion == 4 && status->slots[0].sampleRate == 48000, "status is published");
        if (status) {
            std::string text(status->ring, status->ring + std::min((size_t)status->head, sizeof status->ring));
            check(text.find("2|") == 0 && text.find("stereowide.eel") != std::string::npos, "script result is published");
            std::printf("     load %.1f %%, messages: %s", status->slots[0].load * 100, text.c_str());
        }
        check(SUCCEEDED(conf->UnlockForProcess()), "unlock");
        if (status) {
            check(status->slots[0].used == 0, "the slot is released");
            UnmapViewOfFile(status);
        }
        if (m)
            CloseHandle(m);
    }
    fx->Release();
    conf->Release();
    rt->Release();
    check(apo->Release() == 0, "last release");
    check(canUnload() == S_OK, "the DLL can unload");
    FreeLibrary(dll);
    std::filesystem::remove_all(folder);
    std::printf("%s: %d failures\n", failures ? "FAILED" : "PASSED", failures);
    return failures != 0;
}
