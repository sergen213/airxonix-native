#include "reference/draw_site_map.h"
#include <algorithm>
#include <iterator>

namespace airxonix::reference {
namespace {
// Draws from `first` to `last`, both return addresses of a drawing call.
struct Range { uint32_t first, last; DrawSite site; };
constexpr Range kRanges[] = {
    {0x40f20b, 0x40f20b, DrawSite::MenuBackdrop}, {0x40f298, 0x40f2f4, DrawSite::MenuBonus}, {0x40f3e7, 0x40f476, DrawSite::MenuMine}, {0x40f4cc, 0x40f4fa, DrawSite::MenuBall},
    {0x40f7d9, 0x40f7d9, DrawSite::MenuBackdrop},
    {0x40fa3e, 0x40fa3e, DrawSite::MenuBackdrop}, {0x40faac, 0x40fada, DrawSite::MenuBall}, {0x40fb34, 0x40fb34, DrawSite::MenuMine}, {0x40fb8d, 0x40fcb0, DrawSite::MenuBonus},
    {0x40fd86, 0x40fd99, DrawSite::MenuDevice}, {0x40fdcf, 0x40fe73, DrawSite::MenuLamp},
    {0x410800, 0x410800, DrawSite::MenuBackdrop}, {0x410838, 0x410838, DrawSite::MenuButton}, {0x4108bd, 0x4108d1, DrawSite::MenuBall}, {0x410959, 0x410970, DrawSite::MenuMine},
    {0x410cf1, 0x410cf1, DrawSite::MenuBackdrop}, {0x410d81, 0x410d81, DrawSite::MenuBall},
    {0x411131, 0x411131, DrawSite::MenuBackdrop}, {0x4111c1, 0x4111c1, DrawSite::MenuBall},
    {0x411345, 0x411345, DrawSite::MenuGround}, {0x411365, 0x411365, DrawSite::MenuSky}, {0x411576, 0x411dd1, DrawSite::MenuTitle}, {0x411e3c, 0x411e3c, DrawSite::BrandPicture},
    {0x4123f3, 0x41242a, DrawSite::MenuButton}, {0x412468, 0x41247b, DrawSite::MenuBall},
    {0x412d37, 0x412d9a, DrawSite::MenuButton}, {0x412dee, 0x412dee, DrawSite::MenuSlider}, {0x412ecb, 0x412ecb, DrawSite::MenuBall}, {0x412ef5, 0x412ef5, DrawSite::MenuButton}, {0x412f18, 0x412f18, DrawSite::MenuBall},
    {0x4139d2, 0x4139d2, DrawSite::Crumbs}, {0x4139fc, 0x4139fc, DrawSite::DiggerBody}, {0x413acd, 0x413acd, DrawSite::DiggerSpikes},
    {0x413c9b, 0x413c9b, DrawSite::ChaserBody}, {0x413d2d, 0x413d2d, DrawSite::ChaserDome}, {0x4140ae, 0x41414f, DrawSite::Label},
    {0x415b72, 0x415bd3, DrawSite::Sparks}, {0x415de5, 0x415de5, DrawSite::Crumbs}, {0x41660f, 0x41660f, DrawSite::Sparks}, {0x416759, 0x4167e1, DrawSite::Crumbs},
    // play
    {0x41883a, 0x418916, DrawSite::Bonus}, {0x418949, 0x418949, DrawSite::Mine}, {0x4189ea, 0x4189ea, DrawSite::Ball}, {0x418a5e, 0x418a9c, DrawSite::Glint}, {0x418ccc, 0x418ccc, DrawSite::TrailPost},
    // level cleared
    {0x41928e, 0x41928e, DrawSite::Sign}, {0x419343, 0x419343, DrawSite::Bonus}, {0x419384, 0x419384, DrawSite::Mine}, {0x419412, 0x419412, DrawSite::Ball}, {0x41948a, 0x4194c8, DrawSite::Glint},
    // last level of a group cleared
    {0x419c7f, 0x419c92, DrawSite::Sign}, {0x419d46, 0x419d46, DrawSite::Bonus}, {0x419d86, 0x419d86, DrawSite::Mine}, {0x419e18, 0x419e18, DrawSite::Ball}, {0x419e8f, 0x419ecd, DrawSite::Glint},
    {0x41a224, 0x41a224, DrawSite::ShockWave},
    // life lost
    {0x41ac33, 0x41ac33, DrawSite::Sign}, {0x41acf6, 0x41acf6, DrawSite::Bonus}, {0x41ad36, 0x41ad36, DrawSite::Mine}, {0x41add3, 0x41add3, DrawSite::Ball}, {0x41ae4b, 0x41ae89, DrawSite::Glint}, {0x41aeec, 0x41aeec, DrawSite::DeviceWreck},
    // level start, level title
    {0x41b452, 0x41b452, DrawSite::Ball}, {0x41b4c6, 0x41b4c6, DrawSite::Glint},
    {0x41ba4c, 0x41ba4c, DrawSite::Ball}, {0x41bac0, 0x41bac0, DrawSite::Glint}, {0x41bb65, 0x41bb65, DrawSite::LevelTitle}, {0x41bb9f, 0x41bb9f, DrawSite::LevelNumber},
    {0x41bde2, 0x41bde2, DrawSite::LevelTitle}, {0x41be1c, 0x41be1c, DrawSite::LevelNumber},
    // pause
    {0x41c0c2, 0x41c0c2, DrawSite::Sign}, {0x41c16f, 0x41c16f, DrawSite::Bonus}, {0x41c1b0, 0x41c1b0, DrawSite::Mine}, {0x41c23e, 0x41c23e, DrawSite::Ball}, {0x41c2b6, 0x41c2f4, DrawSite::Glint}, {0x41c39a, 0x41c39a, DrawSite::TrailPost},
    {0x41c3e0, 0x41c3e0, DrawSite::ChaserBody}, {0x41c41a, 0x41c41a, DrawSite::ChaserDome}, {0x41c44e, 0x41c44e, DrawSite::DiggerBody}, {0x41c46c, 0x41c46c, DrawSite::DiggerSpikes},
    // menu in a level
    {0x41c88d, 0x41c9f7, DrawSite::GameMenuButton}, {0x41caad, 0x41caad, DrawSite::Bonus}, {0x41caed, 0x41caed, DrawSite::Mine}, {0x41cb7b, 0x41cb7b, DrawSite::Ball}, {0x41cbf3, 0x41cc31, DrawSite::Glint}, {0x41ccdb, 0x41ccdb, DrawSite::TrailPost},
    {0x41cd21, 0x41cd21, DrawSite::ChaserBody}, {0x41cd5b, 0x41cd5b, DrawSite::ChaserDome}, {0x41cd8f, 0x41cd8f, DrawSite::DiggerBody}, {0x41cdad, 0x41cdad, DrawSite::DiggerSpikes},
    // the field
    {0x41cf9e, 0x41cf9e, DrawSite::ObjectShadow}, {0x41d271, 0x41d299, DrawSite::RisingTops}, {0x41d459, 0x41d481, DrawSite::FilledTops}, {0x41d642, 0x41d66e, DrawSite::Floor},
    {0x41d843, 0x41d86f, DrawSite::FarWalls}, {0x41d9da, 0x41da06, DrawSite::LeftWalls}, {0x41db6a, 0x41db96, DrawSite::RightWalls},
    {0x41dd13, 0x41dd3f, DrawSite::LeftWallShadows}, {0x41df30, 0x41df5c, DrawSite::NearWallShadows},
    {0x41e682, 0x41e682, DrawSite::Border}, {0x41e6d6, 0x41e6d6, DrawSite::Background}, {0x41e767, 0x41e767, DrawSite::NamePlate},
    {0x41eb2a, 0x41eb2a, DrawSite::DeviceRotor}, {0x41eb39, 0x41eb39, DrawSite::DeviceBody}, {0x41eb72, 0x41ebe6, DrawSite::DeviceLamp}, {0x420c8d, 0x420c8d, DrawSite::BallShadow},
};
static_assert(std::ranges::is_sorted(kRanges, {}, &Range::first));
constexpr std::string_view kNames[] = {
    "Unknown", "Border", "NamePlate", "Background", "Floor", "FilledTops", "RisingTops", "FarWalls", "LeftWalls", "RightWalls", "LeftWallShadows", "NearWallShadows", "ObjectShadow", "BallShadow",
    "Ball", "Mine", "Glint", "Bonus", "TrailPost", "BurningTrailPost", "DeviceRotor", "DeviceBody", "DeviceLamp", "DeviceWreck", "ChaserBody", "ChaserDome", "DiggerBody", "DiggerSpikes",
    "Label", "Sign", "LevelTitle", "LevelNumber", "GameMenuButton", "Crumbs", "Sparks", "ShockWave",
    "MenuGround", "MenuSky", "MenuBackdrop", "MenuTitle", "BrandPicture", "MenuButton", "MenuSlider", "MenuBall", "MenuMine", "MenuBonus", "MenuDevice", "MenuLamp",
};
static_assert(std::size(kNames) == size_t(DrawSite::Count));
} // namespace

DrawSite draw_site_of(uint32_t caller, bool burning) {
    const Range* after = std::ranges::upper_bound(kRanges, caller, {}, &Range::first);
    if (after == kRanges || caller > (after - 1)->last) return DrawSite::Unknown;
    const DrawSite site = (after - 1)->site;
    return site == DrawSite::TrailPost && burning ? DrawSite::BurningTrailPost : site;
}
std::string_view name_of(DrawSite s) { return s < DrawSite::Count ? kNames[size_t(s)] : "?"; }
} // namespace airxonix::reference
