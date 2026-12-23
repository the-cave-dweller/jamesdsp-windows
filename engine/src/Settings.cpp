#include "Settings.h"
#include <charconv>
#include <cstdio>
#include <cstdlib>

namespace jdsp {

namespace {

std::string trimmed(const std::string& s)
{
    const char* blank = " \t\r\n";
    size_t a = s.find_first_not_of(blank);
    if (a == std::string::npos)
        return {};
    return s.substr(a, s.find_last_not_of(blank) - a + 1);
}

std::string escaped(const std::string& s)
{
    std::string out;
    for (char c : s) {
        if (c == '\\') out += "\\\\";
        else if (c == '\n') out += "\\n";
        else if (c != '\r') out += c;
    }
    return out;
}

std::string unescaped(const std::string& s)
{
    std::string out;
    for (size_t i = 0; i < s.size(); i++) {
        if (s[i] == '\\' && i + 1 < s.size()) {
            i++;
            out += s[i] == 'n' ? '\n' : s[i];
        } else {
            out += s[i];
        }
    }
    return out;
}

} // namespace

bool parseNumber(const std::string& text, double& value)
{
    std::string t = trimmed(text);
    const char* first = t.data();
    const char* last = first + t.size();
    if (first != last && *first == '+')
        first++;
    double parsed = 0;
    auto r = std::from_chars(first, last, parsed);
    if (first == last || r.ec != std::errc() || r.ptr != last || parsed != parsed)
        return false;
    value = parsed;
    return true;
}

std::vector<double> parseNumberList(const std::string& text, char separator)
{
    std::vector<double> out;
    size_t from = 0;
    while (from <= text.size()) {
        size_t to = text.find(separator, from);
        if (to == std::string::npos)
            to = text.size();
        std::string item = trimmed(text.substr(from, to - from));
        double v = 0;
        if (!item.empty()) {
            if (!parseNumber(item, v))
                return {};
            out.push_back(v);
        }
        from = to + 1;
    }
    return out;
}

// {"44100":"Convolver/a.wav","48000":"Convolver/b.wav"}
std::map<int, std::string> parseRateMap(const std::string& json)
{
    std::map<int, std::string> out;
    std::vector<std::string> strings;
    for (size_t i = 0; i < json.size(); i++) {
        if (json[i] != '"')
            continue;
        std::string s;
        for (i++; i < json.size() && json[i] != '"'; i++) {
            if (json[i] == '\\' && i + 1 < json.size())
                i++;
            s += json[i];
        }
        strings.push_back(s);
    }
    for (size_t i = 0; i + 1 < strings.size(); i += 2) {
        int rate = std::atoi(strings[i].c_str());
        if (rate > 0 && rate <= 192000 && !strings[i + 1].empty())
            out[rate] = strings[i + 1];
    }
    return out;
}

Settings Settings::parse(const std::string& text)
{
    Settings s;
    size_t from = 0;
    if (text.compare(0, 3, "\xEF\xBB\xBF") == 0)
        from = 3;
    while (from < text.size()) {
        size_t to = text.find('\n', from);
        if (to == std::string::npos)
            to = text.size();
        std::string line = text.substr(from, to - from);
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        size_t eq = line.find('=');
        if (!line.empty() && line[0] != '#' && eq != std::string::npos && eq > 0)
            s.values_[trimmed(line.substr(0, eq))] = unescaped(line.substr(eq + 1));
        from = to + 1;
    }
    return s;
}

std::string Settings::serialize() const
{
    std::string out;
    for (const auto& kv : values_)
        out += kv.first + "=" + escaped(kv.second) + "\n";
    return out;
}

std::string Settings::text(const std::string& key, const std::string& fallback) const
{
    auto it = values_.find(key);
    return it == values_.end() ? fallback : it->second;
}

double Settings::number(const std::string& key, double fallback) const
{
    double v = fallback;
    auto it = values_.find(key);
    return it != values_.end() && parseNumber(it->second, v) ? v : fallback;
}

int Settings::integer(const std::string& key, int fallback) const
{
    double v = number(key, fallback);
    return v > 2e9 || v < -2e9 ? fallback : (int)v;
}

bool Settings::flag(const std::string& key, bool fallback) const
{
    auto it = values_.find(key);
    if (it == values_.end())
        return fallback;
    return it->second == "true" || it->second == "1";
}

} // namespace jdsp
