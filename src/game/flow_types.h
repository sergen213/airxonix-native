#pragma once
// What all screens have in common. In the original every screen is a loop that ends its own pictures and calls other screens
// from its middle. Here a screen is an object with two functions:
//
//   Next run(Game&);        Goes on where the screen was left and returns when a picture is complete, when another screen is
//                           to run first, or when the screen is over. What the original keeps in local variables between
//                           two pictures is a member, so that a screen can be copied in the middle.
//   Shown shown() const;    What an onlooker may know about the last picture. Screens that never end a picture themselves
//                           (the whole program, a session) leave it out.
//
// A typical screen:
//
//   Next SomeScreen::run(Game& g) {
//       if (!begun) begin(g);                       // what stands before the original's loop
//       if (time_left < 0) return done();
//       ...                                         // one turn of the loop, up to RenderEnd
//       return picture();
//   }
//
// After `return call(OtherScreen{...})` run() is called again when the other screen is over; its result is then in
// g.flow.result. A screen that calls others has a `step` or `stage` member that tells where to go on.
#include <memory>
#include <optional>
#include "game/profile_records.h"

namespace airxonix::game {
struct Game;
struct ActivityBox;                                     // an Activity, which is not complete yet where the screens are defined

// What the player sees and may do, for the presentation and the autopilot. Never read by the game itself.
struct Shown {
    std::optional<FlowScreen> screen;
    int line = -1;                                      // the chosen line, in the high scores the table; -1 = there are no lines
    bool takes_keys = true;                             // false while a menu fades: keys pressed now are thrown away
    bool entering_name = false;                         // the high scores read characters
    bool closing = false;                               // the main menu fades out for good
};

// What run() of a screen did.
struct Next {
    enum Kind { Picture, Call, Done } kind = Picture;
    int result = 0;                                     // Done: the return value of the original's function
    std::shared_ptr<ActivityBox> screen;                // Call: runs next
};
inline Next picture() { return {}; }                    // everything is drawn; the game ends the picture
inline Next done(int result = 0) { return {Next::Done, result, {}}; }
template <class Screen> Next call(Screen);              // defined in flow.h

// The state a saved game holds, as the page for saving gets it.
struct SavedProgress { uint32_t mode = 0, level = 0; int score = 0, lives = 0, restarts_left = 0; };
} // namespace airxonix::game
