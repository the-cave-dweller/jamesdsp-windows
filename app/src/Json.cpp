#include "Json.h"
#include <charconv>
#include <cmath>
#include <cstdint>

namespace {

void quote(const std::string& s, std::string& out)
{
    out += '"';
    for (unsigned char c : s) {
        if (c == '"' || c == '\\') {
            out += '\\';
            out += (char)c;
        } else if (c < 0x20) {
            const char* hex = "0123456789abcdef";
            out += "\\u00";
            out += hex[c >> 4];
            out += hex[c & 15];
        } else {
            out += (char)c;
        }
    }
    out += '"';
}

void utf8(uint32_t c, std::string& out)
{
    if (c < 0x80) {
        out += (char)c;
    } else if (c < 0x800) {
        out += (char)(0xC0 | c >> 6);
        out += (char)(0x80 | (c & 63));
    } else if (c < 0x10000) {
        out += (char)(0xE0 | c >> 12);
        out += (char)(0x80 | (c >> 6 & 63));
        out += (char)(0x80 | (c & 63));
    } else {
        out += (char)(0xF0 | c >> 18);
        out += (char)(0x80 | (c >> 12 & 63));
        out += (char)(0x80 | (c >> 6 & 63));
        out += (char)(0x80 | (c & 63));
    }
}

struct Reader {
    const char* p;
    const char* end;
    int depth = 0;

    void space() { while (p < end && (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r')) p++; }
    bool take(char c) { space(); if (p < end && *p == c) { p++; return true; } return false; }
    bool word(const char* w)
    {
        const char* q = p;
        for (; *w; w++, q++)
            if (q >= end || *q != *w)
                return false;
        p = q;
        return true;
    }
    bool hex4(uint32_t& v)
    {
        v = 0;
        if (end - p < 4)
            return false;
        auto r = std::from_chars(p, p + 4, v, 16);
        if (r.ptr != p + 4)
            return false;
        p += 4;
        return true;
    }
    bool string(std::string& out)
    {
        if (!take('"'))
            return false;
        while (p < end && *p != '"') {
            if (*p != '\\') {
                out += *p++;
                continue;
            }
            if (++p >= end)
                return false;
            char c = *p++;
            switch (c) {
            case 'n': out += '\n'; break;
            case 't': out += '\t'; break;
            case 'r': out += '\r'; break;
            case 'b': out += '\b'; break;
            case 'f': out += '\f'; break;
            case 'u': {
                uint32_t v, low;
                if (!hex4(v))
                    return false;
                if (v >= 0xD800 && v < 0xDC00) {
                    if (word("\\u") && hex4(low) && low >= 0xDC00 && low < 0xE000)
                        v = 0x10000 + ((v - 0xD800) << 10) + (low - 0xDC00);
                    else
                        v = 0xFFFD;
                } else if (v >= 0xDC00 && v < 0xE000) {
                    v = 0xFFFD;
                }
                utf8(v, out);
                break;
            }
            default: out += c;
            }
        }
        return p < end && *p++ == '"';
    }
    bool value(Json& out)
    {
        space();
        if (p >= end || depth > 32)
            return false;
        if (*p == '"') {
            std::string s;
            if (!string(s))
                return false;
            out = Json(std::move(s));
            return true;
        }
        if (*p == '{') {
            p++;
            depth++;
            out = Json::object();
            if (!take('}')) {
                do {
                    std::string key;
                    Json v;
                    space();
                    if (!string(key) || !take(':') || !value(v))
                        return false;
                    out.set(key, std::move(v));
                } while (take(','));
                if (!take('}'))
                    return false;
            }
            depth--;
            return true;
        }
        if (*p == '[') {
            p++;
            depth++;
            out = Json::array();
            if (!take(']')) {
                do {
                    Json v;
                    if (!value(v))
                        return false;
                    out.add(std::move(v));
                } while (take(','));
                if (!take(']'))
                    return false;
            }
            depth--;
            return true;
        }
        if (word("true")) { out = Json(true); return true; }
        if (word("false")) { out = Json(false); return true; }
        if (word("null")) { out = Json(); return true; }
        double n;
        auto r = std::from_chars(p, end, n);
        if (r.ec != std::errc())
            return false;
        p = r.ptr;
        out = Json(n);
        return true;
    }
};

const Json kNull;

} // namespace

const Json& Json::operator[](const char* key) const
{
    auto it = members_.find(key);
    return it == members_.end() ? kNull : it->second;
}

bool Json::parse(const std::string& text, Json& out)
{
    Reader r{text.data(), text.data() + text.size()};
    if (!r.value(out))
        return false;
    r.space();
    return r.p == r.end;
}

void Json::write(std::string& out) const
{
    switch (type_) {
    case Type::Null: out += "null"; break;
    case Type::Bool: out += number_ != 0 ? "true" : "false"; break;
    case Type::Number: {
        char b[40];
        if (!std::isfinite(number_)) {
            out += "null";
            break;
        }
        auto r = std::to_chars(b, b + sizeof(b), number_);
        out.append(b, r.ptr);
        break;
    }
    case Type::String: quote(text_, out); break;
    case Type::Array: {
        out += '[';
        for (size_t i = 0; i < items_.size(); i++) {
            if (i)
                out += ',';
            items_[i].write(out);
        }
        out += ']';
        break;
    }
    case Type::Object: {
        out += '{';
        bool first = true;
        for (auto& m : members_) {
            if (!first)
                out += ',';
            first = false;
            quote(m.first, out);
            out += ':';
            m.second.write(out);
        }
        out += '}';
        break;
    }
    }
}

std::string Json::dump() const
{
    std::string s;
    write(s);
    return s;
}
