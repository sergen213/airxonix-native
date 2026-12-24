#pragma once
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include "gfx/frame.h"

namespace axy::render {
using gfx::Vec3;
constexpr Vec3 operator+(Vec3 a, Vec3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
constexpr Vec3 operator-(Vec3 a, Vec3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
constexpr Vec3 operator*(Vec3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
constexpr Vec3 operator*(Vec3 a, Vec3 b) { return {a.x * b.x, a.y * b.y, a.z * b.z}; }
constexpr float dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
constexpr Vec3 cross(Vec3 a, Vec3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline float length(Vec3 v) { return std::sqrt(dot(v, v)); }
inline Vec3 normalize(Vec3 v, Vec3 otherwise = {0, 1, 0}) { const float l = length(v); return l > 1e-20f ? v * (1 / l) : otherwise; }
constexpr Vec3 lerp(Vec3 a, Vec3 b, float t) { return a + (b - a) * t; }
constexpr Vec3 min(Vec3 a, Vec3 b) { return {std::min(a.x, b.x), std::min(a.y, b.y), std::min(a.z, b.z)}; }
constexpr Vec3 max(Vec3 a, Vec3 b) { return {std::max(a.x, b.x), std::max(a.y, b.y), std::max(a.z, b.z)}; }

struct Mat4 { float m[16]{}; }; // column major, as GLSL reads it

// Reversed depth with an infinite far plane: depth = near / distance.
inline Mat4 view_projection(const gfx::Camera& c, float jitter_x = 0, float jitter_y = 0) {
    Mat4 r;
    const auto row = [&](int i, Vec3 axis, float scale, float plus) {
        const Vec3 a = axis * scale + c.forward * plus;
        r.m[i] = a.x; r.m[4 + i] = a.y; r.m[8 + i] = a.z; r.m[12 + i] = -dot(a, c.position);
    };
    row(0, c.right, 1 / c.tan_x, jitter_x);
    row(1, c.down, 1 / c.tan_y, jitter_y);
    r.m[14] = c.near_z;
    row(3, c.forward, 1, 0);
    return r;
}

inline float half_to_float_scale(int e) { return std::ldexp(1.f, e); }
inline uint16_t to_half(float v) {
    const uint32_t b = std::bit_cast<uint32_t>(v), sign = b >> 16 & 0x8000;
    const int e = int(b >> 23 & 255) - 112;
    if (e <= 0) return uint16_t(sign | uint32_t(std::lround(std::fabs(v) * half_to_float_scale(24))));
    if (e >= 31) return uint16_t(sign | 0x7bff);
    return uint16_t(sign + (uint32_t(e) << 10) + ((b >> 13 & 0x3ff) + (b >> 12 & 1)));
}
inline uint32_t pack_half2(float a, float b) { return uint32_t(to_half(a)) | uint32_t(to_half(b)) << 16; }

inline uint32_t pack_octahedral(Vec3 n) {
    const float s = 1 / std::max(std::fabs(n.x) + std::fabs(n.y) + std::fabs(n.z), 1e-20f);
    float x = n.x * s, y = n.y * s;
    if (n.z < 0) {
        const float ox = (1 - std::fabs(y)) * (x < 0 ? -1.f : 1.f);
        y = (1 - std::fabs(x)) * (y < 0 ? -1.f : 1.f);
        x = ox;
    }
    const auto snorm = [](float v) { return uint32_t(uint16_t(int16_t(std::lround(std::clamp(v, -1.f, 1.f) * 32767)))); };
    return snorm(x) | snorm(y) << 16;
}

inline float srgb_to_linear(float v) { return v <= 0.04045f ? v / 12.92f : std::pow((v + 0.055f) / 1.055f, 2.4f); }
inline float linear_to_srgb(float v) { return v <= 0.0031308f ? v * 12.92f : 1.055f * std::pow(v, 1 / 2.4f) - 0.055f; }

inline uint64_t hash_bytes(const void* data, size_t bytes, uint64_t seed) {
    const auto* p = static_cast<const std::byte*>(data);
    const auto mix = [](uint64_t a, uint64_t b) { const auto m = static_cast<unsigned __int128>(a) * b; return uint64_t(m) ^ uint64_t(m >> 64); };
    constexpr uint64_t k0 = 0x9e3779b97f4a7c15ull, k1 = 0xe7037ed1a0b428dbull;
    uint64_t h = seed ^ mix(bytes ^ k0, k1), a = 0, b = 0;
    for (; bytes >= 16; bytes -= 16, p += 16) { std::memcpy(&a, p, 8); std::memcpy(&b, p + 8, 8); h = mix(a ^ k0 ^ h, b ^ k1); }
    a = b = 0;
    std::memcpy(&a, p, std::min<size_t>(bytes, 8));
    if (bytes > 8) std::memcpy(&b, p + 8, bytes - 8);
    return mix(a ^ k1 ^ h, b ^ k0);
}
} // namespace axy::render
