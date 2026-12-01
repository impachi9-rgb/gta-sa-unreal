#pragma once

#include <string>
#include <vector>

// Parsing of the parameter layouts tools/scm_exe_commands.py writes for each command.
namespace scmtest {

// The first alternative of a layout: '|' separates alternatives, braces nest them, and
// 'loop' / 'indirect' / '-' are notes of the static walk, not parameters.
inline std::vector<std::string> FirstAlternative(const std::string& text) {
    std::vector<std::string> events;
    std::string token;
    int depth = 0;
    bool skipping = false;
    auto flush = [&] {
        if (!token.empty() && !skipping && token != "loop" && token != "indirect" && token != "-") {
            events.push_back(token);
        }
        token.clear();
    };
    for (char c : text + " ") {
        if (c == '{') { flush(); ++depth; continue; }
        if (c == '}') { flush(); --depth; skipping = false; continue; }
        if (c == '|') {
            flush();
            if (depth == 0) {
                break;
            }
            skipping = true;
            continue;
        }
        if (c == ' ') { flush(); continue; }
        token += c;
    }
    return events;
}

}
