#pragma once
// Which part of the game draws something. Travels with every recorded object, so that the modern renderer can treat a mine
// as a mine. The reference adapter maps the original's 181 calls to these names (docs/rendering-analysis.md).
#include <cstdint>

namespace airxonix {
enum class DrawSite : uint32_t {
    Unknown,
    // ---- the field ----
    Border, NamePlate /* lettering on the border's front side */, Background /* patterned plane below the field */,
    Floor, FilledTops, RisingTops, FarWalls, LeftWalls, RightWalls, LeftWallShadows, NearWallShadows,
    ObjectShadow /* projected silhouettes, on the filled area or the floor */, BallShadow,
    // ---- things on it ----
    Ball, Mine, Glint /* painted highlight of a ball or mine */, Bonus, TrailPost, BurningTrailPost,
    DeviceRotor, DeviceBody, DeviceLamp, DeviceWreck /* the rotor that flies off */,
    ChaserBody, ChaserDome, DiggerBody, DiggerSpikes,
    Label /* sign that rises from a bonus */, Sign /* "pause", "complete" ... in front of a camera of their own */,
    LevelTitle, LevelNumber, GameMenuButton,
    Crumbs /* pieces of broken cells, of the digger's way, of the device */, Sparks /* of the trail, mines, the chaser, bonuses */, ShockWave,
    // ---- menus, help, scores ----
    MenuGround, MenuSky, MenuBackdrop /* flat picture behind text pages */, MenuTitle /* the word and what circles around it */, BrandPicture,
    MenuButton, MenuSlider, MenuBall, MenuMine, MenuBonus, MenuDevice, MenuLamp,
    Count
};
} // namespace airxonix
