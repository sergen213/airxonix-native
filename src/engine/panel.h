#pragma once
// Numbers and small pictures drawn over the game, in pixels of the original's screen.
#include <array>
#include <cstdint>
#include <vector>
#include "engine/mesh.h"
#include "gfx/frame.h"

namespace airxonix::reference { struct EngineAccess; }
namespace airxonix::engine {
class Canvas;
class Panel {
public:
    struct DigitStrip {                 // the ten digits side by side in the texture, and the size of one on the screen
        float u_left = 0, u_right = 0, v_top = 0, v_bottom = 0;
        float advance = 0, height = 0;
    };
    struct Picture { float x, y, width, height, u, v, texture_width, texture_height; };
    void set_up(const DigitStrip&);                                                    // InitInfPanel; forgets the pictures
    void add_picture(const Picture&);                                                  // AddInfPicture: stays until set_up()
    void clear_counters() { counter_vertices_.clear(); }                               // InitInfCounters
    void add_counter(uint32_t value, int digits, float x, float y, uint32_t colour);   // AddInfCounter: up to 8 digits
    void draw(Canvas&) const;                                                          // ShowInfPanel
    // BuildNumberObject: lies on the ground, the first digit begins at 0. Every call makes a new mesh with an id of its own.
    Mesh number_mesh(uint32_t value, int digits, float digit_width, float digit_height, float shade) const;
private:
    friend struct airxonix::reference::EngineAccess;
    static constexpr int kMostDigits = 8, kNumberMeshDigits = 6;
    using Digits = std::array<uint8_t, kMostDigits>;
    static Digits split(uint32_t value, int digits);

    std::array<float, 11> digit_edges_u_{};
    float digit_top_v_ = 0, digit_bottom_v_ = 0, digit_advance_ = 0, digit_height_ = 0;
    std::vector<axy::gfx::TlVertex> counter_vertices_, picture_vertices_; // four for each digit and picture
};
} // namespace airxonix::engine
