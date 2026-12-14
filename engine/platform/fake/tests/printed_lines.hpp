#pragma once

#include <sstream>
#include <string>
#include <vector>

namespace edgecross::platform::testing {

// What an EventPrinter printed, without "fake" and the times. Empties `out`.
inline std::vector<std::string> printed_lines(std::ostringstream& out) {
    std::vector<std::string> lines;
    std::istringstream in(out.str());
    std::string fake, time, text;
    while (in >> fake >> time && std::getline(in >> std::ws, text)) lines.push_back(text);
    out.str("");
    return lines;
}

}  // namespace edgecross::platform::testing
