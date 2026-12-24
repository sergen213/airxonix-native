#include <gtest/gtest.h>
#include <vector>
#include "reference/prologue.h"

using airxonix::reference::prologue_of;
namespace {
struct Case { const char* what; std::vector<uint8_t> code; uint32_t length, call; };
} // namespace

TEST(Prologue, WholeInstructionsThatCoverTheJump) {
    const Case cases[] = {
        {"push ebp; mov ebp, esp; sub esp, 8", {0x55, 0x8b, 0xec, 0x83, 0xec, 0x08}, 6, 0},
        {"mov eax, [address]", {0xa1, 0x6c, 0xb1, 0x44, 0x00}, 5, 0},
        {"sub esp, 0x100 with four bytes", {0x81, 0xec, 0x00, 0x01, 0x00, 0x00}, 6, 0},
        {"fld [esp + 4]; push ecx", {0xd9, 0x44, 0x24, 0x04, 0x51}, 5, 0},
        {"mov ecx, [address]; push ebx", {0x8b, 0x0d, 0x08, 0x46, 0x54, 0x00, 0x53}, 6, 0},
        {"mov [esi * 4 + address], eax", {0x89, 0x04, 0xb5, 0x08, 0x46, 0x54, 0x00}, 7, 0},
        {"mov dword [address], number", {0xc7, 0x05, 0x08, 0x46, 0x54, 0x00, 1, 0, 0, 0}, 10, 0},
        {"mov byte [ecx + 5], number; push esi", {0xc6, 0x41, 0x05, 0x07, 0x56}, 5, 0},
        {"sub esp, 8; call", {0x83, 0xec, 0x08, 0xe8, 0x98, 0xe1, 0xfe, 0xff}, 8, 4},
        {"call [address]", {0xff, 0x15, 0xb8, 0x80, 0x43, 0x00}, 6, 0},
    };
    for (const Case& c : cases) {
        std::vector<uint8_t> code = c.code;
        code.resize(32, 0xcc);
        const auto p = prologue_of(code);
        EXPECT_EQ(p.length, c.length) << c.what;
        EXPECT_EQ(p.call, c.call) << c.what;
    }
}
TEST(Prologue, RefusesJumpsAndReturns) {
    for (std::vector<uint8_t> code : {std::vector<uint8_t>{0xc3}, {0x56, 0x74, 0x10}, {0x56, 0xeb, 0x10}, {0xe9, 1, 2, 3, 4}, {0xff, 0x25, 0xb8, 0x80, 0x43, 0x00}}) {
        code.resize(32, 0x90);
        EXPECT_EQ(prologue_of(code).length, 0u) << int(code[0]) << " " << int(code[1]);
    }
}
