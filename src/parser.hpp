#pragma once

#include "diagnostic.hpp"
#include "lexer.hpp"

#include <cstddef>
#include <ostream>
#include <stdexcept>
#include <string>
#include <vector>

struct Node {
    std::string label;
    std::vector<Node> children{};
};

class ParseError : public std::runtime_error {
public:
    explicit ParseError(Diagnostic diagnostic);

    const Diagnostic& diagnostic() const;

private:
    Diagnostic diagnostic_;
};

Node parse(const std::vector<Token>& tokens);

void printTree(std::ostream& out, const Node& node, std::size_t depth = 0);
