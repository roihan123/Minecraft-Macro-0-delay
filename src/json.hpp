#pragma once

#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace json {

enum class Type { Null, Bool, Number, String, Array, Object };

struct Value {
    Type type = Type::Null;
    bool boolVal = false;
    double numVal = 0.0;
    std::string strVal;
    std::vector<Value> arrVal;
    std::map<std::string, Value> objVal;

    bool IsNull() const { return type == Type::Null; }
    bool IsBool() const { return type == Type::Bool; }
    bool IsNumber() const { return type == Type::Number; }
    bool IsString() const { return type == Type::String; }
    bool IsArray() const { return type == Type::Array; }
    bool IsObject() const { return type == Type::Object; }

    bool Has(const std::string& key) const {
        return type == Type::Object && objVal.find(key) != objVal.end();
    }

    const Value* Get(const std::string& key) const {
        if (type != Type::Object) return nullptr;
        auto it = objVal.find(key);
        return (it == objVal.end()) ? nullptr : &it->second;
    }

    bool GetBool(const std::string& key, bool fallback) const {
        const Value* v = Get(key);
        return (v && v->IsBool()) ? v->boolVal : fallback;
    }

    int GetInt(const std::string& key, int fallback) const {
        const Value* v = Get(key);
        return (v && v->IsNumber()) ? static_cast<int>(v->numVal) : fallback;
    }

    double GetDouble(const std::string& key, double fallback) const {
        const Value* v = Get(key);
        return (v && v->IsNumber()) ? v->numVal : fallback;
    }

    std::string GetString(const std::string& key, const std::string& fallback = "") const {
        const Value* v = Get(key);
        return (v && v->IsString()) ? v->strVal : fallback;
    }
};

class Parser {
public:
    explicit Parser(const std::string& src) : src_(src), pos_(0), line_(1), col_(1) {
        // Strip UTF-8 BOM if present (common when saved via Windows Notepad)
        if (src_.size() >= 3 &&
            static_cast<unsigned char>(src_[0]) == 0xEF &&
            static_cast<unsigned char>(src_[1]) == 0xBB &&
            static_cast<unsigned char>(src_[2]) == 0xBF) {
            pos_ = 3;
        }
    }

    Value Parse() {
        SkipWs();
        Value v = ParseValue();
        SkipWs();
        if (pos_ < src_.size()) {
            Fail("Unexpected trailing characters");
        }
        return v;
    }

private:
    const std::string& src_;
    size_t pos_;
    int line_;
    int col_;

    char Peek() const { return pos_ < src_.size() ? src_[pos_] : '\0'; }

    char Advance() {
        char c = src_[pos_++];
        if (c == '\n') {
            ++line_;
            col_ = 1;
        } else {
            ++col_;
        }
        return c;
    }

    [[noreturn]] void Fail(const std::string& msg) const {
        std::ostringstream oss;
        oss << "JSON error at line " << line_ << ", col " << col_ << ": " << msg;
        throw std::runtime_error(oss.str());
    }

    void SkipWs() {
        while (pos_ < src_.size()) {
            char c = src_[pos_];
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
                Advance();
            } else {
                break;
            }
        }
    }

    Value ParseValue() {
        SkipWs();
        if (pos_ >= src_.size()) Fail("Unexpected end of input");
        char c = Peek();
        if (c == '{') return ParseObject();
        if (c == '[') return ParseArray();
        if (c == '"') return ParseString();
        if (c == 't' || c == 'f') return ParseBool();
        if (c == 'n') return ParseNull();
        if (c == '-' || (c >= '0' && c <= '9')) return ParseNumber();
        Fail(std::string("Unexpected character '") + c + "'");
    }

    Value ParseObject() {
        Advance();
        Value obj;
        obj.type = Type::Object;
        SkipWs();
        if (Peek() == '}') {
            Advance();
            return obj;
        }
        while (true) {
            SkipWs();
            if (Peek() != '"') Fail("Expected string key in object");
            Value key = ParseString();
            SkipWs();
            if (Peek() != ':') Fail("Expected ':' after object key");
            Advance();
            Value val = ParseValue();
            obj.objVal[key.strVal] = std::move(val);
            SkipWs();
            char c = Peek();
            if (c == ',') {
                Advance();
            } else if (c == '}') {
                Advance();
                break;
            } else {
                Fail("Expected ',' or '}' in object");
            }
        }
        return obj;
    }

    Value ParseArray() {
        Advance();
        Value arr;
        arr.type = Type::Array;
        SkipWs();
        if (Peek() == ']') {
            Advance();
            return arr;
        }
        while (true) {
            arr.arrVal.push_back(ParseValue());
            SkipWs();
            char c = Peek();
            if (c == ',') {
                Advance();
            } else if (c == ']') {
                Advance();
                break;
            } else {
                Fail("Expected ',' or ']' in array");
            }
        }
        return arr;
    }

    static void AppendUtf8(std::string& out, uint32_t cp) {
        if (cp <= 0x7F) {
            out.push_back(static_cast<char>(cp));
        } else if (cp <= 0x7FF) {
            out.push_back(static_cast<char>(0xC0 | ((cp >> 6) & 0x1F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else if (cp <= 0xFFFF) {
            out.push_back(static_cast<char>(0xE0 | ((cp >> 12) & 0x0F)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else if (cp <= 0x10FFFF) {
            out.push_back(static_cast<char>(0xF0 | ((cp >> 18) & 0x07)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        }
    }

    uint32_t ParseHex4() {
        uint32_t val = 0;
        for (int i = 0; i < 4; ++i) {
            if (pos_ >= src_.size()) Fail("Incomplete unicode escape");
            char c = Advance();
            val <<= 4;
            if (c >= '0' && c <= '9') val |= static_cast<uint32_t>(c - '0');
            else if (c >= 'a' && c <= 'f') val |= static_cast<uint32_t>(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') val |= static_cast<uint32_t>(c - 'A' + 10);
            else Fail("Invalid hex digit in unicode escape");
        }
        return val;
    }

    Value ParseString() {
        Advance();
        Value v;
        v.type = Type::String;
        while (pos_ < src_.size()) {
            char c = Advance();
            if (c == '"') return v;
            if (c == '\\') {
                if (pos_ >= src_.size()) Fail("Incomplete escape sequence");
                char e = Advance();
                switch (e) {
                    case '"': v.strVal.push_back('"'); break;
                    case '\\': v.strVal.push_back('\\'); break;
                    case '/': v.strVal.push_back('/'); break;
                    case 'b': v.strVal.push_back('\b'); break;
                    case 'f': v.strVal.push_back('\f'); break;
                    case 'n': v.strVal.push_back('\n'); break;
                    case 'r': v.strVal.push_back('\r'); break;
                    case 't': v.strVal.push_back('\t'); break;
                    case 'u': {
                        uint32_t cp = ParseHex4();
                        if (cp >= 0xD800 && cp <= 0xDBFF && pos_ + 2 <= src_.size() &&
                            src_[pos_] == '\\' && src_[pos_ + 1] == 'u') {
                            Advance();
                            Advance();
                            uint32_t low = ParseHex4();
                            if (low >= 0xDC00 && low <= 0xDFFF) {
                                cp = 0x10000 + (((cp - 0xD800) << 10) | (low - 0xDC00));
                            }
                        }
                        AppendUtf8(v.strVal, cp);
                        break;
                    }
                    default:
                        Fail("Invalid escape character");
                }
            } else {
                v.strVal.push_back(c);
            }
        }
        Fail("Unterminated string");
    }

    Value ParseBool() {
        if (src_.compare(pos_, 4, "true") == 0) {
            for (int i = 0; i < 4; ++i) Advance();
            Value v;
            v.type = Type::Bool;
            v.boolVal = true;
            return v;
        }
        if (src_.compare(pos_, 5, "false") == 0) {
            for (int i = 0; i < 5; ++i) Advance();
            Value v;
            v.type = Type::Bool;
            v.boolVal = false;
            return v;
        }
        Fail("Invalid boolean literal");
    }

    Value ParseNull() {
        if (src_.compare(pos_, 4, "null") == 0) {
            for (int i = 0; i < 4; ++i) Advance();
            return Value{};
        }
        Fail("Invalid null literal");
    }

    Value ParseNumber() {
        size_t start = pos_;
        if (Peek() == '-') Advance();
        if (pos_ >= src_.size() || !std::isdigit(static_cast<unsigned char>(Peek()))) {
            Fail("Invalid number");
        }
        if (Peek() == '0') {
            Advance();
        } else {
            while (pos_ < src_.size() && std::isdigit(static_cast<unsigned char>(Peek()))) Advance();
        }
        if (Peek() == '.') {
            Advance();
            if (pos_ >= src_.size() || !std::isdigit(static_cast<unsigned char>(Peek()))) {
                Fail("Invalid fractional number");
            }
            while (pos_ < src_.size() && std::isdigit(static_cast<unsigned char>(Peek()))) Advance();
        }
        if (Peek() == 'e' || Peek() == 'E') {
            Advance();
            if (Peek() == '+' || Peek() == '-') Advance();
            if (pos_ >= src_.size() || !std::isdigit(static_cast<unsigned char>(Peek()))) {
                Fail("Invalid exponent");
            }
            while (pos_ < src_.size() && std::isdigit(static_cast<unsigned char>(Peek()))) Advance();
        }
        std::string token = src_.substr(start, pos_ - start);
        char* endPtr = nullptr;
        double d = std::strtod(token.c_str(), &endPtr);
        if (endPtr != token.c_str() + token.size()) Fail("Failed to parse number");
        Value v;
        v.type = Type::Number;
        v.numVal = d;
        return v;
    }
};

inline Value Parse(const std::string& src) {
    return Parser(src).Parse();
}

} // namespace json
