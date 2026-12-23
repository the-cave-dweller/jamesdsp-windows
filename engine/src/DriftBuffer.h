// Stereo buffer between two sound cards. Their clocks never agree, so the
// reader resamples by a ratio that follows how full the buffer is. Packets
// arrive in blocks, so the level is worked out from the time each one was
// recorded: counting frames alone would only see the drift once a whole block
// had slipped.
//
// One thread writes and another one reads.
#pragma once
#include <atomic>
#include <cstdint>
#include <vector>

namespace jdsp {

class DriftBuffer {
public:
    // targetSeconds is the delay from recording to reading. It has to cover a
    // packet, a block and how late both threads may be. If it proves too short
    // it grows by itself, up to a quarter of a second.
    void prepare(double inputRate, double outputRate, double targetSeconds);
    // endTime: when the last of these frames was recorded, in seconds.
    void write(const float* stereo, unsigned frames, double endTime);
    // Always fills the block; false when there was not enough sound and the
    // block is silence, or the first part of it fades out.
    bool read(float* stereo, unsigned frames, double now);

    // Reader side: forgets what is held, while nobody plays it.
    void drain();

    double delaySeconds() const { return delay_; }
    double correctionPpm() const { return correction_ * 1e6; }
    unsigned underruns() const { return underruns_; }
    unsigned overruns() const { return overruns_; }
    bool primed() const { return primed_; }

private:
    std::vector<float> ring_, table_;
    uint64_t mask_ = 0;
    unsigned taps_ = 0;
    double inputRate_ = 48000, outputRate_ = 48000, target_ = 0; // frames of input
    std::atomic<uint64_t> written_{0};
    // Both change together; the counter is odd while they do.
    std::atomic<unsigned> stamp_{0};
    std::atomic<uint64_t> stampFrames_{0};
    std::atomic<double> stampTime_{0}, delay_{0};
    std::atomic<uint64_t> readIndex_{0};
    double fraction_ = 0, average_ = 0, integral_ = 0;
    std::atomic<double> correction_{0};
    std::atomic<unsigned> underruns_{0}, overruns_{0};
    std::atomic<bool> primed_{false};
    double ranOut_ = -1; // when it last ran out of sound
    float fade_ = 0;
};

} // namespace jdsp
