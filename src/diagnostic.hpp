#pragma once

#include <cstddef>
#include <string>

struct Diagnostic {
    int line = 0;
    int column = 0;
    std::size_t offset = 0;
    std::string message;
};

inline std::string formatDiagnostic(const std::string& file, const Diagnostic& diagnostic) {
    return file + ":" + std::to_string(diagnostic.line) + ":" +
           std::to_string(diagnostic.column) + ": error: " + diagnostic.message;
}
