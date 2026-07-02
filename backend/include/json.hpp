// Minimal JSON serialization helpers (no external dependencies).
// We only ever *write* JSON, so a tiny escaper + a few convenience
// builders are all we need.
#pragma once

#include <cstdio>
#include <sstream>
#include <string>

namespace json {

// Escape a string so it is safe to embed inside JSON double quotes.
inline std::string escape(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 8);
    for (unsigned char c : s) {
        switch (c) {
            case '"':  out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b";  break;
            case '\f': out += "\\f";  break;
            case '\n': out += "\\n";  break;
            case '\r': out += "\\r";  break;
            case '\t': out += "\\t";  break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", c);
                    out += buf;
                } else {
                    out += static_cast<char>(c);
                }
        }
    }
    return out;
}

// A double-quoted, escaped JSON string literal.
inline std::string quote(const std::string& s) {
    return "\"" + escape(s) + "\"";
}

}  // namespace json
