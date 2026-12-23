#include "AudioDevices.h"
#include "PolicyConfig.h"
#include <audioclient.h>
#include <algorithm>
#include <cwctype>

// Defined here because the headers only declare them.
static const PROPERTYKEY keyFriendlyName = {{0xa45c254e, 0xdf1c, 0x4efd, {0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0}}, 14};
static const PROPERTYKEY keyAdapterName = {{0x026e516e, 0xb814, 0x414b, {0x83, 0xcd, 0x85, 0x6d, 0x6f, 0xef, 0x48, 0x22}}, 2};
static const PROPERTYKEY keyFormFactor = {{0x1da5d803, 0xd492, 0x4edd, {0x8c, 0x23, 0xe0, 0xc0, 0xff, 0xee, 0x7f, 0x0e}}, 0};
static const PROPERTYKEY keyDeviceFormat = {{0xf19f064d, 0x082c, 0x4e27, {0xbc, 0x73, 0x68, 0x82, 0xa1, 0xbb, 0x8e, 0x4c}}, 0};

std::wstring endpointGuid(const std::wstring& id)
{
    size_t dot = id.rfind(L'.');
    return dot == std::wstring::npos ? id : id.substr(dot + 1);
}

AudioDevices::AudioDevices(std::function<void()> changed) : changed_(std::move(changed))
{
    if (SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&enumerator_))))
        enumerator_->RegisterEndpointNotificationCallback(this);
}

AudioDevices::~AudioDevices()
{
    if (enumerator_)
        enumerator_->UnregisterEndpointNotificationCallback(this);
}

HRESULT AudioDevices::QueryInterface(REFIID iid, void** out)
{
    if (!out)
        return E_POINTER;
    *out = iid == __uuidof(IUnknown) || iid == __uuidof(IMMNotificationClient) ? this : nullptr;
    return *out ? S_OK : E_NOINTERFACE;
}

static std::wstring textProperty(IPropertyStore* store, const PROPERTYKEY& key)
{
    PROPVARIANT v;
    PropVariantInit(&v);
    std::wstring text;
    if (SUCCEEDED(store->GetValue(key, &v)) && v.vt == VT_LPWSTR && v.pwszVal)
        text = v.pwszVal;
    PropVariantClear(&v);
    return text;
}

std::wstring AudioDevices::defaultOutput() const
{
    ComPtr<IMMDevice> device;
    PWSTR id = nullptr;
    std::wstring text;
    if (enumerator_ && SUCCEEDED(enumerator_->GetDefaultAudioEndpoint(eRender, eMultimedia, &device))
        && SUCCEEDED(device->GetId(&id)))
        text = id;
    CoTaskMemFree(id);
    return text;
}

ComPtr<IMMDevice> AudioDevices::open(const std::wstring& id) const
{
    ComPtr<IMMDevice> device;
    if (!enumerator_)
        return device;
    if (id.empty())
        enumerator_->GetDefaultAudioEndpoint(eRender, eMultimedia, &device);
    else
        enumerator_->GetDevice(id.c_str(), &device);
    DWORD state = 0;
    if (device && (FAILED(device->GetState(&state)) || state != DEVICE_STATE_ACTIVE))
        device.Reset();
    return device;
}

std::vector<OutputDevice> AudioDevices::outputs() const
{
    std::vector<OutputDevice> list;
    ComPtr<IMMDeviceCollection> all;
    UINT count = 0;
    if (!enumerator_ || FAILED(enumerator_->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, &all)) || FAILED(all->GetCount(&count)))
        return list;
    const std::wstring preferred = defaultOutput();
    for (UINT i = 0; i < count; i++) {
        ComPtr<IMMDevice> device;
        ComPtr<IPropertyStore> store;
        PWSTR id = nullptr;
        if (FAILED(all->Item(i, &device)) || FAILED(device->GetId(&id)))
            continue;
        OutputDevice d;
        d.id = id;
        CoTaskMemFree(id);
        if (FAILED(device->OpenPropertyStore(STGM_READ, &store)))
            continue;
        d.name = textProperty(store.Get(), keyFriendlyName);
        d.adapter = textProperty(store.Get(), keyAdapterName);
        d.isDefault = d.id == preferred;
        PROPVARIANT v;
        PropVariantInit(&v);
        if (SUCCEEDED(store->GetValue(keyFormFactor, &v)) && v.vt == VT_UI4)
            d.formFactor = (int)v.ulVal;
        PropVariantClear(&v);
        if (SUCCEEDED(store->GetValue(keyDeviceFormat, &v)) && v.vt == VT_BLOB && v.blob.cbSize >= sizeof(PCMWAVEFORMAT)) {
            auto* f = (const WAVEFORMATEX*)v.blob.pBlobData;
            d.channels = f->nChannels;
            d.sampleRate = (int)f->nSamplesPerSec;
        }
        PropVariantClear(&v);
        std::wstring low = d.name + L" " + d.adapter;
        std::transform(low.begin(), low.end(), low.begin(), [](wchar_t c) { return (wchar_t)std::towlower(c); });
        for (const wchar_t* word : {L"virtual", L"vb-audio", L"cable", L"voicemeeter", L"steam streaming", L"null"})
            d.isVirtual = d.isVirtual || low.find(word) != std::wstring::npos;
        list.push_back(std::move(d));
    }
    return list;
}

HRESULT AudioDevices::setDefaultOutput(const std::wstring& id) const
{
    ComPtr<IPolicyConfig> policy;
    HRESULT hr = CoCreateInstance(__uuidof(PolicyConfigClient), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&policy));
    if (FAILED(hr))
        return hr;
    // Calls keep their own device, as in the sound settings.
    hr = policy->SetDefaultEndpoint(id.c_str(), eConsole);
    if (SUCCEEDED(hr))
        hr = policy->SetDefaultEndpoint(id.c_str(), eMultimedia);
    return hr;
}
