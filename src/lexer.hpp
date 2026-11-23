#pragma once

#include "diagnostic.hpp"

#include <cstddef>
#include <string>
#include <vector>

struct Token {
    std::string kind;
    std::string text;
    int line = 0;
    int column = 0;
    std::size_t offset = 0;

    std::string position() const;
};

struct ScanResult {
    std::vector<Token> tokens;
    std::vector<Diagnostic> errors;

    bool ok() const { return errors.empty(); }
};

ScanResult scan(const std::string& source);
