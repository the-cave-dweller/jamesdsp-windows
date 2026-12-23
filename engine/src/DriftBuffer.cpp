#include "DriftBuffer.h"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace jdsp {

namespace {
constexpr int kPhases = 512;
constexpr double kPi = 3.14159265358979323846;

double bessel0(double x)
{
    double sum = 1, term = 1;
    for (int k = 1; k < 40; k++) {
        term *= (x / (2 * k)) * (x / (2 * k));
        sum += term;
    }
    return sum;
}
} // namespace

void DriftBuffer::prepare(double inputRate, double outputRate, double targetSeconds)
{
    inputRate_ = inputRate;
    outputRate_ = outputRate;
    target_ = targetSeconds * inputRate;
    size_t size = 1024;
    while (size < inputRate * std::max(1.0, targetSeconds * 4))
        size *= 2;
    ring_.assign(size * 2, 0.0f);
    mask_ = size - 1;

    // Kaiser-windowed sinc, about 90 dB down. Going to a lower rate the filter
    // is longer in the same proportion.
    double scale = std::min(1.0, outputRate / inputRate);
    taps_ = (unsigned)std::min(512.0, std::ceil(32 / scale) * 2);
    const double cutoff = 0.4825 * scale, beta = 9.0;
    table_.assign((size_t)(kPhases + 1) * taps_, 0.0f);
    const int half = (int)taps_ / 2;
    for (int p = 0; p <= kPhases; p++) {
        double sum = 0;
        std::vector<double> h(taps_);
        for (int k = 0; k < (int)taps_; k++) {
            double t = (k - half + 1) - (double)p / kPhases;
            double w = t / half;
            double window = std::fabs(w) >= 1 ? 0 : bessel0(beta * std::sqrt(1 - w * w)) / bessel0(beta);
            double x = 2 * cutoff * t;
            h[k] = 2 * cutoff * (std::fabs(x) < 1e-12 ? 1 : std::sin(kPi * x) / (kPi * x)) * window;
            sum += h[k];
        }
        for (int k = 0; k < (int)taps_; k++)
            table_[(size_t)p * taps_ + k] = (float)(h[k] / sum);
    }
    written_ = 0;
    readIndex_ = 0;
    fraction_ = average_ = integral_ = 0;
    correction_ = 0;
    underruns_ = overruns_ = 0;
    primed_ = false;
    ranOut_ = -1;
    fade_ = 0;
}

void DriftBuffer::write(const float* stereo, unsigned frames, double endTime)
{
    uint64_t at = written_.load(std::memory_order_relaxed);
    // The reader drops the excess itself; here only a full buffer matters.
    uint64_t room = mask_ + 1 - std::min<uint64_t>(mask_ + 1, at - readIndex_.load(std::memory_order_acquire));
    if (frames > room) {
        overruns_++;
        frames = (unsigned)room;
    }
    for (unsigned i = 0; i < frames; i++) {
        size_t j = (size_t)((at + i) & mask_) * 2;
        ring_[j] = stereo[i * 2];
        ring_[j + 1] = stereo[i * 2 + 1];
    }
    stamp_.fetch_add(1);
    stampFrames_ = at + frames;
    stampTime_ = endTime;
    stamp_.fetch_add(1);
    written_.store(at + frames, std::memory_order_release);
}

void DriftBuffer::drain()
{
    readIndex_.store(written_.load(std::memory_order_acquire), std::memory_order_release);
    primed_ = false;
    ranOut_ = -1;
}

bool DriftBuffer::read(float* out, unsigned frames, double now)
{
    const uint64_t written = written_.load(std::memory_order_acquire);
    uint64_t index = readIndex_.load(std::memory_order_relaxed);
    uint64_t recorded = written;
    double time = now;
    for (int i = 0; i < 100; i++) {
        unsigned before = stamp_;
        recorded = stampFrames_;
        time = stampTime_;
        if (!(before & 1) && before == stamp_)
            break;
    }
    // Where the recording is right now, half of the filter included.
    const double since = std::clamp(now - time, 0.0, 0.25) * inputRate_;
    const double head = (double)(recorded - index) + since - taps_ / 2 - fraction_;

    if (!primed_ || head > target_ * 3 + inputRate_ * 0.05) {
        // Start, or jump ahead after a long stall instead of staying late.
        const double start = head - target_;
        if (start < 0 || (double)(written - index) < start + taps_) {
            std::memset(out, 0, sizeof(float) * 2 * frames);
            readIndex_.store(index, std::memory_order_release);
            return false;
        }
        overruns_ += primed_ ? 1 : 0;
        // Sound again right after running out: it was late, not finished.
        if (!primed_ && ranOut_ >= 0 && now - ranOut_ < 0.15)
            target_ = std::min(target_ + 0.01 * inputRate_, std::max(target_, 0.25 * inputRate_));
        ranOut_ = -1;
        index += (uint64_t)start;
        fraction_ = 0;
        average_ = 0;
        fade_ = 0;
        primed_ = true;
    } else {
        // Slow loop: a change of ratio is a change of pitch. 0.3 % is the most
        // it ever bends it, and in practice it is under 0.02 %.
        const double seconds = frames / outputRate_;
        const double error = (head - target_) / inputRate_;
        delay_ = head / inputRate_;
        average_ += (error - average_) * std::min(1.0, seconds / 1.0);
        integral_ = std::clamp(integral_ + average_ * seconds * 0.0025, -0.002, 0.002);
    }
    const double correction = std::clamp(average_ * 0.1 + integral_, -0.003, 0.003);
    correction_ = correction;
    const double step = inputRate_ / outputRate_ * (1 + correction);

    bool complete = true;
    const float fadeStep = (float)(1 / (0.005 * outputRate_));
    for (unsigned i = 0; i < frames; i++) {
        if (index + taps_ >= written) {
            // Out of sound: repeat the last value going down to silence.
            float l = i ? out[i * 2 - 2] : 0, r = i ? out[i * 2 - 1] : 0;
            for (; i < frames; i++) {
                l *= 0.98f;
                r *= 0.98f;
                out[i * 2] = l;
                out[i * 2 + 1] = r;
            }
            primed_ = false;
            ranOut_ = now;
            underruns_++;
            complete = false;
            break;
        }
        const double phase = fraction_ * kPhases;
        const int p = (int)phase;
        const float mix = (float)(phase - p);
        const float* a = &table_[(size_t)p * taps_];
        const float* b = a + taps_;
        float l = 0, r = 0;
        for (unsigned k = 0; k < taps_; k++) {
            const float h = a[k] + (b[k] - a[k]) * mix;
            const size_t j = (size_t)((index + k) & mask_) * 2;
            l += ring_[j] * h;
            r += ring_[j + 1] * h;
        }
        if (fade_ < 1)
            fade_ = std::min(1.0f, fade_ + fadeStep);
        out[i * 2] = l * fade_;
        out[i * 2 + 1] = r * fade_;
        fraction_ += step;
        const double whole = std::floor(fraction_);
        index += (uint64_t)whole;
        fraction_ -= whole;
    }
    readIndex_.store(index, std::memory_order_release);
    return complete;
}

} // namespace jdsp
