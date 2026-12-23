// Just enough JSON to talk with the interface.
#pragma once
#include <map>
#include <string>
#include <utility>
#include <vector>

class Json {
public:
    enum class Type { Null, Bool, Number, String, Array, Object };
    Json() = default;
    Json(bool b) : type_(Type::Bool), number_(b) {}
    Json(double n) : type_(Type::Number), number_(n) {}
    Json(int n) : Json((double)n) {}
    Json(unsigned n) : Json((double)n) {}
    Json(size_t n) : Json((double)n) {}
    Json(long n) : Json((double)n) {}
    Json(std::string s) : type_(Type::String), text_(std::move(s)) {}
    Json(const char* s) : Json(std::string(s)) {}
    static Json array() { Json j; j.type_ = Type::Array; return j; }
    static Json object() { Json j; j.type_ = Type::Object; return j; }

    // Text is UTF-8. A bad document gives false.
    static bool parse(const std::string& text, Json& out);
    std::string dump() const;

    Type type() const { return type_; }
    bool isNull() const { return type_ == Type::Null; }
    bool boolean() const { return (type_ == Type::Bool || type_ == Type::Number) && number_ != 0; }
    double number(double fallback = 0) const { return type_ == Type::Number ? number_ : fallback; }
    const std::string& text() const { return text_; } // empty unless it is a string
    const std::vector<Json>& items() const { return items_; }
    const std::map<std::string, Json>& members() const { return members_; }
    const Json& operator[](const char* key) const; // Null when missing
    Json& set(const std::string& key, Json value) { type_ = Type::Object; members_[key] = std::move(value); return *this; }
    Json& add(Json value) { type_ = Type::Array; items_.push_back(std::move(value)); return *this; }

private:
    void write(std::string& out) const;
    Type type_ = Type::Null;
    double number_ = 0;
    std::string text_;
    std::vector<Json> items_;
    std::map<std::string, Json> members_;
};
