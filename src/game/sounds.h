#pragma once
// The sounds by what they are used for; the values are the places in the edition's sound bank. Music tracks stand below.

namespace airxonix::game {
namespace sounds {
inline constexpr int MineTurns = 0, MinesMeet = 1, BallHitsWall = 2, BallsMeet = 3,
    PlayerCrashed = 4,
    Explosion = 5,                              // also when the player begins to fall and when the level's title leaves
    AreaCaptured = 6,
    PlayerEngine = 7,                           // a loop
    TrailBegins = 8, PlayerLands = 9,
    ScoreTaken = 10, TimeTaken = 11, LifeTaken = 12, SlowTaken = 13,
    BonusBursts = 14,
    BonusFalls = 15,                            // a loop
    BonusLands = 16,
    PlayerFalls = 17,                           // a loop
    TimeRunsOut = 18,                           // a loop
    TrailCatchesFire = 19, LevelTitle = 20,
    NextLine = 21, Confirm = 22,                // in the menus
    ModeComplete = 23, Laughter = 24, LevelComplete = 25, Welcome = 26,
    CellBroken = 27,                            // the first of four, taken in turn
    GameOver = 31, LifeSign = 32, BonusSign = 33, ChaserBeeps = 34, DiggerWorks = 35, TimeSign = 36, SlowSign = 37, AcceleratorSign = 38,
    SurpriseTaken = 48, AcceleratorTaken = 49,
    // ---- spoken comments ----
    CommentOut = 39, CommentByeBye = 40, CommentStart = 41, CommentLetsGo = 42, CommentAaah = 43, CommentOhOh = 44,
    CommentYes = 45, CommentCool = 46, CommentThatsIt = 47, CommentComeOn = 51, CommentOyOy = 52;
}
namespace music {
inline constexpr int MainMenu = 0, PagesAndEnd = 7;
}
} // namespace airxonix::game
