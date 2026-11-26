#pragma once

// JSON string escaping used by the local identity map (IdentityMap::Load and Save)
// and by the run records written in phase0.cpp. Moved unchanged out of phase0.cpp;
// only `inline` and the namespace are new.

#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>

namespace a0::phase0::json_text {

inline std::string JsonEscape(std::string_view value) {
    std::ostringstream stream;
    constexpr char kHex[] = "0123456789ABCDEF";
    for (const unsigned char ch : value) {
        switch (ch) {
        case '\\': stream << "\\\\"; break;
        case '"': stream << "\\\""; break;
        case '\n': stream << "\\n"; break;
        case '\r': stream << "\\r"; break;
        case '\t': stream << "\\t"; break;
        default:
            if (ch < 0x20U || ch >= 0x7FU) {
                stream << "\\u00" << kHex[(ch >> 4U) & 0x0FU] << kHex[ch & 0x0FU];
            } else {
                stream << static_cast<char>(ch);
            }
        }
    }
    return stream.str();
}

inline std::string JsonUnescape(std::string_view value) {
    std::string result;
    const auto hex_value = [](char character) -> unsigned int {
        if (character >= '0' && character <= '9') return static_cast<unsigned int>(character - '0');
        if (character >= 'A' && character <= 'F') return static_cast<unsigned int>(character - 'A' + 10);
        if (character >= 'a' && character <= 'f') return static_cast<unsigned int>(character - 'a' + 10);
        throw std::runtime_error("local camera map contains an invalid JSON escape");
    };
    for (std::size_t index = 0; index < value.size(); ++index) {
        const char character = value[index];
        if (character != '\\') {
            result.push_back(character);
            continue;
        }
        if (++index >= value.size()) {
            throw std::runtime_error("local camera map contains a truncated JSON escape");
        }
        switch (value[index]) {
        case '\\': result.push_back('\\'); break;
        case '"': result.push_back('"'); break;
        case '/': result.push_back('/'); break;
        case 'b': result.push_back('\b'); break;
        case 'f': result.push_back('\f'); break;
        case 'n': result.push_back('\n'); break;
        case 'r': result.push_back('\r'); break;
        case 't': result.push_back('\t'); break;
        case 'u': {
            if (index + 4 >= value.size()) {
                throw std::runtime_error("local camera map contains a truncated Unicode escape");
            }
            unsigned int code_unit = 0;
            for (int digit = 0; digit < 4; ++digit) {
                code_unit = (code_unit << 4U) | hex_value(value[++index]);
            }
            if (code_unit > 0xFFU) {
                throw std::runtime_error("local camera map contains an unsupported Unicode escape");
            }
            result.push_back(static_cast<char>(code_unit));
            break;
        }
        default:
            throw std::runtime_error("local camera map contains an unsupported JSON escape");
        }
    }
    return result;
}

} // namespace a0::phase0::json_text
