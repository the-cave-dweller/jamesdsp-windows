#include "Engine.h"
#include "ParametricEq.h"
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <thread>
#if defined(_M_X64) || defined(__x86_64__)
#include <xmmintrin.h>
#include <pmmintrin.h>
#define JDSP_HAS_SSE 1
#endif

extern "C" {
#include "EELStdOutExtension.h"
#include "JdspImpResToolbox.h"
#include "PrintfStdOutExtension.h"
#include "jdsp_header.h"
void NSEEL_set_host_functions(int allowed);
}
#undef min
#undef max

namespace fs = std::filesystem;

namespace jdsp {

namespace {

const char* const kDefaultEq =
    "25;40;63;100;160;250;400;630;1000;1600;2500;4000;6300;10000;16000;0;0;0;0;0;0;0;0;0;0;0;0;0;0;0";
const char* const kDefaultCompander = "95;200;400;800;1600;3400;7500;0;0;0;0;0;0;0";

// NSEEL_start() and NSEEL_quit() are process wide.
std::mutex globalLock;
int globalUsers = 0;

void useLibrary() // with globalLock
{
    if (globalUsers++ == 0) {
        JamesDSPGlobalMemoryAllocation();
        JdspImpResToolboxInit();
    }
}

// The library has one output handler for the whole process and does not say
// which engine is printing. Each thread notes the engine it is working for.
thread_local Engine* working = nullptr;
struct Working {
    explicit Working(Engine* e) : before_(working) { working = e; }
    ~Working() { working = before_; }
    Engine* before_;
};

std::atomic<bool> confined{false};

fs::path widePath(const std::string& utf8)
{
#ifdef _WIN32
    int n = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), (int)utf8.size(), nullptr, 0);
    std::wstring w((size_t)(n > 0 ? n : 0), L'\0');
    if (n > 0)
        MultiByteToWideChar(CP_UTF8, 0, utf8.data(), (int)utf8.size(), &w[0], n);
    return fs::path(w);
#else
    return fs::path(utf8);
#endif
}

bool readFile(const std::string& path, std::string& out)
{
    std::ifstream in(widePath(path), std::ios::binary);
    if (!in)
        return false;
    out.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    return true;
}

// Name, size and date: an edited script or a replaced file has to reload.
std::string stamp(const std::string& path)
{
    std::error_code ec;
    fs::path p = widePath(path);
    if (!fs::is_regular_file(p, ec))
        return path + "|missing";
    auto size = fs::file_size(p, ec);
    auto time = fs::last_write_time(p, ec).time_since_epoch().count();
    return path + "|" + std::to_string(size) + "|" + std::to_string((long long)time);
}

std::string join(const Settings& s, std::initializer_list<const char*> keys)
{
    std::string out;
    for (const char* k : keys)
        out += s.text(k) + "\x1f";
    return out;
}

class FlushDenormals {
public:
#ifdef JDSP_HAS_SSE
    FlushDenormals() : saved_(_mm_getcsr()) { _mm_setcsr(saved_ | 0x8040); }
    ~FlushDenormals() { _mm_setcsr(saved_); }
private:
    unsigned saved_;
#endif
};

} // namespace

Engine::Engine(std::string libraryRoot, Listener listener)
    : root_(std::move(libraryRoot)), listener_(std::move(listener))
{
    std::lock_guard<std::mutex> g(globalLock);
    useLibrary();
    setPrintfStdOutHandler(&Engine::onLog, nullptr);
    setStdOutHandler(&Engine::onScriptOutput, nullptr);
}

Engine::~Engine()
{
    {
        Working w(this);
        destroy();
    }
    std::lock_guard<std::mutex> g(globalLock);
    if (--globalUsers == 0) {
        // Another engine may still be printing: only the last one leaves none.
        setPrintfStdOutHandler(nullptr, nullptr);
        setStdOutHandler(nullptr, nullptr);
        JamesDSPGlobalMemoryDeallocation();
        JdspImpResToolboxFree();
    }
}

void Engine::onScriptOutput(const char* text, void*)
{
    if (Engine* e = working)
        e->emit({EventKind::LiveprogOutput, text ? text : "", ""});
}

void Engine::onLog(const char* text, void*)
{
    if (Engine* e = working)
        e->emit({EventKind::Log, text ? text : "", ""});
}

void Engine::destroy()
{
    if (!dsp_)
        return;
    JamesDSPFree(dsp_);
    std::free(dsp_);
    dsp_ = nullptr;
}

bool Engine::configure(double sampleRate, unsigned blockFrames)
{
    return rebuild(sampleRate, blockFrames, false);
}

void Engine::recover()
{
    if (broken_.exchange(false) && sampleRate_ > 0)
        rebuild(sampleRate_, blockFrames_, true);
}

bool Engine::rebuild(double sampleRate, unsigned blockFrames, bool force)
{
    // The convolution planner takes log2(block) - 6 and needs 64 frames or more.
    if (!(sampleRate >= 8000 && sampleRate <= 384000) || blockFrames == 0 || blockFrames > 65536)
        return false;
    if (blockFrames < 64)
        blockFrames = 64;
    std::lock_guard<std::mutex> c(control_);
    Working w(this);
    if (!force && dsp_ && sampleRate == sampleRate_ && blockFrames == blockFrames_)
        return true;

    auto* fresh = static_cast<JamesDSPLib*>(std::calloc(1, sizeof(JamesDSPLib)));
    if (!fresh)
        return false;
    {
        std::lock_guard<std::mutex> g(globalLock);
        JamesDSPInit(fresh, (int)blockFrames, (float)sampleRate);
    }
    {
        ControlLock a(*this);
        destroy();
        dsp_ = fresh;
        sampleRate_ = sampleRate;
        blockFrames_ = blockFrames;
        dry_.assign((size_t)blockFrames * 2, 0.0f);
        fade_ = 0.0f;
    }
    signatures_.clear();
    applyAll(last_, true);
    return true;
}

void Engine::apply(const Settings& settings)
{
    std::lock_guard<std::mutex> c(control_);
    Working w(this);
    last_ = settings;
    if (dsp_)
        applyAll(settings, false);
}

bool Engine::changed(const char* section, const std::string& signature, bool force)
{
    auto it = signatures_.find(section);
    if (!force && it != signatures_.end() && it->second == signature)
        return false;
    signatures_[section] = signature;
    return true;
}

std::string Engine::resolve(const std::string& file) const
{
    if (file.empty())
        return {};
    bool absolute = file[0] == '/' || file[0] == '\\' || (file.size() > 1 && file[1] == ':');
    if (confined && (absolute || file.find("..") != std::string::npos || file.find(':') != std::string::npos))
        return {};
    return absolute ? file : root_ + "/" + file;
}

void Engine::applyAll(const Settings& s, bool force)
{
    enabled_ = s.flag("powered_on", true);

    if (changed("output", join(s, {"limiter_threshold", "limiter_release", "output_postgain"}), force)) {
        double threshold = s.number("limiter_threshold", -0.1);
        double release = s.number("limiter_release", 60);
        ControlLock a(*this);
        // A threshold of 0 dB would let rounding through as clipping. The
        // library itself keeps the release over 1.5 ms.
        JLimiterSetCoefficients(dsp_, threshold > -0.01 ? -0.01 : threshold, release);
        JamesDSPSetPostGain(dsp_, s.number("output_postgain", 0));
    }

    if (changed("compander", join(s, {"compander_enable", "compander_timeconstant", "compander_granularity",
                                      "compander_tftransforms", "compander_response"}), force)) {
        auto bands = parseNumberList(s.text("compander_response", kDefaultCompander));
        ControlLock a(*this);
        if (s.flag("compander_enable", false) && bands.size() == 14) {
            CompressorSetParam(dsp_, (float)s.number("compander_timeconstant", 0.22),
                               s.integer("compander_granularity", 0), s.integer("compander_tftransforms", 0), 0);
            CompressorSetGain(dsp_, bands.data(), bands.data() + 7, 1);
            CompressorEnable(dsp_, 1);
        } else {
            CompressorDisable(dsp_);
        }
    }

    if (changed("bass", join(s, {"bass_enable", "bass_max_gain"}), force)) {
        ControlLock a(*this);
        if (s.flag("bass_enable", false)) {
            BassBoostSetParam(dsp_, (float)s.number("bass_max_gain", 5));
            BassBoostEnable(dsp_);
        } else {
            BassBoostDisable(dsp_);
        }
    }

    if (changed("equalizer", join(s, {"eq_enable", "eq_filter_type", "eq_interpolation",
                                      "eq_bands"}), force)) {
        auto bands = parseNumberList(s.text("eq_bands", kDefaultEq));
        ControlLock a(*this);
        if (s.flag("eq_enable", false) && bands.size() == 30) {
            MultimodalEqualizerAxisInterpolation(dsp_, s.integer("eq_interpolation", 0),
                                                 s.integer("eq_filter_type", 0), bands.data(), bands.data() + 15);
            MultimodalEqualizerEnable(dsp_, 1);
        } else {
            MultimodalEqualizerDisable(dsp_);
        }
    }

    if (changed("arbitrary", join(s, {"geq_enable", "geq_nodes", "peq_enable", "peq_bands",
                                      "peq_preamp"}), force)) {
        std::string curve = combineEqualizers(s.flag("geq_enable", false), s.text("geq_nodes"),
                                              s.flag("peq_enable", false), s.text("peq_bands"),
                                              s.number("peq_preamp", 0));
        ControlLock a(*this);
        if (!curve.empty()) {
            ArbitraryResponseEqualizerStringParser(dsp_, &curve[0]);
            ArbitraryResponseEqualizerEnable(dsp_, 1);
        } else {
            ArbitraryResponseEqualizerDisable(dsp_);
        }
    }

    if (changed("reverb", join(s, {"reverb_enable", "reverb_preset"}), force)) {
        ControlLock a(*this);
        if (s.flag("reverb_enable", false)) {
            Reverb_SetParam(dsp_, s.integer("reverb_preset", 15));
            ReverbEnable(dsp_);
        } else {
            ReverbDisable(dsp_);
        }
    }

    if (changed("stereowide", join(s, {"stereowide_enable", "stereowide_mode"}), force)) {
        ControlLock a(*this);
        StereoEnhancementDisable(dsp_);
        StereoEnhancementSetParam(dsp_, (float)(s.number("stereowide_mode", 60) / 100.0));
        if (s.flag("stereowide_enable", false))
            StereoEnhancementEnable(dsp_);
    }

    if (changed("crossfeed", join(s, {"bs2b_crossfeed_enable", "bs2b_crossfeed_mode"}), force)) {
        ControlLock a(*this);
        if (s.flag("bs2b_crossfeed_enable", false)) {
            CrossfeedChangeMode(dsp_, s.integer("bs2b_crossfeed_mode", 5));
            CrossfeedEnable(dsp_, 1);
        } else {
            CrossfeedDisable(dsp_);
        }
    }

    if (changed("tube", join(s, {"tube_enable", "tube_drive"}), force)) {
        ControlLock a(*this);
        if (s.flag("tube_enable", false)) {
            // In dB. The mobile wrapper divides by 100 here and ends up with 0.02 dB.
            VacuumTubeSetGain(dsp_, s.number("tube_drive", 2));
            VacuumTubeEnable(dsp_);
        } else {
            VacuumTubeDisable(dsp_);
        }
    }

    if (changed("ddc", join(s, {"ddc_enable"}) + stamp(resolve(s.text("ddc_file"))), force))
        applyDdc(s);

    std::string liveprog = resolve(s.text("liveprog_file"));
    if (changed("liveprog", join(s, {"liveprog_enable"}) + stamp(liveprog), force))
        applyLiveprog(s);

    auto rates = parseRateMap(s.text("convolver_sample_rate_files"));
    auto mapped = rates.find((int)sampleRate_);
    std::string impulse = mapped != rates.end() ? mapped->second : s.text("convolver_file");
    if (changed("convolver", join(s, {"convolver_enable", "convolver_mode", "convolver_adv_imp", "convolver_file"})
                + stamp(resolve(impulse)), force))
        applyConvolver(s);
}

void Engine::applyDdc(const Settings& s)
{
    std::string text;
    const std::string file = s.text("ddc_file");
    const bool wanted = s.flag("ddc_enable", false) && !file.empty();
    const bool on = wanted && readFile(resolve(file), text) && !text.empty();
    bool failed = false;
    {
        ControlLock a(*this);
        if (on) {
            failed = DDCStringParser(dsp_, &text[0]) < 0 || DDCEnable(dsp_, 1) <= 0;
            if (failed)
                DDCDisable(dsp_);
        } else {
            DDCDisable(dsp_);
        }
    }
    if (failed)
        emit({EventKind::DdcError, "", file});
    if (wanted && !on)
        emit({EventKind::FileMissing, "", file});
}

void Engine::applyLiveprog(const Settings& s)
{
    std::string file = s.text("liveprog_file"), code;
    bool on = s.flag("liveprog_enable", false) && readFile(resolve(file), code) && !code.empty();
    if (!on) {
        ControlLock a(*this);
        LiveProgDisable(dsp_);
        if (s.flag("liveprog_enable", false) && !file.empty())
            emit({EventKind::FileMissing, "", file});
        return;
    }
    int result = 0;
    std::string error;
    {
        ControlLock a(*this);
        LiveProgDisable(dsp_);
        result = LiveProgStringParser(dsp_, &code[0]);
        const char* reason = result > 0 ? nullptr : NSEEL_code_getcodeerror(dsp_->eel.vm);
        if (result <= 0)
            error = reason && *reason ? std::string(checkErrorCode(result)) + ": " + reason : checkErrorCode(result);
        else
            LiveProgEnable(dsp_);
    }
    emit({EventKind::LiveprogResult, error, file, result});
}

void Engine::applyConvolver(const Settings& s)
{
    std::string file = s.text("convolver_file");
    auto rates = parseRateMap(s.text("convolver_sample_rate_files"));
    auto mapped = rates.find((int)sampleRate_);
    std::error_code ec;
    if (mapped != rates.end() && fs::is_regular_file(widePath(resolve(mapped->second)), ec))
        file = mapped->second;
    std::string path = resolve(file);
    if (!s.flag("convolver_enable", false) || file.empty() || !fs::is_regular_file(widePath(path), ec)) {
        ControlLock a(*this);
        Convolver1DDisable(dsp_);
        if (s.flag("convolver_enable", false) && !file.empty())
            emit({EventKind::FileMissing, "", file});
        return;
    }

    int advanced[6] = {-80, -100, 0, 0, 0, 0};
    auto edit = parseNumberList(s.text("convolver_adv_imp", "-80;-100;0;0;0;0"));
    if (edit.size() == 6) {
        for (int i = 0; i < 6; i++)
            advanced[i] = (int)edit[i];
    } else {
        emit({EventKind::ConvolverError, "params", file});
    }

    // Reading and resampling take the longest and stay outside of the lock.
    int info[4] = {0, 0, 0, 0};
    float* impulse = ReadImpulseResponseToFloat(path.c_str(), (int)dsp_->fs, info,
                                                s.integer("convolver_mode", 0), advanced);
    if (!impulse || info[1] <= 0) {
        std::free(impulse);
        emit({EventKind::ConvolverError, impulse ? "empty" : "file", file});
        ControlLock a(*this);
        Convolver1DDisable(dsp_);
        return;
    }
    int ok;
    {
        ControlLock a(*this);
        Convolver1DDisable(dsp_);
        ok = Convolver1DLoadImpulseResponse(dsp_, impulse, (unsigned)info[0], (size_t)info[1], 1);
        if (ok > 0)
            Convolver1DEnable(dsp_);
    }
    std::free(impulse);
    if (ok > 0)
        emit({EventKind::ConvolverInfo, {}, file, info[0], info[1]});
    else
        emit({EventKind::ConvolverError, "file", file});
}

void Engine::process(float* samples, unsigned frames)
{
    if (frames == 0)
        return;
    const bool on = enabled_;
    if (!on && mix_ <= 0.0f)
        return;

    FlushDenormals flush;
    Working w(this);
    // A slider moves the filters in well under a millisecond; wait for that,
    // but never long enough to miss the deadline of the block.
    // An overloaded audio thread takes the lock again as soon as it leaves it,
    // so waiting settings go first: otherwise the effect that overloads the
    // computer could not even be turned off.
    std::unique_lock<std::mutex> lock(audio_, std::defer_lock);
    if (waiting_ > 0 || !lock.try_lock()) {
        double rate = sampleRate_ > 0 ? sampleRate_ : 48000.0;
        auto until = std::chrono::steady_clock::now()
                   + std::chrono::microseconds((long long)(0.4e6 * frames / rate));
        while ((waiting_ > 0 || !lock.try_lock()) && std::chrono::steady_clock::now() < until)
            std::this_thread::yield();
    }
    if (!lock.owns_lock() || !dsp_) {
        // Decay from the last sample instead of cutting: no click.
        for (unsigned i = 0; i < frames; i++)
            for (int c = 0; c < 2; c++)
                samples[i * 2 + c] = tail_[c] *= 0.97f;
        fade_ = 0.0f;
        skipped_++;
        return;
    }

    for (unsigned i = 0; i < frames * 2; i++)
        if (!std::isfinite(samples[i]))
            samples[i] = 0.0f;
    const bool blending = !on || mix_ < 1.0f;
    if (blending) {
        if (dry_.size() < (size_t)frames * 2)
            dry_.resize((size_t)frames * 2);
        std::memcpy(dry_.data(), samples, sizeof(float) * 2 * frames);
    }

    dsp_->processFloatMultiplexd(dsp_, samples, samples, frames);

    const float step = 1.0f / (float)(0.01 * sampleRate_);
    float peak = 0.0f;
    bool broken = false;
    for (unsigned i = 0; i < frames; i++) {
        if (blending) {
            mix_ += on ? step : -step;
            mix_ = mix_ < 0.0f ? 0.0f : mix_ > 1.0f ? 1.0f : mix_;
        }
        if (fade_ < 1.0f)
            fade_ = fade_ + step > 1.0f ? 1.0f : fade_ + step;
        for (int c = 0; c < 2; c++) {
            float v = samples[i * 2 + c];
            if (!std::isfinite(v)) {
                v = 0.0f;
                broken = true;
            }
            v *= fade_;
            if (blending)
                v = v * mix_ + dry_[i * 2 + c] * (1.0f - mix_);
            samples[i * 2 + c] = v;
            float m = v < 0 ? -v : v;
            peak = m > peak ? m : peak;
        }
    }
    if (broken) {
        // The limiter keeps the bad envelope forever otherwise.
        dsp_->limiter.envOverThreshold = dsp_->limiter.threshold;
        fade_ = 0.0f;
        broken_ = true; // a recursive filter may be stuck; recover() rebuilds it
    }
    tail_[0] = samples[frames * 2 - 2];
    tail_[1] = samples[frames * 2 - 1];
    if (peak > peak_.load(std::memory_order_relaxed))
        peak_.store(peak, std::memory_order_relaxed);
}

void confineToLibrary()
{
    confined = true;
    NSEEL_set_host_functions(0);
}

std::vector<float> response(const std::string& kind, int type, std::vector<double> freqs, std::vector<double> gains, std::vector<double> at)
{
    const bool iir = kind == "iir", compander = kind == "comp";
    const size_t bands = compander ? 7 : 15;
    if (freqs.size() != bands || gains.size() != bands || at.empty() || at.size() > 4096 || (iir && (type < 4 || type > 12 || type % 2)))
        return {};
    std::vector<float> r(at.size());
    const int n = (int)at.size();
    std::lock_guard<std::mutex> g(globalLock); // the interpolators are shared
    static const bool kept = (useLibrary(), true);
    (void)kept;
    if (compander) {
        ComputeCompResponse((int)bands, freqs.data(), gains.data(), n, at.data(), r.data());
    } else if (iir) {
        std::vector<double> re(at.size()), im(at.size());
        ComputeIIREqualizerCplx(48000, type, freqs.data(), gains.data(), n, at.data(), re.data(), im.data());
        ComputeIIREqualizerResponse(n, re.data(), im.data(), r.data());
    } else {
        ComputeEqResponse(freqs.data(), gains.data(), type != 0, n, at.data(), r.data());
    }
    return r;
}

} // namespace jdsp
