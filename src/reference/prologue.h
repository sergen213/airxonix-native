#pragma once
// How many bytes of a function a hook has to move: whole instructions that cover the five bytes of its jump.
#include <cstdint>
#include <span>

namespace airxonix::reference {
struct Prologue {
    uint32_t length = 0;        // 0 = the function cannot be hooked: unknown instruction, jump or return among the first ones
    uint32_t call = 0;          // offset of the operand of a relative call in it, which has to follow the move; 0 = none
};
Prologue prologue_of(std::span<const uint8_t> code);
} // namespace airxonix::reference
