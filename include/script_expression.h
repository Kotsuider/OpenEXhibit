#pragma once
#include <cctype>
#include <cstdint>
#include <functional>
#include <stdexcept>
#include <string>

namespace OpenEXhibit {
// Strict integer expression parser. Unsupported syntax raises, never means true.
class ScriptExpression {
public:
    using Reader = std::function<int32_t(char, int)>;
    ScriptExpression(std::string input, Reader reader) : text(std::move(input)), read(std::move(reader)) {
        const char* unicode[] = {"＝", "≠", "≧", "≦", "＞", "＜", "＆", "；"};
        const char* ascii[] = {"=", "!=", ">=", "<=", ">", "<", "&", ";"};
        for (int i = 0; i < 8; ++i) {
            size_t pos = 0;
            while ((pos = text.find(unicode[i], pos)) != std::string::npos) {
                text.replace(pos, std::char_traits<char>::length(unicode[i]), ascii[i]);
                pos += std::char_traits<char>::length(ascii[i]);
            }
        }
    }
    int32_t evaluate() {
        int32_t result = either();
        space();
        if (position != text.size()) throw std::runtime_error("unsupported expression: " + text);
        return result;
    }
private:
    std::string text;
    Reader read;
    size_t position{0};
    void space() { while (position < text.size() && std::isspace(static_cast<unsigned char>(text[position]))) ++position; }
    bool take(const std::string& token) {
        space();
        if (text.compare(position, token.size(), token) != 0) return false;
        position += token.size(); return true;
    }
    int32_t either() {
        int32_t a = both();
        while (take(";") || take("||")) { int32_t b = both(); a = a != 0 || b != 0; }
        return a;
    }
    int32_t both() {
        int32_t a = compare();
        while (take("&&") || take("&")) { int32_t b = compare(); a = a != 0 && b != 0; }
        return a;
    }
    int32_t compare() {
        int32_t a = sum();
        if (take("!=")) return a != sum();
        if (take(">=")) return a >= sum();
        if (take("<=")) return a <= sum();
        if (take("==") || take("=")) return a == sum();
        if (take(">")) return a > sum();
        if (take("<")) return a < sum();
        return a;
    }
    int32_t sum() {
        int32_t a = product();
        while (true) {
            if (take("+")) a = static_cast<int32_t>(static_cast<uint32_t>(a) + static_cast<uint32_t>(product()));
            else if (take("-")) a = static_cast<int32_t>(static_cast<uint32_t>(a) - static_cast<uint32_t>(product()));
            else return a;
        }
    }
    int32_t product() {
        int32_t a = atom();
        while (true) {
            if (take("*")) a = static_cast<int32_t>(static_cast<uint32_t>(a) * static_cast<uint32_t>(atom()));
            else if (take("/")) {
                int32_t b = atom(); if (!b) throw std::runtime_error("division by zero");
                a = static_cast<int32_t>(static_cast<int64_t>(a) / b);
            } else if (take("%")) {
                int32_t b = atom(); if (!b) throw std::runtime_error("modulo by zero");
                a = static_cast<int32_t>(static_cast<int64_t>(a) % b);
            } else return a;
        }
    }
    int32_t atom() {
        if (take("(")) { int32_t a = either(); if (!take(")")) throw std::runtime_error("missing closing parenthesis"); return a; }
        if (take("-")) return static_cast<int32_t>(0u - static_cast<uint32_t>(atom()));
        if (take("+")) return atom();
        if (take("!")) return !atom();
        space();
        char type = 0;
        if (position < text.size() && std::isalpha(static_cast<unsigned char>(text[position])))
            type = static_cast<char>(std::toupper(static_cast<unsigned char>(text[position++])));
        if(type=='M' && position<text.size()){
            const char domain=static_cast<char>(std::tolower(static_cast<unsigned char>(text[position])));
            if(domain=='g'||domain=='s'||domain=='m'||domain=='v'){type=domain;++position;}
        }
        size_t first = position;
        while (position < text.size() && std::isdigit(static_cast<unsigned char>(text[position]))) ++position;
        if (first == position) throw std::runtime_error("expected integer or register: " + text);
        const auto number = std::stoll(text.substr(first, position - first));
        if (number > INT32_MAX) throw std::runtime_error("integer out of range");
        return type ? read(type, static_cast<int>(number)) : static_cast<int32_t>(number);
    }
};
} // namespace OpenEXhibit
