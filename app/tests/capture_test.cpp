// End to end test of capture mode with real Windows devices, silent if both
// are virtual. A tone is played on the first one and recorded from the second.
// usage: capture_test SOURCE_NAME OUTPUT_NAME [assets]     (part of the name)
//        capture_test list
//        capture_test listen OUTPUT_NAME SECONDS   what an output is playing
#include "CaptureStream.h"
#include <audioclient.h>
#include <endpointvolume.h>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <thread>
#include <vector>

static int failures = 0;
static void check(bool ok, const char* what, double got)
{
    std::printf("%s %-52s %g\n", ok ? "ok  " : "FAIL", what, got);
    std::fflush(stdout);
    failures += !ok;
}

// Plays a tone until told to stop.
static void playTone(ComPtr<IMMDevice> device, std::atomic<bool>& stop, std::atomic<float>& level)
{
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    ComPtr<IAudioClient> client;
    ComPtr<IAudioRenderClient> render;
    WAVEFORMATEX* f = nullptr;
    UINT32 size = 0;
    device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, &client);
    client->GetMixFormat(&f);
    client->Initialize(AUDCLNT_SHAREMODE_SHARED, 0, 1000000, 0, f, nullptr);
    client->GetBufferSize(&size);
    client->GetService(IID_PPV_ARGS(&render));
    client->Start();
    uint64_t t = 0;
    while (!stop) {
        UINT32 padding = 0;
        client->GetCurrentPadding(&padding);
        UINT32 n = size - padding;
        BYTE* data;
        if (n && SUCCEEDED(render->GetBuffer(n, &data))) {
            for (UINT32 i = 0; i < n; i++, t++)
                for (int c = 0; c < f->nChannels; c++)
                    ((float*)data)[i * f->nChannels + c] = level * (float)std::sin(6.283185307 * 1000 * (double)t / f->nSamplesPerSec);
            render->ReleaseBuffer(n, 0);
        }
        Sleep(10);
    }
    client->Stop();
    CoTaskMemFree(f);
}

struct Heard { double peak, tone, gaps; };

// Records a device and measures the tone in it.
static Heard listen(ComPtr<IMMDevice> device, double seconds)
{
    ComPtr<IAudioClient> client;
    ComPtr<IAudioCaptureClient> capture;
    WAVEFORMATEX* f = nullptr;
    device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, &client);
    client->GetMixFormat(&f);
    client->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_LOOPBACK, 2000000, 0, f, nullptr);
    client->GetService(IID_PPV_ARGS(&capture));
    client->Start();
    std::vector<float> all;
    ULONGLONG end = GetTickCount64() + (ULONGLONG)(seconds * 1000);
    while (GetTickCount64() < end) {
        BYTE* data;
        UINT32 n;
        DWORD flags;
        while (capture->GetBuffer(&data, &n, &flags, nullptr, nullptr) == S_OK) {
            for (UINT32 i = 0; i < n; i++)
                all.push_back(flags & AUDCLNT_BUFFERFLAGS_SILENT ? 0 : ((float*)data)[i * f->nChannels]);
            capture->ReleaseBuffer(n);
        }
        Sleep(5);
    }
    client->Stop();
    Heard h{0, 0, 0};
    const double w = 6.283185307 * 1000 / f->nSamplesPerSec;
    double re = 0, im = 0;
    const size_t window = f->nSamplesPerSec / 100;
    for (size_t i = 0; i < all.size(); i++) {
        h.peak = std::max(h.peak, (double)std::fabs(all[i]));
        re += all[i] * std::cos(w * i);
        im += all[i] * std::sin(w * i);
    }
    h.tone = all.empty() ? 0 : 2 * std::sqrt(re * re + im * im) / all.size();
    // Blocks of 10 ms whose level is not the one of the whole.
    for (size_t i = 0; i + window <= all.size(); i += window) {
        double e = 0;
        for (size_t k = 0; k < window; k++)
            e += all[i + k] * all[i + k];
        if (std::fabs(std::sqrt(2 * e / window) - h.peak) > 0.05 * h.peak)
            h.gaps++;
    }
    CoTaskMemFree(f);
    return h;
}

int wmain(int argc, wchar_t** argv)
{
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    AudioDevices devices([] {});
    std::wstring source, output;
    for (auto& d : devices.outputs()) {
        std::printf("%s%s | %s | %d ch %d Hz%s\n", d.isDefault ? "* " : "  ", toUtf8(d.name).c_str(), toUtf8(d.id).c_str(),
                    d.channels, d.sampleRate, d.isVirtual ? " | virtual" : "");
        if (argc > 2 && d.name.find(argv[1]) != std::wstring::npos)
            source = d.id;
        if (argc > 2 && d.name.find(argv[2]) != std::wstring::npos)
            output = d.id;
    }
    if (argc < 3)
        return 0;
    if (!wcscmp(argv[1], L"listen") && !output.empty() && argc > 3) {
        Heard h = listen(devices.open(output), _wtof(argv[3]));
        std::printf("peak %.5f, blocks that differ %.0f\n", h.peak, h.gaps);
        return 0;
    }
    if (source.empty() || output.empty())
        return 2;
    std::wstring before = devices.defaultOutput();

    CaptureStream stream(devices, argc > 3 ? toUtf8(argv[3]) : "assets", {});
    jdsp::Settings s;
    s.set("output_postgain", "-6");
    stream.apply(s);
    stream.start({source, output, 0.02});
    Sleep(1500);
    check(stream.status().state == CaptureStream::State::Idle, "waits while nothing plays", (int)stream.status().state);

    std::atomic<bool> stop{false};
    std::atomic<float> level{0.25f};
    std::thread tone([&] { playTone(devices.open(source), stop, level); });
    Sleep(1500);
    auto st = stream.status();
    check(st.state == CaptureStream::State::Running, "runs when something plays", (int)st.state);
    std::printf("     source %d Hz %d ch, output %d Hz %d ch, block %d\n", st.sourceRate, st.sourceChannels, st.outputRate,
                st.outputChannels, st.blockFrames);
    unsigned underruns = st.underruns;
    Heard in = listen(devices.open(source), 1), out = listen(devices.open(output), 8);
    st = stream.status();
    check(in.peak > 0.05, "the tone is in the source", in.peak);
    double gain = 20 * std::log10(out.peak / in.peak);
    check(std::fabs(gain + 6) < 0.3, "it comes out 6 dB lower", gain);
    check(out.gaps == 0, "8 s without a gap, blocks that differ", out.gaps);
    check(st.underruns == underruns && st.skipped == 0, "nothing ran out", st.underruns);
    std::printf("     held %.1f ms, correction %.1f ppm, load %.2f %%\n", st.delay * 1000, st.ppm, st.load * 100);

    s.set("output_postgain", "0");
    s.set("powered_on", "false");
    stream.apply(s);
    Sleep(300);
    out = listen(devices.open(output), 1);
    check(std::fabs(20 * std::log10(out.peak / in.peak)) < 0.3, "powered off, same level", 20 * std::log10(out.peak / in.peak));

    // Does the volume of the source reach the recording?
    ComPtr<IAudioEndpointVolume> volume;
    float old = 0;
    if (SUCCEEDED(devices.open(source)->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_ALL, nullptr, &volume))) {
        volume->GetMasterVolumeLevelScalar(&old);
        volume->SetMasterVolumeLevelScalar(0.3f, nullptr);
        Sleep(400);
        float db = 0;
        volume->GetMasterVolumeLevel(&db);
        Heard quiet = listen(devices.open(source), 0.7);
        volume->SetMasterVolumeLevelScalar(old, nullptr);
        std::printf("     volume of the source at %.1f dB changes the recording by %.1f dB\n", db, 20 * std::log10(quiet.peak / in.peak));
    }

    stop = true;
    tone.join();
    Sleep(4500);
    check(stream.status().state == CaptureStream::State::Idle, "rests when the sound ends", (int)stream.status().state);
    stop = false;
    tone = std::thread([&] { playTone(devices.open(source), stop, level); });
    Sleep(700);
    out = listen(devices.open(output), 1);
    check(std::fabs(20 * std::log10(out.peak / in.peak)) < 0.3 && out.gaps == 0, "and it plays again", 20 * std::log10(out.peak / in.peak));
    stop = true;
    tone.join();
    stream.start({source, source, 0.02});
    Sleep(300);
    check(stream.status().where == "same", "refuses to hear itself", 1);
    stream.stop();
    check(devices.defaultOutput() == before, "the default output is the same", 1);
    std::printf("%s: %d failures\n", failures ? "FAILED" : "PASSED", failures);
    return failures != 0;
}
