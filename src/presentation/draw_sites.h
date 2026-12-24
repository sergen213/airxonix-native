#pragma once
// Return addresses (reference build) that tell which part of the game made a draw. See docs/rendering-analysis.md.
#include <algorithm>
#include <cstdint>
#include <initializer_list>
#include "gfx/frame.h"

namespace airxonix::draw_site {
using axy::gfx::WorldDraw;
inline constexpr uint32_t kBorder = 0x41e682;          // the frame around the field, its top only
inline constexpr uint32_t kBackdrop = 0x41e6d6;        // the patterned plane below the field
inline constexpr uint32_t kFrontPanel = 0x41e767;      // the lettering on the border's front side
inline constexpr uint32_t kObjectShadow = 0x41cf9e;    // projected silhouettes, first on the filled area, then on the floor
inline constexpr uint32_t kBallShadow = 0x420c8d;
inline constexpr uint32_t kShockWave = 0x41a224;       // additive square that grows around the player
inline constexpr uint32_t kMenuFloor = 0x411345, kMenuSky = 0x411365;
inline constexpr uint32_t kAdvertisement = 0x411e3c;   // the publisher's picture in the menu's lower right corner

// Each screen of a level draws its objects itself.
inline constexpr std::initializer_list<uint32_t> kBallDraws = {0x4189ea, 0x419412, 0x419e18, 0x41add3, 0x41b452, 0x41ba4c, 0x41c23e, 0x41cb7b};
inline constexpr std::initializer_list<uint32_t> kMineDraws = {0x418949, 0x419384, 0x419d86, 0x41ad36, 0x41c1b0, 0x41caed};
inline constexpr std::initializer_list<uint32_t> kGlints = {0x418a5e, 0x418a9c, 0x41948a, 0x4194c8, 0x419e8f, 0x419ecd, 0x41ae4b, 0x41ae89,
                                                            0x41b4c6, 0x41bac0, 0x41c2b6, 0x41c2f4, 0x41cbf3, 0x41cc31}; // painted highlights of balls and mines
inline constexpr std::initializer_list<uint32_t> kBonusDraws = {0x41883a, 0x418866, 0x418892, 0x4188be, 0x4188ea, 0x418916, 0x419343, 0x419d46, 0x41acf6, 0x41c16f, 0x41caad};
inline constexpr std::initializer_list<uint32_t> kTrailPosts = {0x418ccc, 0x41c39a, 0x41ccdb};
inline constexpr std::initializer_list<uint32_t> kDevice = {0x41eb2a, 0x41eb39, 0x41aeec};
inline constexpr uint32_t kDevicePartsBegin = 0x41eb2a, kDevicePartsEnd = 0x41ebe7; // rotor, body and lamps, all drawn around the device's position
inline constexpr std::initializer_list<uint32_t> kDeviceLamps = {0x41eb72, 0x41eb98, 0x41ebbf, 0x41ebe6};
inline constexpr std::initializer_list<uint32_t> kChaserBody = {0x413c9b, 0x41c3e0, 0x41cd21};
inline constexpr std::initializer_list<uint32_t> kChaserDome = {0x413d2d, 0x41c41a, 0x41cd5b};
inline constexpr std::initializer_list<uint32_t> kDigger = {0x4139fc, 0x413acd, 0x41c44e, 0x41c46c, 0x41cd8f, 0x41cdad};
inline constexpr std::initializer_list<uint32_t> kLabelDraws = {0x4140ae, 0x41414f};
inline constexpr std::initializer_list<uint32_t> kSigns = {0x41928e, 0x419c7f, 0x419c92, 0x41ac33, 0x41bde2, 0x41be1c, 0x41c0c2}; // "pause", "complete", ... in front of a camera of their own
inline constexpr std::initializer_list<uint32_t> kLevelTitle = {0x41bb65, 0x41bb9f}; // the same, but it adds light


// Menus, help and high scores: objects in front of a camera of their own.
inline constexpr std::initializer_list<uint32_t> kMenuBalls = {0x40f4cc, 0x40f4fa, 0x40faac, 0x40fada, 0x4108bd, 0x4108d1, 0x410d81, 0x4111c1, 0x412468, 0x41247b, 0x412ecb, 0x412f18};
inline constexpr std::initializer_list<uint32_t> kMenuMines = {0x40f3e7, 0x40f402, 0x40f41d, 0x40f43a, 0x40f45b, 0x40f476, 0x40fb34, 0x410959, 0x410970};
inline constexpr std::initializer_list<uint32_t> kMenuBonuses = {0x40f298, 0x40f2f4, 0x40fb8d, 0x40fbb9, 0x40fbe5, 0x40fc3e, 0x40fc69, 0x40fcb0};
inline constexpr std::initializer_list<uint32_t> kMenuDevice = {0x40fd86, 0x40fd99};
inline constexpr std::initializer_list<uint32_t> kMenuLamps = {0x40fdcf, 0x40fe06, 0x40fe3d, 0x40fe73};
inline constexpr std::initializer_list<uint32_t> kMenuButtons = {0x410838, 0x4123f3, 0x41242a, 0x412d37, 0x412d71, 0x412d9a, 0x412ef5};

// Particles.
inline constexpr std::initializer_list<uint32_t> kCrumbs = {0x4139d2, 0x415de5, 0x416759, 0x41679d, 0x4167e1}; // pieces of the digger's way, of broken cells and of the device
inline constexpr std::initializer_list<uint32_t> kSparks = {0x415b72, 0x415bd3, 0x41660f}; // of the trail, mines, the chaser and bonuses

inline bool is(const WorldDraw& d, std::initializer_list<uint32_t> sites) { return std::ranges::find(sites, d.caller) != sites.end(); }
constexpr bool within(const WorldDraw& d, uint32_t begin, uint32_t end) { return d.caller >= begin && d.caller < end; }
// Six functions, each for one kind of surface: 0x41d0b0 rising tops, 0x41d2b0 tops, 0x41d490 floor, 0x41d680 ... 0x41db9f walls
// facing the viewer, the right and the left, 0x41dba0 ... 0x41df6f the strip of shadow a wall throws on the floor.
constexpr bool is_floor(const WorldDraw& d) { return within(d, 0x41d490, 0x41d680); }
constexpr bool is_wall_shadow(const WorldDraw& d) { return within(d, 0x41dba0, 0x41df70); }
constexpr bool is_territory(const WorldDraw& d) { return within(d, 0x41d0b0, 0x41d490) || within(d, 0x41d680, 0x41dba0); }
// Everything of the field that Enhanced builds itself.
constexpr bool is_field(const WorldDraw& d) { return d.caller == kBorder || within(d, 0x41d0b0, 0x41df70); }
constexpr bool is_menu(const WorldDraw& d) { return within(d, 0x40e8a0, 0x4135d0); }
constexpr bool is_game_menu_button(const WorldDraw& d) { return within(d, 0x41c88d, 0x41c9f8); }
} // namespace airxonix::draw_site
