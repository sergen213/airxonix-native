#pragma once
// Where the original keeps each part of game::Game. One line per variable in state_map.cpp and engine_access.cpp; loading,
// storing and comparing are derived from it. Addresses are those of the reference build; all six builds work.
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>
#include "reference/adapter.h"
#include "game/game.h"

namespace airxonix::reference {
// How a value is shown when it differs.
enum class Kind : uint8_t { Number /* float */, Integer, Bits /* hexadecimal */, Byte, Flag /* bool here, int there */ };
// A named value inside a record, or `count` of them side by side.
struct Part { const char* name = ""; uint32_t offset = 0, count = 1; Kind kind = Kind::Integer; };
struct Layout { uint32_t size = 4; std::span<const Part> parts; };

struct Field {
    const char* name;           // as one writes it in C++: "world.player.speed"
    uint32_t address;           // in the reference build
    uint32_t count, inner;      // records in all, and in each element of the outer array
    uint32_t stride;            // bytes from one record to the next in the original
    Layout layout;              // of one record
    void* (*member)(game::Game&);
};

struct Difference { std::string name, native, original; bool operator==(const Difference&) const = default; };
using Differences = std::vector<Difference>;

// All variables that are mapped, those with private members included.
std::span<const Field> fields();
// Checks that the running build has a place for every field; names of the missing ones otherwise.
std::vector<std::string> unmapped_fields();

// Everything below runs on the guest's main thread. The models are apart, because they are large: see model_map.h.
void load(game::Game&);                                 // original -> native
void store(const game::Game&);                          // native -> original
// Writes four bytes into the member that mirrors this address of the reference build; false when there is none.
bool write_word(game::Game&, uint32_t reference_address, uint32_t value);
// `ignored`: beginnings of names. At most `limit` entries, but never an empty list when something differs.
Differences differences(const game::Game&, std::span<const std::string_view> ignored = {}, size_t limit = 40);

std::string show(Kind, const void* value);              // "0.25 (3e800000)"
template <class T> T& original(uint32_t reference_address) { return axy::guest::ref<T>(guest_address(reference_address)); }

// ---- derived from the C++ types ----
template <class T> struct LayoutOf {
    static constexpr Kind kind = std::is_same_v<T, float> ? Kind::Number : std::is_same_v<T, bool> ? Kind::Flag : sizeof(T) == 1 ? Kind::Byte : std::is_signed_v<T> ? Kind::Integer : Kind::Bits;
    static_assert((std::is_arithmetic_v<T> || std::is_enum_v<T>) && (sizeof(T) == 4 || sizeof(T) == 1), "describe this record with a LayoutOf of its own");
    static constexpr Part parts[]{{"", 0, 1, kind}};
    static constexpr Layout value{std::is_same_v<T, bool> ? 4 : uint32_t(sizeof(T)), parts};
};
template <class T> struct Elements { using Record = T; static constexpr uint32_t count = 1, inner = 1; };
template <class T, size_t N> struct Elements<std::array<T, N>> {
    using Record = Elements<T>::Record;
    static constexpr uint32_t count = uint32_t(N) * Elements<T>::count, inner = Elements<T>::count;
};
template <class T, size_t N> struct Elements<T[N]> : Elements<std::array<T, N>> {};
template <class T> constexpr Field make_field(const char* name, uint32_t address, void* (*member)(game::Game&), uint32_t stride = 0) {
    using E = Elements<T>;
    const Layout l = LayoutOf<typename E::Record>::value;
    return {name, address, E::count, E::inner, stride ? stride : l.size, l, member};
}
} // namespace airxonix::reference

// FIELD(world.score, kScore)            a member of Game and where the original has it
// FIELD_IN_RECORDS(…, address, stride)  an array here, but one member of records of `stride` bytes there
#define FIELD_IN_RECORDS(member, address, stride)                                                                        \
    ::airxonix::reference::make_field<std::remove_cvref_t<decltype(std::declval<::airxonix::game::Game&>().member)>>(    \
        #member, address, [](::airxonix::game::Game& g) -> void* { return &g.member; }, stride)
#define FIELD(member, address) FIELD_IN_RECORDS(member, address, 0)
