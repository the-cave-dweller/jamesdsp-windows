#include "CaptureStream.h"
#include <audioclient.h>
#include <avrt.h>
#include <endpointvolume.h>
#include <ks.h>
#include <ksmedia.h>
#include <algorithm>
#include <cmath>
#include <memory>
#include <vector>

namespace {

struct CoFree {
    void operator()(void* p) const { CoTaskMemFree(p); }
};
using Format = std::unique_ptr<WAVEFORMATEX, CoFree>;

struct Event {
    HANDLE h = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    ~Event() { CloseHandle(h); }
};

struct ProAudio {
    DWORD index = 0;
    HANDLE h = AvSetMmThreadCharacteristicsW(L"Pro Audio", &index);
    ~ProAudio() { if (h) AvRevertMmThreadCharacteristics(h); }
};

double seconds()
{
    static const double period = [] { LARGE_INTEGER f; QueryPerformanceFrequency(&f); return 1.0 / (double)f.QuadPart; }();
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return (double)t.QuadPart * period;
}

// Shared mode always offers float; ask for it if a driver says otherwise.
HRESULT mixFormat(IAudioClient* client, Format& format, DWORD& flags)
{
    WAVEFORMATEX* f = nullptr;
    HRESULT hr = client->GetMixFormat(&f);
    if (FAILED(hr))
        return hr;
    format.reset(f);
    auto* x = (WAVEFORMATEXTENSIBLE*)f;
    bool isFloat = f->wBitsPerSample == 32 && (f->wFormatTag == WAVE_FORMAT_IEEE_FLOAT
        || (f->wFormatTag == WAVE_FORMAT_EXTENSIBLE && x->SubFormat == KSDATAFORMAT_SUBTYPE_IEEE_FLOAT));
    if (!isFloat) {
        f->wFormatTag = WAVE_FORMAT_IEEE_FLOAT;
        f->nChannels = 2;
        f->wBitsPerSample = 32;
        f->nBlockAlign = 8;
        f->nAvgBytesPerSec = f->nSamplesPerSec * 8;
        f->cbSize = 0;
        flags |= AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY;
    }
    return S_OK;
}

// Weights to fold any layout into stereo.
std::vector<float> downmix(const WAVEFORMATEX* f)
{
    const unsigned n = f->nChannels;
    std::vector<float> w(n * 2, 0.0f);
    if (n == 1)
        return {1, 1};
    DWORD mask = f->wFormatTag == WAVE_FORMAT_EXTENSIBLE ? ((const WAVEFORMATEXTENSIBLE*)f)->dwChannelMask : 0;
    if (n == 2 || !mask) {
        w[0] = 1;
        w[3] = 1;
        return w;
    }
    unsigned c = 0;
    for (DWORD bit = 1; bit && c < n; bit <<= 1) {
        if (!(mask & bit))
            continue;
        const DWORD left = SPEAKER_FRONT_LEFT | SPEAKER_BACK_LEFT | SPEAKER_SIDE_LEFT | SPEAKER_FRONT_LEFT_OF_CENTER | SPEAKER_TOP_FRONT_LEFT | SPEAKER_TOP_BACK_LEFT;
        const DWORD right = SPEAKER_FRONT_RIGHT | SPEAKER_BACK_RIGHT | SPEAKER_SIDE_RIGHT | SPEAKER_FRONT_RIGHT_OF_CENTER | SPEAKER_TOP_FRONT_RIGHT | SPEAKER_TOP_BACK_RIGHT;
        const float weight = bit & (SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT) ? 1.0f : 0.7071f;
        if (bit != SPEAKER_LOW_FREQUENCY) {
            if (!(bit & right)) w[c * 2] = weight;
            if (!(bit & left)) w[c * 2 + 1] = weight;
        }
        c++;
    }
    return w; // the limiter of the engine takes care of the rare peaks
}

} // namespace

CaptureStream::CaptureStream(const AudioDevices& devices, std::string libraryRoot, jdsp::Engine::Listener listener)
    : devices_(devices), engine_(std::move(libraryRoot), std::move(listener)),
      stop_(CreateEventW(nullptr, TRUE, FALSE, nullptr)), retry_(CreateEventW(nullptr, FALSE, FALSE, nullptr)),
      sound_(CreateEventW(nullptr, FALSE, FALSE, nullptr))
{
}

CaptureStream::~CaptureStream()
{
    stop();
    CloseHandle(stop_);
    CloseHandle(retry_);
    CloseHandle(sound_);
}

void CaptureStream::start(const Config& config)
{
    if (thread_.joinable() && config == config_)
        return;
    stop();
    config_ = config;
    ResetEvent(stop_);
    stopping_ = false;
    setState(State::Starting);
    thread_ = std::thread([this] { supervise(); });
}

void CaptureStream::stop()
{
    if (thread_.joinable()) {
        stopping_ = true;
        SetEvent(stop_);
        thread_.join();
    }
    setState(State::Stopped);
}

CaptureStream::Status CaptureStream::status()
{
    std::lock_guard<std::mutex> g(statusLock_);
    Status s = status_;
    s.state = state_;
    s.delay = buffer_.delaySeconds();
    s.ppm = buffer_.correctionPpm();
    s.underruns = buffer_.underruns();
    s.overruns = buffer_.overruns();
    s.skipped = engine_.skippedBlocks();
    s.load = load_;
    s.peak = peak_.exchange(0.0f);
    return s;
}

void CaptureStream::supervise()
{
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    while (!stopping_) {
        setState(State::Starting);
        HRESULT hr = run();
        if (stopping_)
            break;
        {
            std::lock_guard<std::mutex> g(statusLock_);
            status_.error = hr;
        }
        setState(State::Failed);
        // Unplugged, format changed, audio service restarted...
        HANDLE h[2] = {stop_, retry_};
        WaitForMultipleObjects(2, h, FALSE, hr == AUDCLNT_E_DEVICE_INVALIDATED ? 300 : 2000);
    }
    CoUninitialize();
}

HRESULT CaptureStream::run()
{
    auto failed = [this](const char* where, HRESULT hr) {
        std::lock_guard<std::mutex> g(statusLock_);
        status_.where = where;
        return hr;
    };
    ComPtr<IMMDevice> source = devices_.open(config_.source), output = devices_.open(config_.output);
    if (!source)
        return failed("source", AUDCLNT_E_DEVICE_INVALIDATED);
    if (!output)
        return failed("output", AUDCLNT_E_DEVICE_INVALIDATED);
    if (config_.source == config_.output)
        return failed("same", E_INVALIDARG); // it would hear itself

    ComPtr<IAudioClient> in, out;
    ComPtr<IAudioCaptureClient> capture;
    ComPtr<IAudioRenderClient> render;
    Format inFormat, outFormat;
    Event inReady, outReady;
    HRESULT hr;

    DWORD flags = AUDCLNT_STREAMFLAGS_LOOPBACK | AUDCLNT_STREAMFLAGS_EVENTCALLBACK;
    if (FAILED(hr = source->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, &in))
        || FAILED(hr = mixFormat(in.Get(), inFormat, flags))
        || FAILED(hr = in->Initialize(AUDCLNT_SHAREMODE_SHARED, flags, 2000000, 0, inFormat.get(), nullptr))
        || FAILED(hr = in->SetEventHandle(inReady.h)) || FAILED(hr = in->GetService(IID_PPV_ARGS(&capture))))
        return failed("source", hr);

    flags = AUDCLNT_STREAMFLAGS_EVENTCALLBACK;
    REFERENCE_TIME period = 100000, minimum = 0;
    UINT32 bufferFrames = 0;
    if (FAILED(hr = output->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, &out))
        || FAILED(hr = mixFormat(out.Get(), outFormat, flags)) || FAILED(hr = out->GetDevicePeriod(&period, &minimum))
        || FAILED(hr = out->Initialize(AUDCLNT_SHAREMODE_SHARED, flags, 0, 0, outFormat.get(), nullptr))
        || FAILED(hr = out->SetEventHandle(outReady.h)) || FAILED(hr = out->GetBufferSize(&bufferFrames))
        || FAILED(hr = out->GetService(IID_PPV_ARGS(&render))))
        return failed("output", hr);

    const double inRate = inFormat->nSamplesPerSec, outRate = outFormat->nSamplesPerSec;
    const unsigned channels = outFormat->nChannels;
    unsigned block = std::max(64u, (unsigned)std::lround(outRate * (double)period / 1e7));
    block = std::min(block, bufferFrames);
    buffer_.prepare(inRate, outRate, 0.010 + block / outRate + 0.002 + config_.extraDelay);
    if (!engine_.configure(outRate, block))
        return failed("output", E_INVALIDARG);
    {
        std::lock_guard<std::mutex> g(statusLock_);
        status_.where.clear();
        status_.error = S_OK;
        status_.sourceRate = (int)inRate;
        status_.sourceChannels = inFormat->nChannels;
        status_.outputRate = (int)outRate;
        status_.outputChannels = (int)channels;
        status_.blockFrames = (int)block;
    }

    captureError_ = S_OK;
    ResetEvent(sound_);
    if (FAILED(hr = in->Start()))
        return failed("source", hr);
    std::thread capturer([&] {
        CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        captureLoop(capture.Get(), inReady.h, inFormat.get());
        CoUninitialize();
    });

    // From here on, this thread plays.
    ProAudio priority;
    std::vector<float> stereo((size_t)block * 2);
    bool playing = false;
    double quietSince = seconds();
    setState(State::Idle);
    hr = S_OK;
    const char* where = "output";
    while (!stopping_ && SUCCEEDED(hr)) {
        if (FAILED(hr = captureError_)) {
            where = "source";
            break;
        }
        if (!playing) {
            // Nothing sounds: let the device sleep until something does.
            HANDLE h[2] = {stop_, sound_};
            DWORD r = WaitForMultipleObjects(2, h, FALSE, 250);
            if (r != WAIT_OBJECT_0 + 1) {
                UINT32 unused; // also notices an unplugged output
                hr = out->GetCurrentPadding(&unused);
                buffer_.drain();
                engine_.recover();
                continue;
            }
            BYTE* data;
            if (FAILED(hr = out->Reset()) || FAILED(hr = render->GetBuffer(bufferFrames, &data))
                || FAILED(hr = render->ReleaseBuffer(bufferFrames, AUDCLNT_BUFFERFLAGS_SILENT)) || FAILED(hr = out->Start()))
                break;
            playing = true;
            quietSince = seconds();
            setState(State::Running);
            continue;
        }
        HANDLE h[2] = {stop_, outReady.h};
        DWORD r = WaitForMultipleObjects(2, h, FALSE, 1000);
        if (r == WAIT_OBJECT_0)
            break;
        if (r == WAIT_TIMEOUT) {
            hr = AUDCLNT_E_DEVICE_INVALIDATED;
            break;
        }
        UINT32 padding = 0;
        if (FAILED(hr = out->GetCurrentPadding(&padding)))
            break;
        for (UINT32 room = bufferFrames - padding; room >= block; room -= block) {
            const double t0 = seconds();
            buffer_.read(stereo.data(), block, t0);
            const float volume = volume_;
            engine_.process(stereo.data(), block);
            float peak = 0;
            BYTE* data;
            if (FAILED(hr = render->GetBuffer(block, &data)))
                break;
            auto* target = (float*)data;
            for (unsigned i = 0; i < block; i++) {
                float l = stereo[i * 2] * volume, r2 = stereo[i * 2 + 1] * volume;
                peak = std::max(peak, std::max(std::fabs(l), std::fabs(r2)));
                if (channels == 1) {
                    target[i] = 0.5f * (l + r2);
                } else {
                    target[i * channels] = l;
                    target[i * channels + 1] = r2;
                    for (unsigned c = 2; c < channels; c++)
                        target[i * channels + c] = 0;
                }
            }
            hr = render->ReleaseBuffer(block, 0);
            const double now = seconds(), load = (now - t0) * outRate / block;
            load_ = load_ + (load - load_) * 0.05;
            if (peak > peak_)
                peak_ = peak;
            if (peak > 1e-6f)
                quietSince = now;
        }
        if (config_.suspend && seconds() - quietSince > 3) {
            out->Stop();
            playing = false;
            ResetEvent(sound_); // it was left set by the sound that just ended
            setState(State::Idle);
        }
    }
    if (FAILED(hr))
        failed(where, hr);
    // The capture thread leaves with the same signal.
    captureError_ = FAILED(hr) ? hr : E_ABORT;
    capturer.join();
    in->Stop();
    out->Stop();
    return hr;
}

void CaptureStream::captureLoop(IAudioCaptureClient* capture, HANDLE ready, const WAVEFORMATEX* format)
{
    ProAudio priority;
    // Most outputs turn the volume down in software and the recording already
    // has it. With a hardware volume it does not, and it is applied here so
    // that the volume keys keep working.
    ComPtr<IAudioEndpointVolume> knob;
    DWORD hardware = 0;
    if (ComPtr<IMMDevice> source = devices_.open(config_.source))
        source->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_ALL, nullptr, &knob);
    if (knob && (FAILED(knob->QueryHardwareSupport(&hardware)) || !(hardware & ENDPOINT_HARDWARE_SUPPORT_VOLUME)))
        knob.Reset();
    volume_ = 1.0f;
    double nextVolume = 0;
    const unsigned channels = format->nChannels;
    const double rate = format->nSamplesPerSec;
    const std::vector<float> weights = downmix(format);
    std::vector<float> stereo;
    bool wasQuiet = true;
    while (!stopping_ && SUCCEEDED(captureError_)) {
        // With nothing playing there are no packets and no events.
        WaitForSingleObject(ready, 50);
        if (knob && seconds() > nextVolume) {
            float db = 0;
            BOOL mute = FALSE;
            if (SUCCEEDED(knob->GetMasterVolumeLevel(&db)) && SUCCEEDED(knob->GetMute(&mute)))
                volume_ = mute ? 0.0f : std::pow(10.0f, std::min(db, 0.0f) / 20);
            nextVolume = seconds() + 0.05;
        }
        for (;;) {
            BYTE* data = nullptr;
            UINT32 frames = 0;
            DWORD flags = 0;
            UINT64 position = 0, time = 0;
            HRESULT hr = capture->GetBuffer(&data, &frames, &flags, &position, &time);
            if (hr == AUDCLNT_S_BUFFER_EMPTY)
                break;
            if (FAILED(hr)) {
                HRESULT none = S_OK;
                captureError_.compare_exchange_strong(none, hr);
                return;
            }
            stereo.assign((size_t)frames * 2, 0.0f);
            bool quiet = true;
            if (!(flags & AUDCLNT_BUFFERFLAGS_SILENT)) {
                auto* x = (const float*)data;
                for (UINT32 i = 0; i < frames; i++) {
                    float l = 0, r = 0;
                    for (unsigned c = 0; c < channels; c++) {
                        l += x[i * channels + c] * weights[c * 2];
                        r += x[i * channels + c] * weights[c * 2 + 1];
                    }
                    stereo[i * 2] = l;
                    stereo[i * 2 + 1] = r;
                    quiet = quiet && l == 0 && r == 0;
                }
            }
            capture->ReleaseBuffer(frames);
            const double now = seconds();
            double end = now;
            if (!(flags & AUDCLNT_BUFFERFLAGS_TIMESTAMP_ERROR) && time)
                end = std::min(now, (double)time * 1e-7 + frames / rate);
            buffer_.write(stereo.data(), frames, end);
            if (!quiet || !wasQuiet)
                SetEvent(sound_);
            wasQuiet = quiet;
        }
    }
}
