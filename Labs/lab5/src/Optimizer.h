#pragma once

#include "Ir.h"

#include <string_view>

struct Optimizations {
    bool copy = false;
    bool cse = false;
    bool dce = false;
    bool constants = false;
    bool branches = false;
    bool registers = false;
};

void selectOptimizations(Optimizations& options, std::string_view list);
void optimize(Module& module, const Optimizations& options);
