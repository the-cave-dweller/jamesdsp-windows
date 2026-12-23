// Windows outputs: list, default, changes.
#pragma once
#include "Shared.h"
#include <mmdeviceapi.h>
#include <wrl/client.h>
#include <functional>
#include <string>
#include <vector>

using Microsoft::WRL::ComPtr;

struct OutputDevice {
    std::wstring id;       // "{0.0.0.00000000}.{guid}"
    std::wstring name;     // "Speakers (Realtek Audio)"
    std::wstring adapter;  // "Realtek Audio"
    int formFactor = 0;    // EndpointFormFactor
    int channels = 0;
    int sampleRate = 0;
    bool isDefault = false;
    // Looks like a device without speakers, good to capture from.
    bool isVirtual = false;
};

class AudioDevices : public IMMNotificationClient {
public:
    // The listener is called from a thread of Windows.
    explicit AudioDevices(std::function<void()> changed);
    ~AudioDevices();

    std::vector<OutputDevice> outputs() const;
    std::wstring defaultOutput() const;
    // Same as choosing it in the sound settings. Needs no administrator.
    HRESULT setDefaultOutput(const std::wstring& id) const;
    ComPtr<IMMDevice> open(const std::wstring& id) const; // empty = default

    STDMETHODIMP QueryInterface(REFIID iid, void** out) override;
    STDMETHODIMP_(ULONG) AddRef() override { return 1; } // owned by the app
    STDMETHODIMP_(ULONG) Release() override { return 1; }
    STDMETHODIMP OnDeviceStateChanged(LPCWSTR, DWORD) override { changed_(); return S_OK; }
    STDMETHODIMP OnDeviceAdded(LPCWSTR) override { changed_(); return S_OK; }
    STDMETHODIMP OnDeviceRemoved(LPCWSTR) override { changed_(); return S_OK; }
    STDMETHODIMP OnDefaultDeviceChanged(EDataFlow flow, ERole role, LPCWSTR) override
    {
        if (flow == eRender && role == eMultimedia)
            changed_();
        return S_OK;
    }
    STDMETHODIMP OnPropertyValueChanged(LPCWSTR, const PROPERTYKEY) override { return S_OK; }

private:
    ComPtr<IMMDeviceEnumerator> enumerator_;
    std::function<void()> changed_;
};

// The "{guid}" part of an endpoint id.
std::wstring endpointGuid(const std::wstring& id);
