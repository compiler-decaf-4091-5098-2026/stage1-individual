#pragma once

#include "Ir.h"

// Лаб. 3. Ассемблер GNU для x86-64 с соглашением о вызовах System V.
void emitX64(std::ostream& out, const Module& module, bool allocateRegisters);
