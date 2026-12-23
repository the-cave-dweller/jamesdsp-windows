// The engine is stereo. This feeds it from a stream with any channel count.
#pragma once
#include "Engine.h"
#include <cstring>
#include <vector>

namespace jdsp {

class ChannelMap {
public:
    void prepare(unsigned maxFrames) { scratch_.assign((size_t)maxFrames * 2, 0.0f); }

    // in and out may be the same buffer. Mono is played on both sides and
    // averaged; with more than two channels the front pair is processed and the
    // rest is copied.
    void process(Engine& engine, const float* in, float* out, unsigned frames, unsigned channels)
    {
        if (channels == 2) {
            if (in != out)
                std::memcpy(out, in, sizeof(float) * 2 * frames);
            engine.process(out, frames);
            return;
        }
        if (in != out)
            std::memcpy(out, in, sizeof(float) * channels * frames);
        if (channels == 0 || scratch_.size() < (size_t)frames * 2)
            return;
        const unsigned right = channels > 1 ? 1 : 0;
        for (unsigned i = 0; i < frames; i++) {
            scratch_[i * 2] = in[i * channels];
            scratch_[i * 2 + 1] = in[i * channels + right];
        }
        engine.process(scratch_.data(), frames);
        for (unsigned i = 0; i < frames; i++) {
            if (channels == 1) {
                out[i] = 0.5f * (scratch_[i * 2] + scratch_[i * 2 + 1]);
            } else {
                out[i * channels] = scratch_[i * 2];
                out[i * channels + 1] = scratch_[i * 2 + 1];
            }
        }
    }

private:
    std::vector<float> scratch_;
};

} // namespace jdsp
