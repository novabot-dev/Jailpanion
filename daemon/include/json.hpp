#ifndef JAILPANION_JSON_HPP
#define JAILPANION_JSON_HPP

#include <cerrno>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace jailpanion {

class Json {
public:
    enum class Type { Null, Bool, Number, String, Array, Object };

    Json() : type_(Type::Null), num_(0.0), bool_(false) {}
    Json(std::nullptr_t) : type_(Type::Null), num_(0.0), bool_(false) {}
    Json(bool v) : type_(Type::Bool), num_(0.0), bool_(v) {}
    Json(int v) : type_(Type::Number), num_(static_cast<double>(v)), bool_(false) {}
    Json(long v) : type_(Type::Number), num_(static_cast<double>(v)), bool_(false) {}
    Json(long long v) : type_(Type::Number), num_(static_cast<double>(v)), bool_(false) {}
    Json(double v) : type_(Type::Number), num_(v), bool_(false) {}
    Json(const char *v) : type_(Type::String), num_(0.0), bool_(false), str_(v ? v : "") {}
    Json(const std::string &v) : type_(Type::String), num_(0.0), bool_(false), str_(v) {}

    static Json make_array() {
        Json j;
        j.type_ = Type::Array;
        return j;
    }
    static Json make_object() {
        Json j;
        j.type_ = Type::Object;
        return j;
    }

    Type type() const { return type_; }
    bool is_null() const { return type_ == Type::Null; }
    bool is_bool() const { return type_ == Type::Bool; }
    bool is_number() const { return type_ == Type::Number; }
    bool is_string() const { return type_ == Type::String; }
    bool is_array() const { return type_ == Type::Array; }
    bool is_object() const { return type_ == Type::Object; }

    bool boolean(bool fallback = false) const { return is_bool() ? bool_ : fallback; }
    double number(double fallback = 0.0) const { return is_number() ? num_ : fallback; }
    int as_int(int fallback = 0) const {
        if (!is_number() || !std::isfinite(num_) ||
            num_ < -2147483648.0 || num_ > 2147483647.0) return fallback;
        return static_cast<int>(num_);
    }
    std::string string(const std::string &fallback = "") const {
        return is_string() ? str_ : fallback;
    }
    std::vector<Json> &array() { return arr_; }
    const std::vector<Json> &array() const { return arr_; }
    const std::map<std::string, Json> &object() const { return obj_; }

    bool has(const std::string &key) const {
        return is_object() && obj_.find(key) != obj_.end();
    }
    Json get(const std::string &key, const Json &fallback = Json()) const {
        if (!is_object()) return fallback;
        auto it = obj_.find(key);
        return it == obj_.end() ? fallback : it->second;
    }
    const Json &at(const std::string &key) const {
        auto it = obj_.find(key);
        if (!is_object() || it == obj_.end()) throw std::runtime_error("missing JSON key: " + key);
        return it->second;
    }
    Json &operator[](const std::string &key) {
        if (type_ == Type::Null) type_ = Type::Object;
        if (!is_object()) throw std::runtime_error("JSON is not an object");
        return obj_[key];
    }
    void push_back(Json v) {
        if (type_ == Type::Null) type_ = Type::Array;
        if (!is_array()) throw std::runtime_error("JSON is not an array");
        arr_.push_back(std::move(v));
    }
    size_t size() const {
        if (is_array()) return arr_.size();
        if (is_object()) return obj_.size();
        return 0;
    }

    std::string dump() const {
        std::string out;
        write(out);
        return out;
    }

    static Json parse(const std::string &input) {
        size_t pos = 0;
        Json value = parse_value(input, pos);
        skip_ws(input, pos);
        if (pos != input.size()) throw std::runtime_error("trailing characters in JSON");
        return value;
    }

private:
    Type type_;
    double num_;
    bool bool_;
    std::string str_;
    std::vector<Json> arr_;
    std::map<std::string, Json> obj_;

    static void skip_ws(const std::string &s, size_t &p) {
        while (p < s.size() && (s[p] == ' ' || s[p] == '\n' || s[p] == '\r' || s[p] == '\t')) ++p;
    }
    static void append_utf8(std::string &out, uint32_t cp) {
        if (cp <= 0x7F) {
            out.push_back(static_cast<char>(cp));
        } else if (cp <= 0x7FF) {
            out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else if (cp <= 0xFFFF) {
            out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else {
            out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        }
    }
    static uint32_t parse_hex4(const std::string &s, size_t p) {
        if (p + 4 > s.size()) throw std::runtime_error("truncated unicode escape");
        uint32_t v = 0;
        for (size_t i = 0; i < 4; ++i) {
            char c = s[p + i];
            v <<= 4;
            if (c >= '0' && c <= '9') v |= static_cast<uint32_t>(c - '0');
            else if (c >= 'a' && c <= 'f') v |= static_cast<uint32_t>(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') v |= static_cast<uint32_t>(c - 'A' + 10);
            else throw std::runtime_error("bad unicode escape");
        }
        return v;
    }
    static std::string parse_string(const std::string &s, size_t &p) {
        if (p >= s.size() || s[p] != '"') throw std::runtime_error("expected string");
        ++p;
        std::string out;
        while (p < s.size()) {
            char c = s[p++];
            if (c == '"') return out;
            if (c == '\\') {
                if (p >= s.size()) throw std::runtime_error("truncated escape");
                char e = s[p++];
                switch (e) {
                    case '"': out.push_back('"'); break;
                    case '\\': out.push_back('\\'); break;
                    case '/': out.push_back('/'); break;
                    case 'b': out.push_back('\b'); break;
                    case 'f': out.push_back('\f'); break;
                    case 'n': out.push_back('\n'); break;
                    case 'r': out.push_back('\r'); break;
                    case 't': out.push_back('\t'); break;
                    case 'u': {
                        uint32_t cp = parse_hex4(s, p);
                        p += 4;
                        if (cp >= 0xD800 && cp <= 0xDBFF && p + 6 <= s.size() &&
                            s[p] == '\\' && s[p + 1] == 'u') {
                            uint32_t low = parse_hex4(s, p + 2);
                            if (low >= 0xDC00 && low <= 0xDFFF) {
                                cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
                                p += 6;
                            }
                        }
                        if ((cp >= 0xD800 && cp <= 0xDFFF) || cp > 0x10FFFF) {
                            throw std::runtime_error("invalid unicode code point");
                        }
                        append_utf8(out, cp);
                        break;
                    }
                    default: throw std::runtime_error("unknown escape");
                }
            } else {
                out.push_back(c);
            }
        }
        throw std::runtime_error("unterminated string");
    }
    static Json parse_value(const std::string &s, size_t &p) {
        skip_ws(s, p);
        if (p >= s.size()) throw std::runtime_error("unexpected end of JSON");
        char c = s[p];
        if (c == '"') return Json(parse_string(s, p));
        if (c == '{') {
            ++p;
            Json obj = Json::make_object();
            skip_ws(s, p);
            if (p < s.size() && s[p] == '}') { ++p; return obj; }
            while (true) {
                skip_ws(s, p);
                std::string key = parse_string(s, p);
                skip_ws(s, p);
                if (p >= s.size() || s[p] != ':') throw std::runtime_error("expected colon");
                ++p;
                obj[key] = parse_value(s, p);
                skip_ws(s, p);
                if (p < s.size() && s[p] == ',') { ++p; continue; }
                if (p < s.size() && s[p] == '}') { ++p; return obj; }
                throw std::runtime_error("expected comma or brace");
            }
        }
        if (c == '[') {
            ++p;
            Json arr = Json::make_array();
            skip_ws(s, p);
            if (p < s.size() && s[p] == ']') { ++p; return arr; }
            while (true) {
                arr.push_back(parse_value(s, p));
                skip_ws(s, p);
                if (p < s.size() && s[p] == ',') { ++p; continue; }
                if (p < s.size() && s[p] == ']') { ++p; return arr; }
                throw std::runtime_error("expected comma or bracket");
            }
        }
        if (s.compare(p, 4, "true") == 0) { p += 4; return Json(true); }
        if (s.compare(p, 5, "false") == 0) { p += 5; return Json(false); }
        if (s.compare(p, 4, "null") == 0) { p += 4; return Json(nullptr); }
        if (c == '-' || (c >= '0' && c <= '9')) {
            size_t start = p;
            if (s[p] == '-') ++p;
            while (p < s.size() && s[p] >= '0' && s[p] <= '9') ++p;
            if (p < s.size() && s[p] == '.') {
                ++p;
                while (p < s.size() && s[p] >= '0' && s[p] <= '9') ++p;
            }
            if (p < s.size() && (s[p] == 'e' || s[p] == 'E')) {
                ++p;
                if (p < s.size() && (s[p] == '+' || s[p] == '-')) ++p;
                while (p < s.size() && s[p] >= '0' && s[p] <= '9') ++p;
            }
            errno = 0;
            double v = std::strtod(s.substr(start, p - start).c_str(), nullptr);
            if (errno == ERANGE || !std::isfinite(v)) {
                throw std::runtime_error("non-finite JSON number");
            }
            return Json(v);
        }
        throw std::runtime_error("invalid JSON value");
    }

    static void write_string(std::string &out, const std::string &s) {
        out.push_back('"');
        for (unsigned char c : s) {
            switch (c) {
                case '"': out += "\\\""; break;
                case '\\': out += "\\\\"; break;
                case '\b': out += "\\b"; break;
                case '\f': out += "\\f"; break;
                case '\n': out += "\\n"; break;
                case '\r': out += "\\r"; break;
                case '\t': out += "\\t"; break;
                default:
                    if (c < 0x20) {
                        char buf[8];
                        std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned>(c));
                        out += buf;
                    } else {
                        out.push_back(static_cast<char>(c));
                    }
                    break;
            }
        }
        out.push_back('"');
    }
    void write(std::string &out) const {
        switch (type_) {
            case Type::Null: out += "null"; break;
            case Type::Bool: out += bool_ ? "true" : "false"; break;
            case Type::String: write_string(out, str_); break;
            case Type::Number: {
                if (!std::isfinite(num_)) { out += "null"; break; }
                char buf[64];
                if (std::isfinite(num_) && num_ == std::floor(num_) &&
                    num_ >= -9007199254740992.0 && num_ <= 9007199254740992.0) {
                    std::snprintf(buf, sizeof(buf), "%lld", static_cast<long long>(num_));
                    out += buf;
                } else {
                    std::snprintf(buf, sizeof(buf), "%.6f", num_);
                    std::string n(buf);
                    while (!n.empty() && n.back() == '0') n.pop_back();
                    if (!n.empty() && n.back() == '.') n.pop_back();
                    out += n.empty() ? "0" : n;
                }
                break;
            }
            case Type::Array: {
                out.push_back('[');
                for (size_t i = 0; i < arr_.size(); ++i) {
                    if (i) out.push_back(',');
                    arr_[i].write(out);
                }
                out.push_back(']');
                break;
            }
            case Type::Object: {
                out.push_back('{');
                bool first = true;
                for (const auto &kv : obj_) {
                    if (!first) out.push_back(',');
                    first = false;
                    write_string(out, kv.first);
                    out.push_back(':');
                    kv.second.write(out);
                }
                out.push_back('}');
                break;
            }
        }
    }
};

} // namespace jailpanion

#endif // JAILPANION_JSON_HPP
