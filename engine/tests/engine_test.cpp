// Offline checks of the engine: every effect is run on known signals and its
// output measured. The printed numbers also serve to compare platforms.
#include "Engine.h"
#include "ParametricEq.h"
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <string>
#include <thread>
#include <vector>

using namespace jdsp;
namespace fs = std::filesystem;

static int failures = 0;
static std::string assets;
static auto lastCheck = std::chrono::steady_clock::now();

static void check(bool ok, const char* what, double got, const char* expected)
{
    auto now = std::chrono::steady_clock::now();
    std::printf("%s %-50s %10.3f  (%s) %.1fs\n", ok ? "ok  " : "FAIL", what, got, expected,
                std::chrono::duration<double>(now - lastCheck).count());
    std::fflush(stdout);
    lastCheck = now;
    if (!ok)
        failures++;
}

static Settings settings(std::initializer_list<std::pair<const char*, const char*>> kv)
{
    Settings s;
    s.set("limiter_threshold", "-0.1");
    for (auto& p : kv)
        s.set(p.first, p.second);
    return s;
}

static Settings everything()
{
    return settings({{"compander_enable", "true"}, {"bass_enable", "true"}, {"eq_enable", "true"},
                     {"reverb_enable", "true"}, {"stereowide_enable", "true"}, {"tube_enable", "true"},
                     {"bs2b_crossfeed_enable", "true"}, {"peq_enable", "true"}, {"peq_bands", "PEQ: 1000 3 1 0;"},
                     {"ddc_enable", "true"}, {"ddc_file", "DDC/mh750.vdc"},
                     {"convolver_enable", "true"}, {"convolver_file", "Convolver/Church.wav"},
                     {"liveprog_enable", "true"}, {"liveprog_file", "Liveprog/stereowide.eel"}});
}

struct Run {
    std::vector<float> out;
    std::vector<Event> events;
};

static Run run(const Settings& s, const std::vector<float>& in, double rate = 48000, unsigned block = 480)
{
    Run r;
    Engine e(assets, [&](const Event& ev) { if (ev.kind != EventKind::Log) r.events.push_back(ev); });
    e.apply(s);
    e.configure(rate, block);
    r.out = in;
    for (size_t i = 0; i + block * 2 <= in.size(); i += block * 2)
        e.process(&r.out[i], block);
    return r;
}

static std::vector<float> tone(double f, double seconds, double level, double rate = 48000, double right = 1)
{
    std::vector<float> v((size_t)(seconds * rate / 480) * 960);
    for (size_t i = 0; i < v.size() / 2; i++) {
        double x = level * std::sin(2 * 3.14159265358979 * f * i / rate);
        v[i * 2] = (float)x;
        v[i * 2 + 1] = (float)(x * right);
    }
    return v;
}

// Level of one frequency over the last half second, in dB against `level`.
static double gainAt(const std::vector<float>& v, double f, double level, double rate = 48000, int channel = 0)
{
    size_t n = (size_t)(rate / 2), start = v.size() / 2 - n;
    double re = 0, im = 0;
    for (size_t i = 0; i < n; i++) {
        double w = 0.5 - 0.5 * std::cos(2 * 3.14159265358979 * i / n);
        double a = 2 * 3.14159265358979 * f * i / rate;
        re += v[(start + i) * 2 + channel] * std::cos(a) * w;
        im += v[(start + i) * 2 + channel] * std::sin(a) * w;
    }
    return 20 * std::log10(4 * std::sqrt(re * re + im * im) / n / level + 1e-12);
}

static bool finite(const std::vector<float>& v)
{
    for (float x : v)
        if (!std::isfinite(x))
            return false;
    return true;
}

static double maxAbs(const std::vector<float>& v)
{
    double m = 0;
    for (float x : v)
        m = std::max(m, (double)std::fabs(x));
    return m;
}

static double measure(const Settings& s, double f, double level = 0.1, double rate = 48000)
{
    auto r = run(s, tone(f, 2, level, rate), rate, (unsigned)(rate / 100));
    if (!finite(r.out))
        return NAN;
    return gainAt(r.out, f, level, rate);
}

static bool near(double a, double b, double tolerance) { return std::fabs(a - b) <= tolerance; }

static void testCore()
{
    // Settings text.
    Settings t = Settings::parse("\xEF\xBB\xBF" "a=1\r\nb=x=y\\nz\\\\w\n#c=2\n");
    check(t.text("a") == "1" && t.text("b") == "x=y\nz\\w" && !t.has("#c"), "settings parse", t.values().size(), "2");
    check(Settings::parse(t.serialize()).values() == t.values(), "settings round trip", 1, "1");
    check(parseRateMap("{\"44100\":\"Convolver/a.wav\",\"48000\":\"b\"}").size() == 2, "rate map", 2, "2");

    double g = measure(settings({}), 1000);
    check(near(g, 0, 0.05), "flat, 1 kHz", g, "0 dB");
    g = measure(settings({{"output_postgain", "-6"}}), 1000);
    check(near(g, -6, 0.05), "post gain -6 dB", g, "-6 dB");
    g = measure(settings({{"powered_on", "false"}, {"output_postgain", "-6"}}), 1000);
    check(near(g, 0, 0.001), "powered off is untouched", g, "0 dB");

    auto loud = run(settings({{"limiter_threshold", "-6"}}), tone(1000, 1, 1.0));
    check(maxAbs(loud.out) < 0.502, "limiter at -6 dB, peak", maxAbs(loud.out), "< 0.502");

}

static void testEqualizers()
{
    double g = 0;
    // Equalizer: +6 dB at 1 kHz, each filter type.
    const char* bands = "25;40;63;100;160;250;400;630;1000;1600;2500;4000;6300;10000;16000;"
                        "0;0;0;0;0;0;0;0;6;0;0;0;0;0;0";
    for (int type = 0; type < 6; type++) {
        std::string number = std::to_string(type), name = "equalizer type " + number + ", 1 kHz";
        Settings s = settings({{"eq_enable", "true"}, {"eq_bands", bands}});
        s.set("eq_filter_type", number);
        g = measure(s, 1000);
        // The low-order IIR filters do not reach the whole gain of a lone band.
        check(near(g, 6, type == 1 ? 2.0 : 1.0), name.c_str(), g, "about +6 dB");
        g = measure(s, 100);
        check(near(g, 0, 0.4), "  same, 100 Hz", g, "0 dB");
    }

    // Parametric and graphic equalizers, alone and merged.
    Settings peq = settings({{"peq_enable", "true"}, {"peq_bands", "PEQ: 1000 6 1.41 0; 100 -4 0.7 1; "}, {"peq_preamp", "-3"}});
    g = measure(peq, 1000);
    check(near(g, 3, 0.3), "parametric +6 dB with -3 dB preamp", g, "+3 dB");
    g = measure(peq, 40);
    double shelf = bandResponseDb({100, -4, 0.7, 1}, 40) - 3;
    check(near(g, shelf, 0.4), "parametric low shelf, 40 Hz", g, std::to_string(shelf).c_str());
    double high = bandResponseDb({5000, 5, 0.7, 2}, 16000);
    check(near(high, 5, 0.3), "high shelf formula, 16 kHz", high, "+5 dB");
    Settings both = peq;
    both.set("geq_enable", "true");
    both.set("geq_nodes", "GraphicEQ: 20 -2; 20000 -2");
    g = measure(both, 1000);
    check(near(g, 1, 0.3), "parametric and graphic merged", g, "+1 dB");
    Settings geq = settings({{"geq_enable", "true"}, {"geq_nodes", "GraphicEQ: 20 0; 500 0; 1000 -8; 2000 0; 20000 0"}});
    g = measure(geq, 1000);
    check(near(g, -8, 0.8), "graphic -8 dB", g, "-8 dB");

}

static void testEffects()
{
    double g = 0;
    g = measure(settings({{"bass_enable", "true"}, {"bass_max_gain", "10"}}), 50, 0.02);
    check(g > 2, "bass boost, 50 Hz", g, "> +2 dB");
    g = measure(settings({{"tube_enable", "true"}, {"tube_drive", "6"}}), 1000, 0.02);
    check(std::isfinite(g) && std::fabs(g) < 12, "tube", g, "finite");
    for (int tf = 0; tf < 4; tf++) {
        Settings s = settings({{"compander_enable", "true"},
                               {"compander_response", "95;200;400;800;1600;3400;7500;0.5;0.5;0.5;0.5;0.5;0.5;0.5"}});
        s.set("compander_tftransforms", std::to_string(tf));
        g = measure(s, 1000);
        check(std::isfinite(g), ("compander, resolution " + std::to_string(tf)).c_str(), g, "finite");
    }

    // Stereo: a signal only on the left has to leak into the right channel.
    for (int mode = 0; mode < 6; mode++) {
        Settings s = settings({{"bs2b_crossfeed_enable", "true"}});
        s.set("bs2b_crossfeed_mode", std::to_string(mode));
        auto r = run(s, tone(300, 2, 0.1, 48000, 0));
        g = finite(r.out) ? gainAt(r.out, 300, 0.1, 48000, 1) : NAN;
        check(g > -40, ("crossfeed mode " + std::to_string(mode) + ", leak").c_str(), g, "> -40 dB");
    }
    {
        auto r = run(settings({{"stereowide_enable", "true"}, {"stereowide_mode", "75"}}), tone(1000, 2, 0.1, 48000, -1));
        g = gainAt(r.out, 1000, 0.1);
        check(finite(r.out) && g > 0.5, "stereo wide, side signal", g, "> 0.5 dB");
    }
    for (int preset : {0, 1, 2, 4, 5, 7, 8, 9, 11, 15, 16, 17, 18}) {
        Settings s = settings({{"reverb_enable", "true"}});
        s.set("reverb_preset", std::to_string(preset));
        std::vector<float> in = tone(500, 1, 0.1);
        std::fill(in.begin() + in.size() / 2, in.end(), 0.0f);
        auto r = run(s, in);
        double energy = 0;
        for (size_t i = r.out.size() / 2 + 960; i < r.out.size() / 2 + 960 * 10; i++)
            energy += r.out[i] * r.out[i];
        check(finite(r.out) && energy > 1e-9, ("reverb preset " + std::to_string(preset) + ", tail").c_str(),
              10 * std::log10(energy + 1e-30), "a tail");
    }

}

static void testFiles()
{
    double g = 0;
    // A file that is not there: the effect stays off and says so once.
    for (std::string kind : {"convolver", "ddc", "liveprog"}) {
        Settings s = settings({});
        s.set(kind + "_enable", "true");
        s.set(kind + "_file", "nowhere/none");
        auto r = run(s, tone(1000, 1, 0.05));
        bool ok = r.events.size() == 1 && r.events[0].kind == EventKind::FileMissing && r.events[0].file == "nowhere/none";
        check(ok && std::fabs(gainAt(r.out, 1000, 0.05)) < 0.01, (kind + ", missing file").c_str(), (double)r.events.size(), "1 message");
    }
    // Files of the library.
    for (auto& f : fs::directory_iterator(assets + "/DDC")) {
        std::string file = "DDC/" + f.path().filename().string();
        Settings s = settings({{"ddc_enable", "true"}});
        s.set("ddc_file", file);
        auto r = run(s, tone(1000, 1, 0.05));
        check(finite(r.out) && r.events.empty(), file.c_str(), gainAt(r.out, 1000, 0.05), "no error");
    }
    for (auto& f : fs::directory_iterator(assets + "/Convolver"))
        for (int mode = 0; mode < 3; mode++) {
            std::string file = "Convolver/" + f.path().filename().string();
            Settings s = settings({{"convolver_enable", "true"}});
            s.set("convolver_file", file);
            s.set("convolver_mode", std::to_string(mode));
            auto r = run(s, tone(1000, 1, 0.05));
            bool ok = finite(r.out) && r.events.size() == 1 && r.events[0].kind == EventKind::ConvolverInfo;
            check(ok, (file + " mode " + std::to_string(mode)).c_str(), gainAt(r.out, 1000, 0.05), "loaded");
        }
    {
        // Mono response, minimum phase: it used to write before a heap block.
        // The name also covers paths outside of the ANSI code page.
        fs::path dir = fs::temp_directory_path() / fs::u8path(u8"jdsp_prueba_\u00f1_\u97f3");
        fs::create_directories(dir);
        fs::path wav = dir / "mono.WAV";
        std::ofstream o(wav, std::ios::binary);
        auto u32 = [&](unsigned v) { o.write((const char*)&v, 4); };
        auto u16 = [&](unsigned short v) { o.write((const char*)&v, 2); };
        const unsigned n = 512; // the impulse is far from both ends, for the converter
        o << "RIFF"; u32(36 + n * 2); o << "WAVEfmt "; u32(16); u16(1); u16(1); u32(48000); u32(96000); u16(2); u16(16);
        o << "data"; u32(n * 2);
        for (unsigned i = 0; i < n; i++)
            u16(i == 256 ? 16384 : 0);
        o.close();
        for (int mode = 0; mode < 3; mode++) {
            Settings s = settings({{"convolver_enable", "true"}});
            s.set("convolver_file", wav.u8string());
            s.set("convolver_mode", std::to_string(mode));
            auto r = run(s, tone(1000, 1, 0.1));
            g = gainAt(r.out, 1000, 0.1);
            check(near(g, -6.02, 0.1), ("mono response mode " + std::to_string(mode)).c_str(), g, "-6 dB");
            // The response has to be converted to the rate of the device.
            for (double rate : {32000.0, 44100.0, 88200.0}) {
                auto other = run(s, tone(1000, 1, 0.1, rate), rate, (unsigned)(rate / 100));
                g = gainAt(other.out, 1000, 0.1, rate);
                check(finite(other.out) && near(g, -6.02, 0.2),
                      ("  same, converted to " + std::to_string((int)rate)).c_str(), g, "-6 dB");
            }
        }
        fs::remove_all(dir);
    }
}

static void testLiveprog()
{
    double g = 0;
    int scripts = 0;
    for (auto& f : fs::directory_iterator(assets + "/Liveprog")) {
        std::string file = "Liveprog/" + f.path().filename().string();
        Settings s = settings({{"liveprog_enable", "true"}});
        s.set("liveprog_file", file);
        auto r = run(s, tone(1000, 1, 0.05));
        int code = 0;
        std::string error;
        for (auto& e : r.events)
            if (e.kind == EventKind::LiveprogResult) {
                code = e.code;
                error = e.text;
            }
        check(code > 0 && finite(r.out), file.c_str(), gainAt(r.out, 1000, 0.05), error.empty() ? "compiles" : error.c_str());
        scripts++;
    }
    check(scripts == 40, "liveprog scripts", scripts, "40");
    {
        fs::path bad = fs::temp_directory_path() / "jdsp_bad.eel";
        std::ofstream(bad) << "@init\nx = (1;\n@sample\nspl0 = x;\n";
        Settings s = settings({{"liveprog_enable", "true"}});
        s.set("liveprog_file", bad.u8string());
        auto r = run(s, tone(1000, 1, 0.1));
        bool reported = r.events.size() == 1 && r.events[0].code <= 0 && !r.events[0].text.empty();
        check(reported && near(gainAt(r.out, 1000, 0.1), 0, 0.1), "script with an error is reported", reported, "1");
        fs::remove(bad);
    }

}

static void testRates()
{
    double g = 0;
    // Stream formats of Windows devices, from a hands-free headset upwards.
    for (double rate : {8000.0, 16000.0, 22050.0, 24000.0, 32000.0, 44100.0, 88200.0, 96000.0, 176400.0, 192000.0, 384000.0}) {
        std::string name = "rate " + std::to_string((int)rate);
        g = measure(settings({{"output_postgain", "-3"}}), 1000, 0.1, rate);
        check(near(g, -3, 0.1), name.c_str(), g, "-3 dB");
        auto r = run(everything(), tone(1000, 1, 0.1, rate), rate, (unsigned)(rate / 100));
        check(finite(r.out) && maxAbs(r.out) > 0.001 && maxAbs(r.out) < 1.0, "  all effects on, peak", maxAbs(r.out), "0.001 to 1");
    }
    // Blocks that are not 10 ms, as low-latency drivers use.
    for (unsigned block : {64u, 128u, 144u, 441u, 1056u, 4800u}) {
        auto r = run(everything(), tone(1000, 1, 0.1), 48000, block);
        check(finite(r.out) && maxAbs(r.out) > 0.001 && maxAbs(r.out) < 1.0,
              ("block " + std::to_string(block) + ", all effects on, peak").c_str(), maxAbs(r.out), "0.001 to 1");
    }
}

static void testStress()
{
    // Everything on, parameters moving while another thread processes.
    {
        Engine e(assets);
        e.configure(48000, 480);
        std::atomic<bool> stop{false};
        std::atomic<int> blocks{0};
        std::atomic<bool> clean{true};
        std::thread audio([&] {
            auto in = tone(440, 1, 0.2);
            auto next = std::chrono::steady_clock::now();
            while (!stop) {
                std::vector<float> b(in.begin(), in.begin() + 960);
                e.process(b.data(), 480);
                clean = clean && finite(b);
                blocks++;
                next += std::chrono::milliseconds(2); // five times faster than real time
                std::this_thread::sleep_until(next);
            }
        });
        for (int i = 0; i < 150; i++) {
            Settings s = everything();
            s.set("compander_granularity", std::to_string(i % 5));
            s.set("compander_tftransforms", std::to_string(i % 4));
            s.set("eq_filter_type", std::to_string(i % 6));
            s.set("bs2b_crossfeed_mode", std::to_string(i % 6));
            s.set("bass_max_gain", std::to_string(3 + i % 12));
            s.set("peq_bands", "PEQ: 1000 " + std::to_string(i % 10) + " 1 0;");
            s.set("powered_on", i % 20 == 19 ? "false" : "true");
            if (i % 30 == 29)
                e.configure(i % 60 == 29 ? 44100 : 48000, 480);
            e.apply(s);
        }
        stop = true;
        audio.join();
        check(clean && blocks > 0, "changes while processing, blocks", blocks, "no NaN, no crash");
        std::printf("     skipped blocks: %u of %d\n", e.skippedBlocks(), blocks.load());

        std::vector<float> b(960);
        auto t0 = std::chrono::steady_clock::now();
        double worst = 0;
        for (int i = 0; i < 1000; i++) {
            auto a = std::chrono::steady_clock::now();
            e.process(b.data(), 480);
            worst = std::max(worst, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - a).count());
        }
        double load = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() / 10 * 100;
        std::printf("     all effects on: %.1f %% of one core, worst block %.2f ms of 10\n", load, worst);
    }
}

// Two engines in one process, as the audio service has with two outputs.
static void testEngines()
{
    fs::path script = fs::temp_directory_path() / "jdsp_print.eel";
    auto write = [&](const char* word) {
        std::ofstream(script) << "@init\nprintf(\"" << word << "\\n\");\n@sample\nspl0 = spl0;\n";
    };
    write("first");
    Settings s = settings({{"liveprog_enable", "true"}});
    s.set("liveprog_file", script.u8string());
    int a = 0, b = 0;
    auto count = [](int& n) {
        return [&n](const Event& e) { n += e.kind == EventKind::LiveprogOutput; };
    };
    std::vector<float> block(960, 0.0f);
    {
        Engine first(assets, count(a));
        first.configure(48000, 480);
        {
            Engine second(assets, count(b));
            second.configure(48000, 480);
            first.apply(s);
            first.process(block.data(), 480);
            check(a > 0 && b == 0, "script output reaches its own engine", a, "> 0, none in the other");
        }
        a = 0;
        write("second time");
        first.apply(s);
        first.process(block.data(), 480);
        check(a > 0, "and still does after the other engine closed", a, "> 0");
    }
    fs::remove(script);
}

// Last group: it cannot be undone.
static void testConfined()
{
    fs::path root = fs::temp_directory_path() / "jdsp_confined";
    fs::create_directories(root / "Liveprog");
    std::ofstream(root / "Liveprog" / "disk.eel") << "@init\nx = 0;\n@sample\nx ? ls(0);\nspl0 = spl0;\n";
    const std::string wav = fs::absolute(fs::path(assets) / "Convolver" / "Church.wav").u8string();
    auto result = [&](bool script) {
        Settings s = script ? settings({{"liveprog_enable", "true"}, {"liveprog_file", "Liveprog/disk.eel"}})
                            : settings({{"convolver_enable", "true"}});
        if (!script)
            s.set("convolver_file", wav);
        int good = 0;
        Engine e(root.u8string(), [&](const Event& v) {
            if (v.kind == EventKind::LiveprogResult)
                good = v.code > 0;
            if (v.kind == EventKind::ConvolverInfo)
                good = 1;
        });
        e.configure(48000, 480);
        e.apply(s);
        return good;
    };
    int script = result(true), file = result(false);
    check(script == 1 && file == 1, "before: disk functions and outside files work", script + file, "2");
    confineToLibrary();
    script = result(true);
    file = result(false);
    check(script == 0, "confined: a script cannot use disk functions", script, "0");
    check(file == 0, "confined: files outside of the library are refused", file, "0");
    fs::remove_all(root);
}

// engine_test [assets] [group...]; without groups, all of them.
int main(int argc, char** argv)
{
    assets = argc > 1 ? argv[1] : "assets";
    const std::pair<const char*, void (*)()> groups[] = {
        {"core", testCore}, {"equalizers", testEqualizers}, {"effects", testEffects}, {"files", testFiles},
        {"liveprog", testLiveprog}, {"rates", testRates}, {"stress", testStress},
        {"engines", testEngines}, {"confined", testConfined}};
    for (auto& group : groups) {
        bool wanted = argc <= 2;
        for (int i = 2; i < argc; i++)
            wanted = wanted || !std::strcmp(argv[i], group.first);
        if (wanted)
            group.second();
    }
    std::printf("%s: %d failures\n", failures ? "FAILED" : "PASSED", failures);
    return failures != 0;
}
