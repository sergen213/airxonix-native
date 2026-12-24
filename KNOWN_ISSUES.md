# Known issues

## Limits

- **Six builds of 1.37** are supported (`docs/edition-comparison.md`). Any other `program.exe` is imported as an unknown edition and not
  started. Two more builds are known to exist (an Italian and an Israeli release); nobody has tried them here.
- **One running game per profile.** A second start with the same profile is refused.
- **Without `music/29.mus`** there are no sound effects.
- **Checkpoints** exist only while the program runs.
- **Replays from the first development versions** (file version 1) still play, but cannot be checked for equality. If the start clock in their
  header is 65,536 or more, they may go another way than when they were recorded.
- **OpenGL** has no ray tracing. On cards without ray tracing units it works in Vulkan, but slowly.
- The editor is in English only. Its pages for resources and original levels read `program.exe`, which the game itself does not need.

## Differences from the original

- Game speed: at 60 pictures per second the original ran at 96 % of the time on its clock. Here game time equals real time at the default
  speed option.
- On wide screens more of the surroundings is visible. The field, the camera height and the rules are the same.
- The sound output "clean" is about 2 dB quieter where many loud sounds overlap: it limits where the original clips.
- A trail stops growing at 512 cells. In the original, a longer one overwrote other variables of the program.
- Further small ones: `docs/port-status.md`, "Differences on purpose".

## Behaviour of the original that was kept

- If the time runs out in the step that completes the level, the life is lost.
- A saved game with no restarts left that is loaded during play gets unlimited restarts.

## Not verified

- Steam Deck
- AMD and Intel graphics cards, and cards with ray tracing units
- HDR on a real screen
- Physical controllers; a virtual one was tried
- The sound by ear; it was compared by numbers only

## Graphics drivers

- Creating many Vulkan devices at the same moment can fail with `VK_ERROR_INITIALIZATION_FAILED` (NVIDIA 580). Tests that use the graphics
  card therefore run one after the other.
- If the device is lost twice, the classic picture stays on until the next start. If the picture stops altogether, start with `--safe-mode`.
