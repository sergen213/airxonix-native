#include "engine/panel.h"
#include <algorithm>
#include "engine/canvas.h"

namespace airxonix::engine {
using axy::gfx::TlVertex;
namespace {
constexpr float kDepth = 0.02f, kInverseDepth = 50;
constexpr size_t kMostSquares = 32;                     // digits or pictures in one panel

constexpr auto square_indices(std::array<int, 6> corners) {
    std::array<uint16_t, kMostSquares * 6> indices{};
    for (size_t i = 0; i < indices.size(); ++i) indices[i] = uint16_t(i / 6 * 4 + size_t(corners[i % 6]));
    return indices;
}
constexpr auto kDigitIndices = square_indices({0, 1, 3, 0, 3, 2}), kPictureIndices = square_indices({0, 2, 1, 0, 3, 2});

void draw_squares(Canvas& canvas, std::span<const TlVertex> vertices, std::span<const uint16_t> indices) {
    const size_t squares = std::min(vertices.size() / 4, kMostSquares);
    canvas.draw_screen(vertices.first(squares * 4), indices.first(squares * 6));
}
} // namespace

// 0x40e110
void Panel::set_up(const DigitStrip& strip) {
    for (size_t digit = 0; digit < digit_edges_u_.size(); ++digit)
        digit_edges_u_[digit] = float(digit) * (strip.u_right - strip.u_left) * 0.1f + strip.u_left;
    digit_top_v_ = strip.v_top;
    digit_bottom_v_ = strip.v_bottom;
    digit_advance_ = strip.advance;
    digit_height_ = strip.height;
    picture_vertices_.clear();
}

// 0x40e290
void Panel::add_picture(const Picture& p) {
    const auto corner = [](float x, float y, float u, float v) { return TlVertex{x, y, kDepth, kInverseDepth, 0xffffff, 0, u, v}; };
    const float right = p.x + p.width, bottom = p.y + p.height, u_right = p.u + p.texture_width, v_bottom = p.v + p.texture_height;
    picture_vertices_.insert(picture_vertices_.end(),
                             {corner(p.x, p.y, p.u, p.v), corner(p.x, bottom, p.u, v_bottom), corner(right, bottom, u_right, v_bottom), corner(right, p.y, u_right, p.v)});
}

// From the highest digit down. A number that needs more digits than it gets begins with a 9; the original then draws a part
// of the texture beside the digits.
Panel::Digits Panel::split(uint32_t value, int digits) {
    static constexpr uint32_t kPlaceValues[kMostDigits] = {1, 10, 100, 1000, 10000, 100000, 1000000, 10000000};
    Digits result{};
    for (int i = 0; i < digits; ++i) {
        const uint32_t place = kPlaceValues[digits - 1 - i];
        result[size_t(i)] = uint8_t(std::min(value / place, 9u));
        value %= place;
    }
    return result;
}

// 0x40e3e0
void Panel::add_counter(uint32_t value, int digits, float x, float y, uint32_t colour) {
    const Digits number = split(value, digits);
    const float bottom = y + digit_height_;
    for (int i = 0; i < digits; ++i) {
        const float right = x + digit_advance_, u_left = digit_edges_u_[number[size_t(i)]], u_right = digit_edges_u_[number[size_t(i)] + 1u];
        const auto corner = [colour](float cx, float cy, float u, float v) { return TlVertex{cx, cy, kDepth, kInverseDepth, colour, 0, u, v}; };
        counter_vertices_.insert(counter_vertices_.end(),
                                 {corner(x, bottom, u_left, digit_bottom_v_), corner(x, y, u_left, digit_top_v_),
                                  corner(right, bottom, u_right, digit_bottom_v_), corner(right, y, u_right, digit_top_v_)});
        x = right;
    }
}

// 0x40e4b0
void Panel::draw(Canvas& canvas) const {
    draw_squares(canvas, counter_vertices_, kDigitIndices);
    draw_squares(canvas, picture_vertices_, kPictureIndices);
}

// 0x40e590. The original always sends the corners of six digits, though only those of the number belong to a polygon.
Mesh Panel::number_mesh(uint32_t value, int digits, float digit_width, float digit_height, float shade) const {
    const Digits number = split(value, digits);
    Mesh mesh;
    float x = 0;
    for (int i = 0; i < kNumberMeshDigits; ++i) {
        const bool used = i < digits;
        const float right = x + digit_width, light = used ? shade : 0;
        const float u_left = used ? digit_edges_u_[number[size_t(i)]] : 0, u_right = used ? digit_edges_u_[number[size_t(i)] + 1u] : 0;
        const float v_top = used ? digit_top_v_ : 0, v_bottom = used ? digit_bottom_v_ : 0;
        mesh.vertices.insert(mesh.vertices.end(), {{{x, 0, 0}, u_left, v_bottom, light}, {{x, 0, digit_height}, u_left, v_top, light},
                                                   {{right, 0, digit_height}, u_right, v_top, light}, {{right, 0, 0}, u_right, v_bottom, light}});
        const auto first = uint16_t(i * 4);
        if (used) mesh.polygons.push_back({{first, uint16_t(first + 1), uint16_t(first + 2), uint16_t(first + 3)}, 4});
        x = right;
    }
    return mesh;
}
} // namespace airxonix::engine
