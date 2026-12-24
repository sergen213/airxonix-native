#include "reference/prologue.h"

namespace airxonix::reference {
namespace {
constexpr uint32_t kJump = 5;

// Bytes of an operand in memory or a register: the ModRM byte, the SIB byte and the displacement.
uint32_t operand(std::span<const uint8_t> at) {
    const uint8_t mod = at[0] >> 6, rm = at[0] & 7;
    if (mod == 3) return 1;
    const bool sib = rm == 4;
    const uint32_t base = sib ? 2 : 1;
    if (mod == 0) return base + (rm == 5 || (sib && (at[1] & 7) == 5) ? 4 : 0);
    return base + (mod == 1 ? 1 : 4);
}
// Length of one instruction of those that Visual C++ 6 begins functions with; 0 = another one.
uint32_t length(std::span<const uint8_t> at) {
    const uint8_t op = at[0];
    if (op >= 0x50 && op <= 0x5f) return 1;                                         // push, pop
    if (op == 0x90 || op == 0x9b || op == 0x99) return 1;                           // nop, wait, cdq
    if (op >= 0xb8 && op <= 0xbf) return 5;                                         // mov register, number
    if (op < 0x40 && (op & 7) == 5) return 5;                                       // arithmetic with eax and a number
    if (op < 0x40 && (op & 7) < 4) return 1 + operand(at.subspan(1));               // arithmetic
    switch (op) {
    case 0x68: case 0xa1: case 0xa3: case 0xe8: return 5;                           // push number, mov eax, call
    case 0x6a: return 2;
    case 0x83: case 0xc6: return 2 + operand(at.subspan(1));                        // with a byte
    case 0x81: case 0xc7: return 5 + operand(at.subspan(1));                        // with four bytes
    case 0x84: case 0x85: case 0x88: case 0x89: case 0x8a: case 0x8b: case 0x8d:
    case 0xd8: case 0xd9: case 0xda: case 0xdb: case 0xdc: case 0xdd: case 0xde: case 0xdf: return 1 + operand(at.subspan(1));
    case 0xf7: return (at[1] >> 3 & 7) < 2 ? 0 : 1 + operand(at.subspan(1));
    case 0xff: return (at[1] >> 3 & 7) == 4 ? 0 : 1 + operand(at.subspan(1));       // not jmp
    default: return 0;
    }
}
} // namespace

Prologue prologue_of(std::span<const uint8_t> code) {
    Prologue p;
    while (p.length < kJump) {
        const auto at = code.subspan(p.length);
        const uint32_t bytes = length(at);
        if (!bytes) return {};
        if (at[0] == 0xe8) p.call = p.length + 1;
        p.length += bytes;
    }
    return p;
}
} // namespace airxonix::reference
