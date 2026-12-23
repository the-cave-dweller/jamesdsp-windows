// Two simulated sound cards with different clocks, late packets and a reader
// that wakes up late.
#include "DriftBuffer.h"
#include <cmath>
#include <cstdio>
#include <random>
#include <vector>

static int failures = 0;

static void simulate(double inRate, double outRate, double ppm, double seconds, bool jitter)
{
    jdsp::DriftBuffer buffer;
    const double target = 0.04;
    buffer.prepare(inRate, outRate, target);
    const unsigned inBlock = (unsigned)(inRate / 100), outBlock = (unsigned)(outRate / 100);
    const double realIn = inRate * (1 + ppm * 1e-6), f = 1000;
    std::mt19937 random(1);
    std::uniform_real_distribution<double> late(0, jitter ? 0.012 : 0), wake(0, jitter ? 0.001 : 0);
    double nextIn = inBlock / realIn, arrival = nextIn, nextOut = 0.0031;
    uint64_t produced = 0;
    std::vector<float> in(inBlock * 2), out(outBlock * 2), tail;
    while (nextOut < seconds) {
        if (arrival <= nextOut) {
            for (unsigned i = 0; i < inBlock; i++, produced++) {
                double phase = std::fmod(f * (double)produced / inRate, 1.0);
                in[i * 2] = (float)(0.5 * std::sin(2 * M_PI * phase));
                in[i * 2 + 1] = -in[i * 2];
            }
            buffer.write(in.data(), inBlock, nextIn);
            nextIn += inBlock / realIn;
            arrival = std::max(arrival, nextIn + late(random));
        } else {
            buffer.read(out.data(), outBlock, nextOut + wake(random));
            if (nextOut > seconds - 1)
                tail.insert(tail.end(), out.begin(), out.end());
            nextOut += outBlock / outRate;
        }
    }
    // Noise against the best sine of the frequency that comes out.
    double best = 1e9;
    const size_t n = tail.size() / 2;
    double centre = f * (1 + ppm * 1e-6);
    // Search in ever finer steps: a wrong frequency would count as noise.
    for (double range = 0.4; range > 1e-6; range /= 8) {
        double from = centre;
        for (int k = -10; k <= 10; k++) {
            double w = 2 * M_PI * (from + range * k / 10) / outRate, ss = 0, cc = 0, sc = 0, xs = 0, xc = 0, xx = 0;
            for (size_t i = 0; i < n; i++) {
                double s = std::sin(w * i), c = std::cos(w * i), x = tail[i * 2];
                ss += s * s; cc += c * c; sc += s * c; xs += x * s; xc += x * c; xx += x * x;
            }
            double d = ss * cc - sc * sc, a = (xs * cc - xc * sc) / d, b = (xc * ss - xs * sc) / d;
            double noise = std::max(1e-12, (xx - a * xs - b * xc) / xx);
            if (noise < best) {
                best = noise;
                centre = from + range * k / 10;
            }
        }
    }
    double snr = -10 * std::log10(best);
    bool ok = buffer.underruns() == 0 && buffer.overruns() == 0 && std::fabs(buffer.delaySeconds() - target) < 0.003
           && std::fabs(buffer.correctionPpm() - ppm) < (jitter ? 40 : 15) && snr > (jitter ? 50 : 75);
    std::printf("%s %6.0f -> %6.0f  %+5.0f ppm%s: correction %+7.1f ppm, held %5.1f ms, underruns %u, noise -%.0f dB\n",
                ok ? "ok  " : "FAIL", inRate, outRate, ppm, jitter ? " bursts" : "       ", buffer.correctionPpm(),
                buffer.delaySeconds() * 1000, buffer.underruns(), snr);
    failures += !ok;
}

int main()
{
    for (bool jitter : {false, true}) {
        simulate(48000, 48000, 0, 60, jitter);
        simulate(48000, 48000, 300, 90, jitter);
        simulate(48000, 48000, -300, 90, jitter);
        simulate(44100, 48000, 100, 60, jitter);
        simulate(48000, 44100, -100, 60, jitter);
        simulate(192000, 48000, 50, 60, jitter);
        simulate(48000, 192000, 50, 60, jitter);
    }
    // The source stops, then plays again.
    jdsp::DriftBuffer b;
    b.prepare(48000, 48000, 0.04);
    std::vector<float> in(960, 0.5f), out(960);
    float jump = 0, last = 0;
    bool sounded = false, silent = false;
    for (int i = 0; i < 300; i++) {
        if (i < 100 || i > 200)
            b.write(in.data(), 480, i * 0.01);
        b.read(out.data(), 480, i * 0.01 + 0.003);
        for (int k = 0; k < 480; k++) {
            jump = std::max(jump, std::fabs(out[k * 2] - last));
            last = out[k * 2];
        }
        if (i == 150)
            silent = std::fabs(last) < 1e-3f;
        if (i == 299)
            sounded = std::fabs(last - 0.5f) < 0.01f;
    }
    bool ok = sounded && silent && jump < 0.02f && b.underruns() == 1;
    std::printf("%s stop and play again: largest step %.4f, underruns %u\n", ok ? "ok  " : "FAIL", jump, b.underruns());
    failures += !ok;
    std::printf("%s: %d failures\n", failures ? "FAILED" : "PASSED", failures);
    return failures != 0;
}
