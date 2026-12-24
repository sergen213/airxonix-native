#pragma once
// Small vector arithmetic for the presentation layer.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numbers>
#include "gfx/frame.h"

namespace airxonix {
using axy::gfx::Vec3;
inline constexpr float kPi = std::numbers::pi_v<float>;
constexpr Vec3 operator+(Vec3 a, Vec3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
constexpr Vec3 operator-(Vec3 a, Vec3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
constexpr Vec3 operator*(Vec3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
constexpr Vec3 tinted(Vec3 a, Vec3 b) { return {a.x * b.x, a.y * b.y, a.z * b.z}; }
constexpr float dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
constexpr Vec3 cross(Vec3 a, Vec3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline float length(Vec3 a) { return std::sqrt(dot(a, a)); }
inline Vec3 normalized(Vec3 v, Vec3 otherwise = {0, 1, 0}) { const float l = length(v); return l > 1e-12f ? v * (1 / l) : otherwise; }
constexpr float mix(float a, float b, float t) { return a + (b - a) * t; }
constexpr Vec3 mix(Vec3 a, Vec3 b, float t) { return a + (b - a) * t; }
constexpr float smooth(float from, float to, float x) { const float t = std::clamp((x - from) / (to - from), 0.f, 1.f); return t * t * (3 - 2 * t); }
inline float distance_on_ground(Vec3 a, Vec3 b) { return std::hypot(a.x - b.x, a.z - b.z); }

// Random numbers of the presentation alone: the game's generator stays untouched.
class VisualRandom {
public:
    explicit VisualRandom(uint64_t seed) : state_(seed) {}
    float operator()(float low = 0, float high = 1) {
        uint64_t z = state_ += 0x9e3779b97f4a7c15ull;
        z = (z ^ z >> 30) * 0xbf58476d1ce4e5b9ull;
        z = (z ^ z >> 27) * 0x94d049bb133111ebull;
        return low + (high - low) * float((z ^ z >> 31) >> 40) / float(1 << 24);
    }
private:
    uint64_t state_;
};
} // namespace airxonix
