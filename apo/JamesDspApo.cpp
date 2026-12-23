// Audio Processing Object: runs the engine inside the Windows audio engine, on
// everything an output plays. Only float formats with equal input and output
// are accepted, which is what the audio engine uses between effects.
#include "ChannelMap.h"
#include "Shared.h"
#include <audioenginebaseapo.h>
#include <audiomediatype.h>
#include <mmdeviceapi.h>
#include <propsys.h>
#include <sddl.h>
#include <atomic>
#include <memory>
#include <new>
#include <string>
#include <thread>

using jdsp::Engine;
using jdsp::Event;
using jdsp::EventKind;
using jdsp::Settings;

static std::atomic<long> liveObjects{0};

// PKEY_AudioEndpoint_GUID; the headers only declare it.
static const PROPERTYKEY keyEndpointGuid =
    {{0x1da5d803, 0xd492, 0x4edd, {0x8c, 0x23, 0xe0, 0xc0, 0xff, 0xee, 0x7f, 0x0e}}, 4};

// ---------------------------------------------------------------- status

class Status {
public:
    Status()
    {
        // The app of the signed-in user reads it; only the services write.
        PSECURITY_DESCRIPTOR sd = nullptr;
        ConvertStringSecurityDescriptorToSecurityDescriptorW(
            L"D:(A;;GA;;;SY)(A;;GA;;;LS)(A;;GA;;;OW)(A;;GR;;;AU)", SDDL_REVISION_1, &sd, nullptr);
        SECURITY_ATTRIBUTES sa{sizeof sa, sd, FALSE};
        mapping_ = CreateFileMappingW(INVALID_HANDLE_VALUE, &sa, PAGE_READWRITE, 0, sizeof(ApoStatus), kStatusMapping);
        if (!mapping_) // tests, without the right to create global objects
            mapping_ = CreateFileMappingW(INVALID_HANDLE_VALUE, &sa, PAGE_READWRITE, 0, sizeof(ApoStatus),
                                          kStatusMapping + 7);
        LocalFree(sd);
        if (mapping_)
            data_ = (ApoStatus*)MapViewOfFile(mapping_, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(ApoStatus));
        if (!data_)
            return;
        data_->slotCount = 16;
        InterlockedExchange(&data_->magic, kStatusMagic);
        const LONG me = (LONG)GetCurrentProcessId() + 1;
        const LONGLONG now = (LONGLONG)GetTickCount64();
        for (auto& s : data_->slots) {
            LONG owner = s.used;
            bool stale = owner != 0 && now - s.heartbeat > 10000;
            if ((owner == 0 || stale) && InterlockedCompareExchange(&s.used, me, owner) == owner) {
                slot = &s;
                slot->running = 0;
                slot->heartbeat = now;
                slot->endpoint[0] = 0;
                break;
            }
        }
    }
    ~Status()
    {
        if (slot) {
            slot->running = 0;
            InterlockedExchange(&slot->used, 0);
        }
        if (data_)
            UnmapViewOfFile(data_);
        if (mapping_)
            CloseHandle(mapping_);
    }
    void message(const Event& e)
    {
        if (!data_)
            return;
        std::string text = std::to_string((int)e.kind) + "|" + std::to_string(e.code) + "|" + std::to_string(e.value)
                         + "|" + clean(e.file) + "|" + clean(e.text) + "\n";
        if (text.size() > 2048)
            text = text.substr(0, 2047) + "\n";
        LONG at = InterlockedExchangeAdd(&data_->head, (LONG)text.size());
        for (size_t i = 0; i < text.size(); i++)
            data_->ring[((ULONG)at + i) % sizeof data_->ring] = text[i];
    }
    ApoSlot* slot = nullptr;

private:
    static std::string clean(std::string s)
    {
        for (char& c : s)
            if (c == '\n' || c == '\r' || c == '|')
                c = c == '|' ? '/' : '\x01'; // the app turns it back into a line
        return s;
    }
    HANDLE mapping_ = nullptr;
    ApoStatus* data_ = nullptr;
};

// ---------------------------------------------------------------- effect

class JamesDspApo;

struct NonDelegatingUnknown {
    virtual HRESULT STDMETHODCALLTYPE innerQueryInterface(REFIID, void**) = 0;
    virtual ULONG STDMETHODCALLTYPE innerAddRef() = 0;
    virtual ULONG STDMETHODCALLTYPE innerRelease() = 0;
};

class JamesDspApo final : public NonDelegatingUnknown,
                          public IAudioProcessingObject,
                          public IAudioProcessingObjectRT,
                          public IAudioProcessingObjectConfiguration,
                          public IAudioSystemEffects {
public:
    explicit JamesDspApo(IUnknown* outer) : outer_(outer ? outer : reinterpret_cast<IUnknown*>(static_cast<NonDelegatingUnknown*>(this)))
    {
        liveObjects++;
    }

    // Inner unknown, for the object that aggregates this one.
    HRESULT STDMETHODCALLTYPE innerQueryInterface(REFIID iid, void** out) override
    {
        if (!out)
            return E_POINTER;
        *out = nullptr;
        if (iid == __uuidof(IUnknown))
            *out = static_cast<NonDelegatingUnknown*>(this);
        else if (iid == __uuidof(IAudioProcessingObject))
            *out = static_cast<IAudioProcessingObject*>(this);
        else if (iid == __uuidof(IAudioProcessingObjectRT))
            *out = static_cast<IAudioProcessingObjectRT*>(this);
        else if (iid == __uuidof(IAudioProcessingObjectConfiguration))
            *out = static_cast<IAudioProcessingObjectConfiguration*>(this);
        else if (iid == __uuidof(IAudioSystemEffects))
            *out = static_cast<IAudioSystemEffects*>(this);
        else
            return E_NOINTERFACE;
        reinterpret_cast<IUnknown*>(*out)->AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE innerAddRef() override { return (ULONG)++references_; }
    ULONG STDMETHODCALLTYPE innerRelease() override
    {
        long n = --references_;
        if (n == 0)
            delete this;
        return (ULONG)n;
    }

    // Outer unknown.
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** out) override { return outer_->QueryInterface(iid, out); }
    ULONG STDMETHODCALLTYPE AddRef() override { return outer_->AddRef(); }
    ULONG STDMETHODCALLTYPE Release() override { return outer_->Release(); }

    // IAudioProcessingObject
    HRESULT STDMETHODCALLTYPE Reset() override { return S_OK; }
    HRESULT STDMETHODCALLTYPE GetLatency(HNSTIME* time) override
    {
        if (!time)
            return E_POINTER;
        *time = 0;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetRegistrationProperties(APO_REG_PROPERTIES** out) override
    {
        if (!out)
            return E_POINTER;
        auto* p = (APO_REG_PROPERTIES*)CoTaskMemAlloc(sizeof(APO_REG_PROPERTIES));
        if (!p)
            return E_OUTOFMEMORY;
        describe(*p);
        *out = p;
        return S_OK;
    }
    static void describe(APO_REG_PROPERTIES& p)
    {
        ZeroMemory(&p, sizeof p);
        p.clsid = CLSID_JamesDspApo;
        p.Flags = (APO_FLAG)(APO_FLAG_INPLACE | APO_FLAG_DEFAULT);
        wcscpy_s(p.szFriendlyName, L"JamesDSP");
        wcscpy_s(p.szCopyrightInfo, L"GPL-3.0");
        p.u32MajorVersion = 1;
        p.u32MinInputConnections = p.u32MaxInputConnections = 1;
        p.u32MinOutputConnections = p.u32MaxOutputConnections = 1;
        p.u32MaxInstances = 0xffffffff;
        p.u32NumAPOInterfaces = 1;
        p.iidAPOInterfaceList[0] = __uuidof(IAudioSystemEffects);
    }
    HRESULT STDMETHODCALLTYPE Initialize(UINT32 size, BYTE* data) override
    {
        if (initialized_)
            return APOERR_ALREADY_INITIALIZED;
        if (!data != (size == 0))
            return E_INVALIDARG;
        if (data && size >= sizeof(APOInitBaseStruct)) {
            auto* base = (APOInitBaseStruct*)data;
            if (base->clsid != CLSID_JamesDspApo)
                return APOERR_INVALID_APO_CLSID;
            if (size == sizeof(APOInitSystemEffects2) && base->cbSize == size) {
                auto* init = (APOInitSystemEffects2*)data;
                discovery_ = init->InitializeForDiscoveryOnly != FALSE;
                endpoint_ = endpointGuid(init->pAPOEndpointProperties);
            } else if (size == sizeof(APOInitSystemEffects) && base->cbSize == size) {
                endpoint_ = endpointGuid(((APOInitSystemEffects*)data)->pAPOEndpointProperties);
            }
        }
        initialized_ = true;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE IsInputFormatSupported(IAudioMediaType* opposite, IAudioMediaType* requested,
                                                     IAudioMediaType** supported) override
    {
        return checkFormat(opposite, requested, supported);
    }
    HRESULT STDMETHODCALLTYPE IsOutputFormatSupported(IAudioMediaType* opposite, IAudioMediaType* requested,
                                                      IAudioMediaType** supported) override
    {
        return checkFormat(opposite, requested, supported);
    }
    HRESULT STDMETHODCALLTYPE GetInputChannelCount(UINT32* count) override
    {
        if (!count)
            return E_POINTER;
        if (!locked_)
            return APOERR_ALREADY_UNLOCKED;
        *count = channels_;
        return S_OK;
    }

    // IAudioProcessingObjectConfiguration
    HRESULT STDMETHODCALLTYPE LockForProcess(UINT32 inputs, APO_CONNECTION_DESCRIPTOR** in, UINT32 outputs,
                                             APO_CONNECTION_DESCRIPTOR** out) override
    {
        if (!initialized_)
            return APOERR_NOT_INITIALIZED;
        if (locked_)
            return APOERR_APO_LOCKED;
        if (inputs != 1 || outputs != 1 || !in || !out || !in[0] || !out[0])
            return APOERR_NUM_CONNECTIONS_INVALID;
        UNCOMPRESSEDAUDIOFORMAT a{}, b{};
        if (!in[0]->pFormat || !out[0]->pFormat || FAILED(in[0]->pFormat->GetUncompressedAudioFormat(&a))
            || FAILED(out[0]->pFormat->GetUncompressedAudioFormat(&b)) || !isFloat(a) || !same(a, b))
            return APOERR_INVALID_CONNECTION_FORMAT;
        if (out[0]->u32MaxFrameCount < in[0]->u32MaxFrameCount)
            return APOERR_INVALID_OUTPUT_MAXFRAMECOUNT;
        channels_ = a.dwSamplesPerFrame;
        rate_ = a.fFramesPerSecond;
        maxFrames_ = in[0]->u32MaxFrameCount;
        try {
            start();
        } catch (...) {
            // Nothing of ours may stop the sound of the computer: without an
            // engine APOProcess() copies.
            stop();
        }
        locked_ = true;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE UnlockForProcess() override
    {
        if (!locked_)
            return APOERR_ALREADY_UNLOCKED;
        locked_ = false;
        stop();
        return S_OK;
    }

    // IAudioProcessingObjectRT
    void STDMETHODCALLTYPE APOProcess(UINT32 inputs, APO_CONNECTION_PROPERTY** in, UINT32 outputs,
                                      APO_CONNECTION_PROPERTY** out) override
    {
        if (inputs < 1 || outputs < 1)
            return;
        const APO_BUFFER_FLAGS flags = in[0]->u32BufferFlags;
        const UINT32 frames = in[0]->u32ValidFrameCount;
        out[0]->u32ValidFrameCount = frames;
        out[0]->u32BufferFlags = flags;
        if (flags == BUFFER_INVALID || frames == 0)
            return;
        float* source = (float*)in[0]->pBuffer;
        float* target = (float*)out[0]->pBuffer;
        const size_t samples = (size_t)frames * channels_;
        Engine* engine = engine_.get();
        if (!engine || frames > maxFrames_) {
            if (flags == BUFFER_VALID && source != target)
                memcpy(target, source, samples * sizeof(float));
            return;
        }
        if (flags == BUFFER_SILENT) {
            // Echoes keep sounding after the music; rest once they fade.
            if (quietFrames_ > rate_ * 0.5)
                return;
            memset(source, 0, samples * sizeof(float));
        }

        LARGE_INTEGER t0, t1;
        QueryPerformanceCounter(&t0);
        map_.process(*engine, source, target, frames, channels_);
        QueryPerformanceCounter(&t1);

        float peak = 0.0f;
        for (size_t i = 0; i < samples; i++) {
            float v = target[i] < 0 ? -target[i] : target[i];
            peak = v > peak ? v : peak;
        }
        quietFrames_ = peak < 1e-6f ? quietFrames_ + frames : 0;
        out[0]->u32BufferFlags = flags == BUFFER_SILENT && peak < 1e-6f ? BUFFER_SILENT : BUFFER_VALID;
        float load = (float)((double)(t1.QuadPart - t0.QuadPart) / ticksPerSecond_ * rate_ / frames);
        float smooth = load_.load(std::memory_order_relaxed);
        load_.store(smooth + (load - smooth) * 0.05f, std::memory_order_relaxed);
        if (peak > peak_.load(std::memory_order_relaxed))
            peak_.store(peak, std::memory_order_relaxed);
    }
    UINT32 STDMETHODCALLTYPE CalcInputFrames(UINT32 frames) override { return frames; }
    UINT32 STDMETHODCALLTYPE CalcOutputFrames(UINT32 frames) override { return frames; }

private:
    ~JamesDspApo()
    {
        stop();
        liveObjects--;
    }

    static bool isFloat(const UNCOMPRESSEDAUDIOFORMAT& f)
    {
        return f.guidFormatType == KSDATAFORMAT_SUBTYPE_IEEE_FLOAT && f.dwBytesPerSampleContainer == 4
            && f.dwSamplesPerFrame >= 1 && f.dwSamplesPerFrame <= 32 && f.fFramesPerSecond >= 8000
            && f.fFramesPerSecond <= 768000;
    }
    static bool same(const UNCOMPRESSEDAUDIOFORMAT& a, const UNCOMPRESSEDAUDIOFORMAT& b)
    {
        return a.guidFormatType == b.guidFormatType && a.dwSamplesPerFrame == b.dwSamplesPerFrame
            && a.dwBytesPerSampleContainer == b.dwBytesPerSampleContainer && a.fFramesPerSecond == b.fFramesPerSecond;
    }
    static HRESULT checkFormat(IAudioMediaType* opposite, IAudioMediaType* requested, IAudioMediaType** supported)
    {
        if (!requested || !supported)
            return E_POINTER;
        *supported = nullptr;
        UNCOMPRESSEDAUDIOFORMAT r{}, o{};
        if (FAILED(requested->GetUncompressedAudioFormat(&r)))
            return APOERR_FORMAT_NOT_SUPPORTED;
        IAudioMediaType* answer = requested;
        if (opposite) {
            if (FAILED(opposite->GetUncompressedAudioFormat(&o)) || !isFloat(o))
                return APOERR_FORMAT_NOT_SUPPORTED;
            if (!same(r, o))
                answer = opposite;
        } else if (!isFloat(r)) {
            return APOERR_FORMAT_NOT_SUPPORTED;
        }
        answer->AddRef();
        *supported = answer;
        return answer == requested ? S_OK : S_FALSE;
    }
    static std::wstring endpointGuid(IPropertyStore* store)
    {
        std::wstring text;
        PROPVARIANT v;
        PropVariantInit(&v);
        if (store && SUCCEEDED(store->GetValue(keyEndpointGuid, &v)) && v.vt == VT_LPWSTR && v.pwszVal)
            text = v.pwszVal;
        PropVariantClear(&v);
        return text;
    }

    void start()
    {
        if (discovery_)
            return;
        // Any user can write the settings and scripts that run here as a service.
        jdsp::confineToLibrary();
        LARGE_INTEGER f;
        QueryPerformanceFrequency(&f);
        ticksPerSecond_ = (double)f.QuadPart;
        quietFrames_ = 0;
        load_ = 0;
        status_ = std::make_unique<Status>();
        if (status_->slot) {
            wcsncpy_s(status_->slot->endpoint, endpoint_.c_str(), _TRUNCATE);
            status_->slot->sampleRate = (LONG)rate_;
            status_->slot->channels = (LONG)channels_;
            status_->slot->blockFrames = (LONG)maxFrames_;
        }
        folder_ = dataFolder();
        auto engine = std::make_unique<Engine>(toUtf8(folder_), [s = status_.get()](const Event& e) {
            if (e.kind != EventKind::Log)
                s->message(e);
        });
        map_.prepare(maxFrames_);
        loadSettings(*engine);
        if (!engine->configure(rate_, maxFrames_))
            return;
        engine_ = std::move(engine);
        if (status_->slot)
            status_->slot->running = 1;
        stopEvent_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        control_ = std::thread([this] { control(); });
    }

    void stop()
    {
        if (control_.joinable()) {
            SetEvent(stopEvent_);
            control_.join();
        }
        if (stopEvent_)
            CloseHandle(stopEvent_);
        stopEvent_ = nullptr;
        engine_.reset();
        status_.reset();
    }

    void loadSettings(Engine& engine)
    {
        std::string text;
        if (!readFile(folder_ + L"\\" + kSettingsFile, text))
            return;
        Settings s = Settings::parse(text);
        engine.apply(s);
        if (status_->slot)
            status_->slot->settingsVersion = s.integer("version", 0);
    }

    // Follows the settings file and reports how it goes.
    void control()
    {
        HANDLE watch = INVALID_HANDLE_VALUE;
        for (;;) {
            if (watch == INVALID_HANDLE_VALUE) {
                watch = FindFirstChangeNotificationW(folder_.c_str(), TRUE,
                    FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_LAST_WRITE | FILE_NOTIFY_CHANGE_SIZE);
            }
            HANDLE handles[2] = {stopEvent_, watch};
            DWORD r = WaitForMultipleObjects(watch == INVALID_HANDLE_VALUE ? 1 : 2, handles, FALSE, 200);
            if (r == WAIT_OBJECT_0)
                break;
            try {
                if (r == WAIT_OBJECT_0 + 1) {
                    loadSettings(*engine_);
                    if (!FindNextChangeNotification(watch)) {
                        FindCloseChangeNotification(watch);
                        watch = INVALID_HANDLE_VALUE;
                    }
                } else if (r == WAIT_FAILED) {
                    watch = INVALID_HANDLE_VALUE;
                }
                engine_->recover();
            } catch (...) {
                // Out of memory or a bad file: keep the previous settings.
            }
            if (ApoSlot* s = status_->slot) {
                s->peak = peak_.exchange(0.0f);
                s->load = load_;
                s->skippedBlocks = (LONG)engine_->skippedBlocks();
                InterlockedExchange64(&s->heartbeat, (LONGLONG)GetTickCount64());
            }
        }
        if (watch != INVALID_HANDLE_VALUE)
            FindCloseChangeNotification(watch);
    }

    IUnknown* outer_;
    std::atomic<long> references_{1};
    bool initialized_ = false, locked_ = false, discovery_ = false;
    std::wstring endpoint_, folder_;
    unsigned channels_ = 0, maxFrames_ = 0;
    double rate_ = 0, quietFrames_ = 0, ticksPerSecond_ = 1;
    std::unique_ptr<Status> status_; // outlives the engine, which reports to it
    std::unique_ptr<Engine> engine_;
    jdsp::ChannelMap map_;
    std::thread control_;
    HANDLE stopEvent_ = nullptr;
    std::atomic<float> peak_{0.0f}, load_{0.0f};
};

// ---------------------------------------------------------------- COM server

class Factory final : public IClassFactory {
public:
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** out) override
    {
        if (!out)
            return E_POINTER;
        *out = iid == __uuidof(IUnknown) || iid == __uuidof(IClassFactory) ? this : nullptr;
        return *out ? S_OK : E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return 2; }  // static object
    ULONG STDMETHODCALLTYPE Release() override { return 1; }
    HRESULT STDMETHODCALLTYPE CreateInstance(IUnknown* outer, REFIID iid, void** out) override
    {
        if (!out)
            return E_POINTER;
        *out = nullptr;
        if (outer && iid != __uuidof(IUnknown))
            return CLASS_E_NOAGGREGATION;
        auto* object = new (std::nothrow) JamesDspApo(outer);
        if (!object)
            return E_OUTOFMEMORY;
        HRESULT hr = object->innerQueryInterface(iid, out);
        object->innerRelease();
        return hr;
    }
    HRESULT STDMETHODCALLTYPE LockServer(BOOL lock) override
    {
        liveObjects += lock ? 1 : -1;
        return S_OK;
    }
};

static Factory factory;

STDAPI DllGetClassObject(REFCLSID clsid, REFIID iid, void** out)
{
    if (clsid != CLSID_JamesDspApo)
        return CLASS_E_CLASSNOTAVAILABLE;
    return factory.QueryInterface(iid, out);
}

STDAPI DllCanUnloadNow() { return liveObjects == 0 ? S_OK : S_FALSE; }

BOOL WINAPI DllMain(HINSTANCE module, DWORD reason, void*)
{
    if (reason == DLL_PROCESS_ATTACH)
        DisableThreadLibraryCalls(module);
    return TRUE;
}
