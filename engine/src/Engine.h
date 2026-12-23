// C++ face of libjamesdsp. One Engine processes one interleaved stereo stream.
//
// Threads: process() belongs to the audio thread. configure() and apply()
// belong to a control thread and may overlap with process(). Several effects
// of the library reallocate their buffers while being configured, so both
// sides share a lock; the audio thread only waits for it a fraction of a
// block and otherwise fades to silence for that block.
#pragma once
#include "Settings.h"
#include <atomic>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <vector>

struct dspsys;

namespace jdsp {

enum class EventKind {
    Log,            // text
    LiveprogOutput, // text printed by the script
    LiveprogResult, // code (> 0 good), text = error or empty, file
    ConvolverInfo,  // code = channels, value = frames
    ConvolverError, // text = "file", "empty", "params"
    DdcError,
    FileMissing,    // file; its effect stays off
};

struct Event {
    EventKind kind;
    std::string text;
    std::string file;
    int code = 0;
    int value = 0;
};

class Engine {
public:
    using Listener = std::function<void(const Event&)>;

    // libraryRoot (UTF-8) holds Convolver/, DDC/ and Liveprog/.
    Engine(std::string libraryRoot, Listener listener = {});
    ~Engine();
    Engine(const Engine&) = delete;
    Engine& operator=(const Engine&) = delete;

    // Rebuilds the library for a stream format. Returns false on bad input.
    bool configure(double sampleRate, unsigned blockFrames);
    // Applies what changed since the last call.
    void apply(const Settings& settings);
    // Rebuilds the library if a filter diverged. Call it now and then from the
    // control thread.
    void recover();
    // In place, interleaved stereo.
    void process(float* samples, unsigned frames);

    double sampleRate() const { return sampleRate_; }
    float peak() { return peak_.exchange(0.0f); }
    unsigned skippedBlocks() const { return skipped_; }

private:
    bool rebuild(double sampleRate, unsigned blockFrames, bool force);
    void applyAll(const Settings& s, bool force);
    bool changed(const char* section, const std::string& signature, bool force);
    std::string resolve(const std::string& file) const;
    void applyConvolver(const Settings& s);
    void applyLiveprog(const Settings& s);
    void applyDdc(const Settings& s);
    void destroy();
    void emit(Event e) const { if (listener_) listener_(e); }
    static void onScriptOutput(const char* text, void*);
    static void onLog(const char* text, void*);

    std::string root_;
    Listener listener_;
    dspsys* dsp_ = nullptr;
    double sampleRate_ = 0;
    unsigned blockFrames_ = 0;
    std::mutex control_;  // configure() against apply()
    // Held by the control side while it changes what process() reads.
    struct ControlLock {
        explicit ControlLock(Engine& e) : e_(e) { e.waiting_++; e.audio_.lock(); e.waiting_--; }
        ~ControlLock() { e_.audio_.unlock(); }
        Engine& e_;
    };
    std::mutex audio_;    // control side against process()
    std::atomic<int> waiting_{0};
    Settings last_;
    std::map<std::string, std::string> signatures_;
    std::atomic<bool> enabled_{true};
    std::atomic<bool> broken_{false};
    std::atomic<float> peak_{0.0f};
    std::atomic<unsigned> skipped_{0};
    float mix_ = 1.0f;     // 1 processed, 0 dry
    float fade_ = 1.0f;    // recovery after a skipped or broken block
    float tail_[2] = {0, 0};
    std::vector<float> dry_;
};

// For a host that runs with more rights than the people who write its
// settings (the audio service): from now on every engine of the process reads
// only inside its library folder, and scripts lose the functions that reach
// the disk. It cannot be undone.
void confineToLibrary();

// dB at the frequencies "at", computed by the code that designs the filters.
// kind: "fir" (type 0 or 1, the interpolation), "iir" (type = order) or
// "comp". 15 bands, 7 for "comp". Empty on bad input.
std::vector<float> response(const std::string& kind, int type, std::vector<double> freqs, std::vector<double> gains, std::vector<double> at);

} // namespace jdsp
