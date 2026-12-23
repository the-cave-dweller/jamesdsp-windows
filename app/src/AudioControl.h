// Decides what processes the sound and knows how it is going, for both modes:
// "apo" (the effect inside the audio engine) and "capture" (CaptureStream).
#pragma once
#include "ApoSetup.h"
#include "AudioDevices.h"
#include "CaptureStream.h"
#include "Json.h"
#include <endpointvolume.h>
#include <condition_variable>
#include <map>
#include <memory>

class AudioControl {
public:
    struct Choices { // settings of the user
        std::string mode;
        std::wstring source, output; // capture; empty = default output, not chosen
        double delay = 0.02;
        bool switchDefault = true, suspend = true;
    };
    struct Level { float peak = 0, load = 0; unsigned skipped = 0; };

    // Both are called from other threads.
    AudioControl(std::function<void()> devicesChanged, jdsp::Engine::Listener events);
    ~AudioControl();

    void readDevices(); // after devicesChanged and after installing
    void choose(const Choices& choices);
    void apply(const jdsp::Settings& settings); // sound settings; returns at once
    void restart();
    // Gives the default output back. Call it before leaving.
    void release();
    // Default output to restore if the program ends badly; empty = none.
    std::function<void(const std::wstring&)> rememberDefault;

    // Call it often; true when state() changed.
    bool poll();
    const Json& state() const { return state_; }
    Level level() const;
    // The output that is heard: "{guid}" and name.
    std::pair<std::wstring, std::wstring> heardOutput() const;
    std::string report();
    std::vector<OutputDevice> devices() const { return outputs_; }
    AudioDevices& system() { return devices_; }

private:
    void update();
    Json describe();
    void readApo();
    const ApoSlot* slot() const;
    const OutputDevice* find(const std::wstring& id) const;
    void work();

    AudioDevices devices_;
    jdsp::Engine::Listener events_;
    std::vector<OutputDevice> outputs_;
    ApoState apo_;
    bool outdated_ = false;
    Choices choices_;
    bool powered_ = true;
    std::unique_ptr<CaptureStream> capture_;
    CaptureStream::Status captureStatus_;
    // While this program made the captured output the default one: what was
    // the default before, and what it was changed to.
    std::wstring previousDefault_, switchedTo_;
    Json state_;
    std::string lastState_;

    HANDLE mapping_ = nullptr;
    const ApoStatus* status_ = nullptr;
    LONG ringRead_ = 0;
    ComPtr<IAudioMeterInformation> meter_;
    std::wstring meterDevice_;
    ULONGLONG soundSince_ = 0, lastSound_ = 0;

    // Settings can take a while (long impulse responses, scripts).
    std::thread worker_;
    std::mutex lock_;
    std::condition_variable wake_;
    std::unique_ptr<jdsp::Settings> pending_;
    jdsp::Settings settings_;
    std::mutex captureLock_;
    bool leaving_ = false;
};
