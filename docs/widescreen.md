# Wide pictures

The original calculates a 4:3 view. The native engine (`Canvas::Shape::aspect`) widens the field of view sideways and leaves the vertical one alone, so the field has the
same size and the same place at every aspect ratio and nothing of it is cut off; only surroundings are added at the sides. Rules of the
game never see the width: the field, speeds and collisions are the same.

`src/presentation/hud.cpp` and `backdrop.cpp` put the rest in order once per finished frame. At 4:3 they change nothing. They work for Classic and Enhanced alike.

| What | How it behaves |
|---|---|
| Digits and "Level:" of the counter panel | The engine lays them out in 40 columns, which grow with the width. Each quad gets its 4:3 width back and keeps its distance to its own corner. |
| Heart and clock | The engine keeps them square by enlarging both directions. They shrink in both. |
| Size of the counters | `graphics.counter_scale` (0.75 to 2) enlarges each one towards its own corner, in Classic too; it stops before the left and the right ones meet. |
| Black plates behind the counters | Stay in Classic. In Enhanced `graphics.clean_counters` cuts digits, words and pictures out of the game's own page (brightness becomes opacity), at three times the size and on a soft dark outline (`src/presentation/counters.cpp`). Only what a frame shows is prepared, so the wider words of the translated builds work as well. If a page cannot be read, the plates stay. |
| Text pages (choice of the game, saved games, scores, help) | One page of 4:3 in the middle; 3D objects beside the text are in the middle already. |
| Pattern behind text pages | Fills the width and repeats more often. A single picture would lose its top and bottom instead of being stretched. |
| Main menu, options | Buttons and title stay in the middle. The publisher's picture moves with the lower right corner. Floor and sky go on to both sides. |
| Plane below the field | Ends at x = 0 and 1 in the original, which shows as black corners from about 21:9 on. It goes on for four units on both sides with the same pattern. |
| Signs ("Pause", "Complete", "Game over", the menu during a game) | In front of a camera of their own, in the middle. |

The transformed vertices of a widened plane are calculated anew from the recorded camera (clipped at the picture's edges; z is the
distance, rhw its inverse, as the engine writes them), so the exact Classic picture and the world geometry agree.

Balls near the edge of a very wide picture look longer than high. That is perspective, not stretching: they are spheres in the scene, and
the original shows the same in the corners of its 4:3 picture.

Tests: `WidePicture.*` in `tests/presentation` at 4:3, 16:10, 16:9, 21:9 and 32:9 with made-up frames.
