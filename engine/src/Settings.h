// Settings shared by the app and the audio effect: flat key=value text, with
// the preference keys of RootlessJamesDSP so presets can be exchanged.
#pragma once
#include <map>
#include <string>
#include <vector>

namespace jdsp {

class Settings {
public:
    static Settings parse(const std::string& text);
    std::string serialize() const;

    bool has(const std::string& key) const { return values_.count(key) != 0; }
    std::string text(const std::string& key, const std::string& fallback = {}) const;
    double number(const std::string& key, double fallback) const;
    int integer(const std::string& key, int fallback) const;
    bool flag(const std::string& key, bool fallback) const;
    void set(const std::string& key, const std::string& value) { values_[key] = value; }
    void erase(const std::string& key) { values_.erase(key); }
    const std::map<std::string, std::string>& values() const { return values_; }

private:
    std::map<std::string, std::string> values_;
};

// Locale independent, unlike strtod(): the audio service may use any locale.
bool parseNumber(const std::string& text, double& value);
std::vector<double> parseNumberList(const std::string& text, char separator = ';');
std::map<int, std::string> parseRateMap(const std::string& json);

} // namespace jdsp
