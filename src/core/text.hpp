#pragma once

#include <string>
#include <string_view>

namespace portformance {

// Changes only ASCII letters, whatever the system language is.
inline char to_lower(char c) {
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
}

inline std::string to_lower(std::string_view text) {
    std::string result(text);
    for (char& c : result) c = to_lower(c);
    return result;
}

}  // namespace portformance
