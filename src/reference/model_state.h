// Guest-memory map of what AirXonix 1.37 draws: models, textures, light, shadows and the counter panel
// (program.exe, Milka English build, image base 0x400000, no relocations). Other builds are shifted; see builds.h.
//
// Every k… address constant is a guest virtual address, never a host pointer. A "mesh" is what RenderObject receives, an
// "object" is the model it was made from (GuestObject). The camera, the field and the actors are in field_state.h, the
// engine's own variables (view, projection, light vector) in the EngineMap of adapter.cpp.
//
// The evidence is in docs/rendering-analysis.md, which also lists every draw call.
#pragma once

#include <cstddef>
#include <cstdint>

#include "reference/field_state.h"

namespace airxonix {

// ---------------------------------------------------------------------------------------------
// Records
// ---------------------------------------------------------------------------------------------
#pragma pack(push, 1)

struct ModelVertex {
    float x, y, z;
    float normal_x, normal_y, normal_z;
    float u, v;
};
static_assert(sizeof(ModelVertex) == 32);

// A model that was assembled at the start of the program and never changes.
struct GuestObject {
    uint32_t vertex_count;
    uint32_t model_vertices;   // ModelVertex[]
    uint32_t turned_vertices;  // ModelVertex[], written by RotateObjectX/Y/Z before LightObject
    uint32_t mesh;             // Mesh, the lit result that is drawn
};
static_assert(sizeof(GuestObject) == 16);

// Mesh: uint32 vertex count, LitVertex[count], then faces {uint32 corners, 3 or 4; uint32 vertex index * 44 each}; 0 ends.
struct LitVertex {
    float x, y, z;
    float u, v;
    float shade;  // 0 … 1, multiplied with the colour of SetRGB
};
static_assert(sizeof(LitVertex) == 24);

#pragma pack(pop)

// ---------------------------------------------------------------------------------------------
// Models
// ---------------------------------------------------------------------------------------------
// Pointers to a Mesh. RenderObject receives the value stored here, so a draw is recognised by comparing with it.
inline constexpr uint32_t kPlayerBodyMesh = 0x57FEF0;
inline constexpr uint32_t kPlayerRotorMesh = 0x57EE38;
inline constexpr uint32_t kPlayerLampMesh = 0x5AFF6C;       // drawn four times on a circle
inline constexpr uint32_t kMineMesh = 0x579A18;
inline constexpr uint32_t kChaserMesh = 0x5799C0;
inline constexpr uint32_t kChaserDomeMesh = 0x57DDA4;
inline constexpr uint32_t kDiggerBodyMesh = 0x5AFF30;
inline constexpr uint32_t kDiggerSpikesMesh = 0x57DD98;
inline constexpr uint32_t kTrailPostMesh = 0x57DDA0;
inline constexpr uint32_t kBurningTrailPostMesh = 0x57DBAC;
inline constexpr uint32_t kBallMeshes = 0x57DBB0;           // [4], index = BallKind
inline constexpr uint32_t kBonusMeshes = 0x57DA4C;          // [kBonusCount], index = BonusKind
inline constexpr uint32_t kBonusLabelMeshes = 0x5799DC;     // [kBonusLabelCount]
inline constexpr uint32_t kBannerMeshes = 0x579A28;         // [9], index = Banner
inline constexpr uint32_t kLogoMeshes = 0x57DB80;           // [7], index = LogoPart
inline constexpr uint32_t kMenuButtonMeshes = 0x5AFF34;     // [14], index = MenuButton
inline constexpr uint32_t kSliderRailMesh = 0x579A24;       // rail of the sliders in the options

// The objects behind them, in the same order: pointers to a GuestObject.
inline constexpr uint32_t kPlayerBodyObject = 0x57DBA4;
inline constexpr uint32_t kPlayerRotorObject = 0x57DBA0;
inline constexpr uint32_t kPlayerLampObject = 0x57DD9C;
inline constexpr uint32_t kMineObject = 0x57FEBC;
inline constexpr uint32_t kChaserObject = 0x5AFF2C;
inline constexpr uint32_t kChaserDomeObject = 0x57FEC8;
inline constexpr uint32_t kDiggerBodyObject = 0x57FEEC;
inline constexpr uint32_t kDiggerSpikesObject = 0x579A1C;
inline constexpr uint32_t kTrailPostObject = 0x57FEC4;
inline constexpr uint32_t kBurningTrailPostObject = 0x579A20;
inline constexpr uint32_t kBallObjects = 0x5799C8;
inline constexpr uint32_t kBonusObjects = 0x57EE20;
inline constexpr uint32_t kBonusLabelObjects = 0x5799A8;
inline constexpr uint32_t kBannerObjects = 0x5799F4;
inline constexpr uint32_t kLogoObjects = 0x57FECC;
inline constexpr uint32_t kMenuButtonObjects = 0x57FEF4;
inline constexpr uint32_t kSliderRailObject = 0x5799D8;

enum class Banner : uint32_t { Complete, Level, Pause, GameOver, QuitGame, Game, SaveGame, Return, LoadGame };
// The disc shows A on one side and R on the other: two of them circle the I. The cube is built but never drawn.
enum class LogoPart : uint32_t { SlantedStroke, RingOfO, PostOfN, PostOfI, LetterDisc, Cube, BrandPicture };
enum class MenuButton : uint32_t {
    NewGame, OptionsTitle, HighScores, Information, SetControlsUnused, Exit,  // main menu; the heading of the options
    GameSpeed, SoundVolume, MusicVolume, Speech, SetControls, Return,         // options, in the order of OptionsLine
    SpeechOn, SpeechOff,
};

// These are a Mesh themselves, not a pointer to one.
inline constexpr uint32_t kBorderMesh = 0x57DDA8;           // frame of the field
inline constexpr uint32_t kBackgroundMesh = 0x57DA68;       // moving picture around the field, y = -0.04
inline constexpr uint32_t kShadowMesh = 0x579A4C;           // work area of draw_shadow, 0x41CEE0
inline constexpr uint32_t kBallShadowMesh = 0x57DBC0;       // disc with 14 corners
inline constexpr uint32_t kHighlightMesh = 0x4404C8;        // glint of ProcessBlk
inline constexpr uint32_t kMenuGroundMesh = 0x53FB70;
inline constexpr uint32_t kMenuSkyMesh = 0x53FD08;

// LitVertex[], four for each quad, drawn with RenderSquares.
inline constexpr uint32_t kFieldDrawVertices = 0x57FF2C;    // work area of all field parts
inline constexpr uint32_t kNamePlateVertices = 0x43E3B8;    // the plate with the name in front of the field
inline constexpr uint32_t kShockWaveVertices = 0x577FC0;

// ---------------------------------------------------------------------------------------------
// Field and light
// ---------------------------------------------------------------------------------------------
// Set once at the start. Shades of the field are fixed numbers, only the floor follows the light.
inline constexpr uint32_t kFloorShade = 0x5AFF70;           // float, 0.69 = (ambient + downward light) * 0.9
inline constexpr uint32_t kFilledTopShade = 0x57EDF4;       // float, 0.8
inline constexpr uint32_t kFrontWallShade = 0x57EDF8;       // float, 0.5
inline constexpr uint32_t kLeftWallShade = 0x57EDFC;        // float, 0.4
inline constexpr uint32_t kRightWallShade = 0x57EE00;       // float, 0.6
inline constexpr uint32_t kWallShadowShade = 0x57EE08;      // float, 0.35
inline constexpr uint32_t kShadowShade = 0x5AFF74;          // float, 0.5 on filled ground, 0.35 on the floor
inline constexpr uint32_t kShadowPlaneHeight = 0x57FEC0;    // float, 0.008 or 0
inline constexpr uint32_t kShadowShiftX = 0x43E34C;         // float, 0.5: shift in x per unit of height
inline constexpr uint32_t kShadowShiftZ = 0x43E350;         // float, 0.5
inline constexpr uint32_t kBackgroundScroll = 0x57DA7C;     // float, 0 … 1, + 0.0001 per ms

// CreateLight(azimuth, elevation, strength, ambient) during play. The light travels along (0.5, -0.71, 0.5).
inline constexpr float kPlayLightAzimuth = 0.785398f, kPlayLightElevation = -0.785398f;
inline constexpr float kPlayLightStrength = 0.8f, kPlayLightAmbient = 0.2f;

// ---------------------------------------------------------------------------------------------
// Textures
// ---------------------------------------------------------------------------------------------
// Page of SetTexture. Atlas: 256 x 256, holds everything that is not a repeated surface. The four translated Milka builds
// have a fifth page of 256 x 256 for the characters of the text screens.
enum class TexturePage : uint32_t { Floor = 0, Background = 1, Filled = 2, Atlas = 3, Characters = 4 };
inline constexpr uint32_t kMenuGroundPage = 0, kMenuSkyPage = 1;

// Tags of the pictures in use, four characters as one number.
inline constexpr uint32_t kLevelFloorPicture = 0x5AFF90;
inline constexpr uint32_t kLevelBackgroundPicture = 0x5B1CB8;
inline constexpr uint32_t kLevelFilledPicture = 0x5AFF94;   // filled area, walls and frame
inline constexpr uint32_t kMenuGroundPicture = 0x5B1CB4;
inline constexpr uint32_t kMenuSkyPicture = 0x5AFF9C;

struct LevelPictures { uint32_t background, floor, filled, times_used; };
static_assert(sizeof(LevelPictures) == 16);
struct MenuPictures { uint32_t sky, ground, unused, times_used; };
static_assert(sizeof(MenuPictures) == 16);
inline constexpr uint32_t kLevelPictureSets = 0x43E498;     // LevelPictures[12]; one of the least used is drawn by lot
inline constexpr uint32_t kMenuPictureSets = 0x43E418;      // MenuPictures[8]

// ---------------------------------------------------------------------------------------------
// Counter panel
// ---------------------------------------------------------------------------------------------
// int, pixels of the screen: upper left corner of the first digit. Set once by build_counter_panel, 0x421BC0.
inline constexpr uint32_t kLivesCounterX = 0x5AFFB0;
inline constexpr uint32_t kLivesCounterY = 0x5AFFB4;
inline constexpr uint32_t kTimeCounterX = 0x5AFFBC;
inline constexpr uint32_t kTimeCounterY = 0x5AFFC0;
inline constexpr uint32_t kLevelCounterX = 0x5AFFCC;
inline constexpr uint32_t kLevelCounterY = 0x5AFFD0;
inline constexpr uint32_t kPercentCounterX = 0x5AFFD4;
inline constexpr uint32_t kPercentCounterY = 0x5AFFD8;
inline constexpr uint32_t kScoreCounterX = 0x5AFFC4;
inline constexpr uint32_t kScoreCounterY = 0x5AFFC8;
inline constexpr uint32_t kShownScore = 0x5AFFDC;           // int, runs up to kScore by 1 per ms
inline constexpr uint32_t kShownTimeLeftMs = 0x5AFFE0;      // int, runs to kTimeLeftMs by 32 per ms
inline constexpr uint32_t kCounterBlinkPhase = 0x5B1E10;    // int, 0 … 127; brightness of a blinking counter is 128 more
inline constexpr int kBlinkBelowLives = 2;
inline constexpr int kBlinkBelowTimeMs = 0x2801;

} // namespace airxonix
