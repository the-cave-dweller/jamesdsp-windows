#include "AudioControl.h"
#include "Files.h"
#include <cmath>

namespace {

const char* kindOf(const OutputDevice& d)
{
    std::wstring all = d.name + L" " + d.adapter;
    for (wchar_t& c : all)
        c = (wchar_t)towlower(c);
    auto has = [&](const wchar_t* w) { return all.find(w) != std::wstring::npos; };
    if (has(L"bluetooth") || has(L"hands-free") || has(L"airpods"))
        return "bluetooth";
    if (d.formFactor == DigitalAudioDisplayDevice || has(L"hdmi"))
        return "hdmi";
    if (d.formFactor == Headphones || d.formFactor == Headset)
        return "headphones";
    if (has(L"usb"))
        return "usb";
    return d.formFactor == Speakers ? "speaker" : "unknown";
}

constexpr ULONGLONG kFresh = 3000; // ms without a heartbeat: the stream is over

} // namespace

AudioControl::AudioControl(std::function<void()> devicesChanged, jdsp::Engine::Listener events)
    : devices_(std::move(devicesChanged)), events_(std::move(events))
{
    worker_ = std::thread([this] { work(); });
}

AudioControl::~AudioControl()
{
    {
        std::lock_guard<std::mutex> g(lock_);
        leaving_ = true;
    }
    wake_.notify_all();
    worker_.join();
    capture_.reset();
    if (status_)
        UnmapViewOfFile(status_);
    if (mapping_)
        CloseHandle(mapping_);
}

void AudioControl::work()
{
    for (;;) {
        std::unique_ptr<jdsp::Settings> s;
        {
            std::unique_lock<std::mutex> g(lock_);
            wake_.wait(g, [&] { return leaving_ || pending_; });
            if (leaving_)
                return;
            s = std::move(pending_);
        }
        std::lock_guard<std::mutex> g(captureLock_);
        if (capture_)
            capture_->apply(*s);
    }
}

void AudioControl::apply(const jdsp::Settings& s)
{
    bool powered = s.flag("powered_on", true);
    {
        std::lock_guard<std::mutex> g(lock_);
        settings_ = s;
        pending_ = std::make_unique<jdsp::Settings>(s);
    }
    wake_.notify_all();
    if (powered != powered_) {
        powered_ = powered;
        update();
    }
}

const OutputDevice* AudioControl::find(const std::wstring& id) const
{
    for (auto& d : outputs_)
        if (id.empty() ? d.isDefault : d.id == id)
            return &d;
    return nullptr;
}

void AudioControl::readApo()
{
    std::vector<std::wstring> guids;
    for (auto& d : outputs_)
        guids.push_back(endpointGuid(d.id));
    apo_ = apoState(guids);
    outdated_ = apo_.registered && apoOutdated(programDirectory() + L"\\JamesDspApo.dll");
}

void AudioControl::readDevices()
{
    outputs_ = devices_.outputs();
    readApo();
    meter_.Reset();
    meterDevice_.clear();
    if (capture_)
        capture_->devicesChanged();
    update();
}

void AudioControl::choose(const Choices& c)
{
    choices_ = c;
    update();
}

void AudioControl::restart()
{
    if (capture_)
        capture_->stop();
    outputs_ = devices_.outputs();
    readApo();
    update();
}

void AudioControl::release()
{
    if (previousDefault_.empty())
        return;
    // Only if nobody chose another output in the meantime.
    if (devices_.defaultOutput() == switchedTo_)
        devices_.setDefaultOutput(previousDefault_);
    previousDefault_.clear();
    switchedTo_.clear();
    if (rememberDefault)
        rememberDefault(L"");
}

// Starts, changes or stops the capture so it matches what the user wants.
void AudioControl::update()
{
    const OutputDevice *source = find(choices_.source), *output = choices_.output.empty() ? nullptr : find(choices_.output);
    bool wanted = choices_.mode == "capture" && powered_ && output && source && source != output;
    if (!wanted) {
        // An output that went away comes back by itself; anything else stops.
        if (capture_)
            capture_->stop();
        release();
        return;
    }
    if (!capture_) {
        auto fresh = std::make_unique<CaptureStream>(devices_, toUtf8(dataFolder()), events_);
        jdsp::Settings s;
        {
            std::lock_guard<std::mutex> g(lock_);
            s = settings_;
        }
        fresh->apply(s);
        std::lock_guard<std::mutex> g(captureLock_);
        capture_ = std::move(fresh);
    }
    if (!choices_.switchDefault) {
        release();
    } else if (!choices_.source.empty()) {
        if (!previousDefault_.empty() && choices_.source != switchedTo_) {
            // Another source was chosen: the programs have to play into it.
            if (devices_.defaultOutput() != switchedTo_) {
                // Somebody chose a default output meanwhile: theirs is the one to go back to.
                previousDefault_.clear();
                switchedTo_.clear();
                if (rememberDefault)
                    rememberDefault(L"");
            } else if (choices_.source == previousDefault_) {
                release();
            } else if (SUCCEEDED(devices_.setDefaultOutput(choices_.source))) {
                switchedTo_ = choices_.source;
            }
        }
        if (previousDefault_.empty()) {
            std::wstring now = devices_.defaultOutput();
            if (!now.empty() && now != choices_.source && SUCCEEDED(devices_.setDefaultOutput(choices_.source))) {
                previousDefault_ = now;
                switchedTo_ = choices_.source;
                if (rememberDefault)
                    rememberDefault(now);
            }
        }
    }
    CaptureStream::Config c;
    c.source = source->id;
    c.output = output->id;
    c.extraDelay = choices_.delay;
    c.suspend = choices_.suspend;
    capture_->start(c);
}

const ApoSlot* AudioControl::slot() const
{
    const OutputDevice* d = find(L"");
    if (!status_ || !d)
        return nullptr;
    std::wstring guid = endpointGuid(d->id);
    const ApoSlot* best = nullptr;
    ULONGLONG now = GetTickCount64();
    for (int i = 0; i < std::min<LONG>(status_->slotCount, 16); i++) {
        const ApoSlot& s = status_->slots[i];
        if (!s.used || !s.running || _wcsnicmp(s.endpoint, guid.c_str(), 64) || now - (ULONGLONG)s.heartbeat > kFresh)
            continue;
        // The stream that sounds, when an output has several.
        if (!best || s.peak > best->peak)
            best = &s;
    }
    return best;
}

std::pair<std::wstring, std::wstring> AudioControl::heardOutput() const
{
    const OutputDevice* d = choices_.mode == "capture" ? (choices_.output.empty() ? nullptr : find(choices_.output)) : find(L"");
    return d ? std::make_pair(endpointGuid(d->id), d->name) : std::make_pair(std::wstring(), std::wstring());
}

AudioControl::Level AudioControl::level() const
{
    Level l;
    if (choices_.mode == "capture") {
        l = {captureStatus_.peak, (float)captureStatus_.load, captureStatus_.skipped};
    } else if (const ApoSlot* s = slot()) {
        l = {s->peak, s->load, (unsigned)s->skippedBlocks};
    }
    return l;
}

Json AudioControl::describe()
{
    Json j = Json::object();
    auto apoOf = [&](const OutputDevice& d) {
        std::wstring g = endpointGuid(d.id);
        for (auto& e : apo_.endpoints)
            if (!_wcsicmp(e.guid.c_str(), g.c_str()))
                return e.installed && apo_.registered && apo_.protectionOff && !outdated_ ? "installed" : e.installed || e.expected ? "damaged" : "none";
        return "none";
    };
    auto device = [&](const OutputDevice& d) {
        return Json::object().set("id", toUtf8(d.id)).set("name", toUtf8(d.name)).set("kind", kindOf(d)).set("isDefault", d.isDefault).set("apo", apoOf(d));
    };
    Json all = Json::array();
    for (auto& d : outputs_)
        all.add(device(d));

    const bool capture = choices_.mode == "capture";
    const OutputDevice* heard = capture ? (choices_.output.empty() ? nullptr : find(choices_.output)) : find(L"");
    std::string code, detail;
    int rate = 0, channels = 0;
    if (choices_.mode.empty()) {
        code = "no_mode";
    } else if (capture) {
        const OutputDevice* source = find(choices_.source);
        const auto& s = captureStatus_;
        if (choices_.output.empty()) code = "no_output";
        else if (!heard) code = "output";
        else if (!source) code = "source";
        else if (source == heard) code = "same";
        else if (!powered_) code = "off";
        else if (s.state == CaptureStream::State::Failed) {
            code = s.where.empty() ? "source" : s.where;
            wchar_t x[16];
            swprintf_s(x, L"0x%08lX", (unsigned long)s.error);
            detail = toUtf8(x);
        } else {
            code = s.state == CaptureStream::State::Running ? "running" : s.state == CaptureStream::State::Idle ? "idle" : "starting";
        }
        rate = s.outputRate;
        channels = s.outputChannels;
    } else {
        std::string installed = heard ? apoOf(*heard) : "";
        const ApoSlot* s = slot();
        if (!heard) code = "stopped";
        else if (installed == "none") code = "no_apo";
        else if (installed == "damaged") code = "damaged";
        else if (!powered_) code = "off";
        else if (s) code = "running";
        else code = soundSince_ && GetTickCount64() - soundSince_ > 5000 ? "not_loaded" : "waiting";
        if (s) {
            rate = s->sampleRate;
            channels = s->channels;
        }
    }
    j.set("mode", choices_.mode).set("code", code).set("active", code == "running").set("detail", detail).set("rate", rate).set("channels", channels);
    j.set("device", heard ? device(*heard) : Json()).set("devices", all).set("protection", !apo_.protectionOff).set("supported", apo_.supported);
    return j;
}

bool AudioControl::poll()
{
    // Messages and state of the effect.
    if (choices_.mode == "apo" && !status_) {
        mapping_ = OpenFileMappingW(FILE_MAP_READ, FALSE, kStatusMapping);
        if (mapping_)
            status_ = (const ApoStatus*)MapViewOfFile(mapping_, FILE_MAP_READ, 0, 0, sizeof(ApoStatus));
        if (status_ && status_->magic != kStatusMagic) {
            UnmapViewOfFile(status_);
            status_ = nullptr;
        }
        if (status_)
            ringRead_ = status_->head;
        else if (mapping_) {
            CloseHandle(mapping_);
            mapping_ = nullptr;
        }
    }
    if (status_) {
        LONG head = status_->head, size = (LONG)sizeof(status_->ring);
        if (head - ringRead_ > size)
            ringRead_ = head; // too late for those
        std::string text;
        for (LONG i = ringRead_; i != head; i++)
            text += status_->ring[i % size];
        size_t end = text.find_last_of('\n');
        if (end != std::string::npos) {
            ringRead_ += (LONG)end + 1;
            for (size_t at = 0, stop; at <= end; at = stop + 1) {
                stop = text.find('\n', at);
                std::string part[5], line = text.substr(at, stop - at);
                size_t from = 0;
                for (int i = 0; i < 5; i++) {
                    size_t bar = i < 4 ? line.find('|', from) : std::string::npos;
                    part[i] = line.substr(from, bar == std::string::npos ? bar : bar - from);
                    if (bar == std::string::npos)
                        break;
                    from = bar + 1;
                }
                for (char& c : part[4])
                    if (c == '\x01')
                        c = '\n';
                jdsp::Event e;
                e.kind = (jdsp::EventKind)atoi(part[0].c_str());
                e.code = atoi(part[1].c_str());
                e.value = atoi(part[2].c_str());
                e.file = part[3];
                e.text = part[4];
                events_(e);
            }
        }
    }
    // Is anything playing? Tells "nothing to do" from "not loaded".
    if (choices_.mode == "apo") {
        const OutputDevice* d = find(L"");
        if (d && meterDevice_ != d->id) {
            meterDevice_ = d->id;
            meter_.Reset();
            if (auto device = devices_.open(d->id))
                device->Activate(__uuidof(IAudioMeterInformation), CLSCTX_ALL, nullptr, (void**)meter_.GetAddressOf());
        }
        float peak = 0;
        ULONGLONG now = GetTickCount64();
        if (meter_ && SUCCEEDED(meter_->GetPeakValue(&peak)) && peak > 1e-4f) {
            if (!soundSince_)
                soundSince_ = now;
            lastSound_ = now;
        } else if (now - lastSound_ > 1500) {
            soundSince_ = 0;
        }
    }
    captureStatus_ = capture_ ? capture_->status() : CaptureStream::Status(); // clears its peak
    state_ = describe();
    std::string text = state_.dump();
    bool changed = text != lastState_;
    lastState_ = std::move(text);
    return changed;
}

std::string AudioControl::report()
{
    std::string r;
    char line[512];
    auto add = [&](const char* format, auto... values) { snprintf(line, sizeof(line), format, values...); r += line; r += '\n'; };
    add("mode: %s   state: %s %s   on: %d", choices_.mode.c_str(), state_["code"].text().c_str(), state_["detail"].text().c_str(), powered_);
    add("effect registered: %d   version: %s   other library: %d   protected audio off: %d", apo_.registered, toUtf8(apo_.version).c_str(), outdated_, apo_.protectionOff);
    r += "\noutputs:\n";
    for (size_t i = 0; i < outputs_.size(); i++) {
        auto& d = outputs_[i];
        bool in = i < apo_.endpoints.size() && apo_.endpoints[i].installed, was = i < apo_.endpoints.size() && apo_.endpoints[i].expected;
        add("%s %s  %d Hz, %d ch  effect: %s", d.isDefault ? "*" : " ", toUtf8(d.name).c_str(), d.sampleRate, d.channels, in ? "yes" : was ? "missing" : "no");
    }
    if (status_) {
        r += "\nstreams of the effect:\n";
        for (int i = 0; i < std::min<LONG>(status_->slotCount, 16); i++) {
            const ApoSlot& s = status_->slots[i];
            if (s.used)
                add("  %d Hz, %d ch, %d frames, running %d, %lld ms ago, load %.1f %%, skipped %d, settings %d", s.sampleRate, s.channels, s.blockFrames,
                    s.running, (long long)(GetTickCount64() - (ULONGLONG)s.heartbeat), s.load * 100.0, s.skippedBlocks, s.settingsVersion);
        }
    }
    if (choices_.mode == "capture" && capture_) {
        const auto& s = captureStatus_;
        add("\ncapture: %d Hz %d ch -> %d Hz %d ch, blocks of %d, delay %.1f ms, clock %+.1f ppm", s.sourceRate, s.sourceChannels, s.outputRate, s.outputChannels,
            s.blockFrames, s.delay * 1000, s.ppm);
        add("load %.1f %%, gaps %u, lost %u, skipped %u", s.load * 100, s.underruns, s.overruns, s.skipped);
    }
    return r;
}
