// "Capture mode": records what one output plays, processes it and plays it on
// another one. Needs no administrator and no driver, only two outputs.
#pragma once
#include "AudioDevices.h"
#include "DriftBuffer.h"
#include "Engine.h"
#include <audioclient.h>
#include <atomic>
#include <mutex>
#include <string>
#include <thread>

class CaptureStream {
public:
    struct Config {
        std::wstring source, output; // endpoint ids
        double extraDelay = 0.02;    // seconds over what the devices need
        bool suspend = true;         // let the output sleep while nothing sounds
        bool operator==(const Config& o) const
        {
            return source == o.source && output == o.output && extraDelay == o.extraDelay && suspend == o.suspend;
        }
    };
    enum class State { Stopped, Starting, Running, Idle, Failed };
    struct Status {
        State state = State::Stopped;
        HRESULT error = S_OK;
        std::string where; // which device failed: "source", "output", "same"
        int sourceRate = 0, sourceChannels = 0, outputRate = 0, outputChannels = 0, blockFrames = 0;
        double delay = 0, ppm = 0, load = 0;
        float peak = 0;
        unsigned underruns = 0, overruns = 0, skipped = 0;
    };

    CaptureStream(const AudioDevices& devices, std::string libraryRoot, jdsp::Engine::Listener listener);
    ~CaptureStream();

    void apply(const jdsp::Settings& settings) { engine_.apply(settings); }
    void start(const Config& config); // restarts if it is running with another one
    void stop();
    bool active() const { return thread_.joinable(); }
    // A device came or went: try again now if it was waiting for that.
    void devicesChanged() { SetEvent(retry_); }
    Status status();

private:
    void supervise();
    HRESULT run();
    void captureLoop(IAudioCaptureClient* capture, HANDLE ready, const WAVEFORMATEX* format);
    void setState(State s) { state_ = s; }

    const AudioDevices& devices_;
    jdsp::Engine engine_;
    jdsp::DriftBuffer buffer_;
    Config config_;
    std::thread thread_;
    HANDLE stop_, retry_, sound_;
    std::atomic<bool> stopping_{false};
    std::atomic<State> state_{State::Stopped};
    std::atomic<HRESULT> captureError_{S_OK};
    std::atomic<float> peak_{0}, volume_{1};
    std::atomic<double> load_{0};
    std::mutex statusLock_;
    Status status_;
};
