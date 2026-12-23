#include "ParametricEq.h"
#include "Settings.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace jdsp {

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr int kPoints = 512;

using Node = std::pair<double, double>;

std::vector<std::vector<double>> parseTuples(std::string text, const std::string& prefix)
{
    size_t at = text.find(prefix);
    if (at != std::string::npos)
        text.erase(at, prefix.size());
    std::replace(text.begin(), text.end(), '\n', ' ');
    std::vector<std::vector<double>> out;
    size_t from = 0;
    while (from < text.size()) {
        size_t to = text.find(';', from);
        if (to == std::string::npos)
            to = text.size();
        std::vector<double> tuple;
        std::string word;
        bool good = true;
        for (size_t i = from; i <= to; i++) {
            char c = i < to ? text[i] : ' ';
            if (c != ' ' && c != '\t' && c != '\r') {
                word += c;
            } else if (!word.empty()) {
                double v = 0;
                good = parseNumber(word, v) && good;
                tuple.push_back(v);
                word.clear();
            }
        }
        if (good && !tuple.empty())
            out.push_back(tuple);
        from = to + 1;
    }
    return out;
}

double interpolate(const std::vector<Node>& nodes, double f)
{
    if (nodes.empty())
        return 0;
    if (f <= nodes.front().first)
        return nodes.front().second;
    if (f >= nodes.back().first)
        return nodes.back().second;
    for (size_t i = 0; i + 1 < nodes.size(); i++) {
        const Node &a = nodes[i], &b = nodes[i + 1];
        if (f < a.first || f > b.first)
            continue;
        if (b.first <= a.first || a.first <= 0)
            return a.second;
        double t = (std::log(f) - std::log(a.first)) / (std::log(b.first) - std::log(a.first));
        return a.second + t * (b.second - a.second);
    }
    return 0;
}

} // namespace

std::vector<ParametricBand> parseParametricBands(const std::string& text)
{
    std::vector<ParametricBand> bands;
    for (const auto& t : parseTuples(text, "PEQ:")) {
        if (t.size() < 4 || t[0] <= 0 || t[2] <= 0)
            continue;
        int type = (int)t[3];
        bands.push_back({t[0], t[1], t[2], type < 0 || type > 2 ? 0 : type});
    }
    return bands;
}

// Robert Bristow-Johnson's Audio EQ Cookbook.
double bandResponseDb(const ParametricBand& band, double frequency, double fs)
{
    const double A = std::pow(10.0, band.gain / 40.0);
    const double w0 = 2.0 * kPi * band.frequency / fs;
    const double c = std::cos(w0), alpha = std::sin(w0) / (2.0 * band.q);
    double b0, b1, b2, a0, a1, a2;
    if (band.type == 0) {
        b0 = 1 + alpha * A; b1 = -2 * c; b2 = 1 - alpha * A;
        a0 = 1 + alpha / A; a1 = -2 * c; a2 = 1 - alpha / A;
    } else {
        const double s = band.type == 1 ? 1.0 : -1.0; // the high shelf mirrors the low one
        const double k = 2 * std::sqrt(A) * alpha;
        b0 = A * ((A + 1) - s * (A - 1) * c + k);
        b1 = s * 2 * A * ((A - 1) - s * (A + 1) * c);
        b2 = A * ((A + 1) - s * (A - 1) * c - k);
        a0 = (A + 1) + s * (A - 1) * c + k;
        a1 = -s * 2 * ((A - 1) + s * (A + 1) * c);
        a2 = (A + 1) + s * (A - 1) * c - k;
    }
    const double w = 2.0 * kPi * frequency / fs;
    const double c1 = std::cos(w), c2 = std::cos(2 * w), s1 = std::sin(w), s2 = std::sin(2 * w);
    const double nr = b0 + b1 * c1 + b2 * c2, ni = b1 * s1 + b2 * s2;
    const double dr = a0 + a1 * c1 + a2 * c2, di = a1 * s1 + a2 * s2;
    const double num = nr * nr + ni * ni, den = dr * dr + di * di;
    return den > 0 && num > 0 ? 10.0 * std::log10(num / den) : 0.0;
}

std::string combineEqualizers(bool graphicOn, const std::string& graphic,
                              bool parametricOn, const std::string& parametric, double preampDb)
{
    std::vector<Node> nodes;
    if (graphicOn) {
        for (const auto& t : parseTuples(graphic, "GraphicEQ:"))
            if (t.size() >= 2)
                nodes.push_back({t[0], t[1]});
        std::sort(nodes.begin(), nodes.end());
    }
    std::vector<ParametricBand> bands;
    if (parametricOn)
        bands = parseParametricBands(parametric);
    if (nodes.empty() && bands.empty())
        return {};

    std::string out = "GraphicEQ: ";
    char item[64];
    if (bands.empty()) {
        for (const Node& n : nodes) {
            std::snprintf(item, sizeof item, "%.2f %.6f; ", n.first, n.second);
            out += item;
        }
        return out;
    }
    for (int i = 0; i < kPoints; i++) {
        double f = 20.0 * std::pow(1000.0, i / (kPoints - 1.0));
        double gain = preampDb + interpolate(nodes, f);
        for (const auto& b : bands)
            gain += bandResponseDb(b, f);
        std::snprintf(item, sizeof item, "%.2f %.6f; ", f, gain);
        out += item;
    }
    return out;
}

} // namespace jdsp
