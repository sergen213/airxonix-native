#pragma once
// Runs native functions beside the original's. At every call of a chosen original function the native one runs first, on a
// copy of the state read from the original's memory; then the original runs, and everything both have done is compared:
// state, random numbers, returned value, sounds, picture, lit models. How to add a function: README in this folder.
#include <bit>
#include <concepts>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
#include "game/game.h"
#include "reference/picture.h"
#include "reference/state_map.h"
#include "reference/watch.h"

namespace airxonix::reference {
// What is compared after a call. Leave out only what the function cannot touch or what is not reproduced on purpose.
struct Checks {
    bool state = true, sounds = true, picture = true, models = true;
    bool whole_models = false;                          // also corners, normals and polygons: for functions that build models
    PictureChecks picture_details;
    std::vector<std::string_view> ignored;              // beginnings of field names: "world.effects.burst"
};

// One call of the original, as the native side sees it.
class Call {
public:
    game::Game& game;                                   // the state at the moment of the call; the native function changes it
    uint32_t caller = 0;                                // return address in the reference build

    uint32_t word(int i) const { return arguments_[i]; }
    int integer(int i) const { return int(arguments_[i]); }
    bool flag(int i) const { return arguments_[i] != 0; }
    float number(int i) const { return std::bit_cast<float>(arguments_[i]); }
    engine::Vector vector(int first) const { return {number(first), number(first + 1), number(first + 2)}; }
    template <class T> T& at(int i) const { return axy::guest::ref<T>(arguments_[i]); }   // what a pointer argument points to
    engine::Model& model(int i) const;                  // for a pointer to a ModelObject; a loaded copy when it is not one of Game::models
    // For pointers into an array of records: which element of the native array is meant.
    template <class T> T& same_element(int i, std::span<T> native, uint32_t reference_address) const {
        return native[(arguments_[i] - guest_address(reference_address)) / sizeof(T)];
    }

    // Own comparisons, in add_custom() and after the original has run.
    void equal(std::string_view what, auto native, auto original) {
        using T = decltype(native);
        const T theirs = T(original);
        if constexpr (std::floating_point<T>) { if (std::bit_cast<uint32_t>(float(native)) == std::bit_cast<uint32_t>(float(theirs))) return; }
        else if (native == theirs) return;
        report(what, shown(native), shown(theirs));
    }
    void report(std::string_view what, std::string native, std::string original) { differences_.push_back({std::string(what), std::move(native), std::move(original)}); }
    void check_state(std::span<const std::string_view> ignored = {});
    Differences& differences() { return differences_; }

private:
    friend class Shadows;
    Call(game::Game& g, const uint32_t* arguments) : game(g), arguments_(arguments) {}
    template <class T> static std::string shown(T v) {
        if constexpr (std::floating_point<T>) { const float f = float(v); return show(Kind::Number, &f); }
        else if constexpr (std::convertible_to<T, std::string>) return std::string(v);
        else return std::to_string(v);
    }
    const uint32_t* arguments_;
    Differences differences_;
    mutable std::optional<engine::Model> loose_model_;
};

struct Outcome {                                        // of one function, over the whole run
    std::string name;
    uint64_t calls = 0, different = 0;
    bool hooked = false;
};

class Shadows {
public:
    using Original = std::function<uint32_t()>;         // runs the original with its arguments, once; returns eax

    // `native` gets a Call& and returns what the original returns (int, uint32_t, bool), or nothing when that is void.
    template <class Native> void add(std::string name, uint32_t address, Native native, Checks checks = {}) {
        using R = std::invoke_result_t<Native, Call&>;
        add_entry({std::move(name), address, [native](Call& c) -> std::optional<Returned> {
            if constexpr (std::is_void_v<R>) { native(c); return std::nullopt; }
            else return Returned{uint32_t(native(c)), std::is_same_v<R, bool>};
        }, {}, std::move(checks), {}, 0, 0});
    }
    // Does all by itself: run the native side, call original() exactly once, compare with Call::equal and the like.
    void add_custom(std::string name, uint32_t address, std::function<void(Call&, const Original&)> compare) { add_entry({std::move(name), address, {}, std::move(compare), {}, {}, 0, 0}); }

    // ---- for the programs ----
    std::vector<std::string> names() const;
    void select(std::string_view name) { selected_.emplace_back(name); }   // none selected = all; also accepts a "file.cpp" package name
    void set_package(std::string_view p) { package_ = p; }
    bool knows(std::string_view name) const;
    void set_data(std::shared_ptr<const data::GameData> d) { data_ = std::move(d); }
    void set_music(std::shared_ptr<engine::MusicSource> m) { music_ = std::move(m); }
    void set_engine_shape(const engine::Canvas::Shape& s) { shape_ = s; }
    void install();                                     // hooks; after the program is loaded, before it runs
    void at_step(uint64_t step, std::string_view screen);   // a new picture begins; `screen` was seen last
    std::vector<Outcome> outcomes() const;
    uint64_t different() const { return different_; }
    uint32_t reports_per_function = 3, lines_per_report = 10;

private:
    struct Returned { uint32_t value; bool truth; };
    struct Entry {
        std::string name;
        uint32_t address;
        std::function<std::optional<Returned>(Call&)> native;
        std::function<void(Call&, const Original&)> custom;
        Checks checks;
        std::string package;
        uint64_t calls, different;
        uint32_t original = 0;                          // guest address of the unhooked function
    };
    struct Workplace;                                   // a native game for each depth of nested calls
    void add_entry(Entry);
    bool is_selected(const Entry&) const;
    static void on_call(axy::guest::Call&);
    void compare(Entry&, axy::guest::Call&);
    void run(Entry&, Call&, axy::guest::Call&, Workplace&);
    void print(const Entry&, const Call&, axy::guest::Call&);

    std::vector<std::unique_ptr<Entry>> entries_;
    std::vector<std::string> selected_;
    std::string package_;
    std::vector<std::unique_ptr<Workplace>> workplaces_;
    size_t depth_ = 0;
    std::shared_ptr<const data::GameData> data_;
    std::shared_ptr<engine::MusicSource> music_;
    engine::Canvas::Shape shape_;
    uint64_t step_ = 0, different_ = 0;
    std::string screen_ = "start";
    static inline Shadows* running_ = nullptr;
public:
    Shadows();
    ~Shadows();
};
} // namespace airxonix::reference
