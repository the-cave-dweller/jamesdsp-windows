// Parametric equalizer, port of BiquadUtils and ParametricEqBandList of
// RootlessJamesDSP: the bands become a magnitude curve that the arbitrary
// response equalizer of the engine runs, merged with the graphic EQ.
#pragma once
#include <string>
#include <vector>

namespace jdsp {

struct ParametricBand {
    double frequency, gain, q;
    int type; // 0 peaking, 1 low shelf, 2 high shelf
};

std::vector<ParametricBand> parseParametricBands(const std::string& text); // "PEQ: f gain q type; ..."
double bandResponseDb(const ParametricBand& band, double frequency, double sampleRate = 48000.0);

// Returns the "GraphicEQ: ..." string for the engine, or empty when nothing is active.
std::string combineEqualizers(bool graphicOn, const std::string& graphic,
                              bool parametricOn, const std::string& parametric, double preampDb);

} // namespace jdsp
