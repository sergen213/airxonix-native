#pragma once
namespace axy::guest {
// A static that is never destroyed. Guest threads are detached and cannot be unwound: some may still run, wait or give back
// their stacks while exit() destroys statics, so nothing they can reach may have a destructor that runs then.
template <class T> union Immortal {
    T value;
    constexpr Immortal() : value() {}
    constexpr ~Immortal() {}
};
} // namespace axy::guest
