# Known issues

## Limits

- **The original program still runs** inside this version. The native rewrite is under way: `docs/port-status.md`.
- **Six builds of 1.37** are supported (`docs/edition-comparison.md`). Any other `program.exe` is imported as an unknown edition and not
  started. Two more builds are known to exist (an Italian and an Israeli release); nobody has tried them here.
- **One game per process and profile.** A second start with the same profile is refused.
- **Without `music/29.mus`** the game runs silently: the original program would crash at its first sound.
- **Checkpoints** exist only while the program runs. Restoring across a change of music leaks about 1 MiB of address space.
- **OpenGL** has no ray tracing. On cards without ray tracing units it works in Vulkan, but slowly.
- The editor is in English only.

## Differences from the original

- Game speed: at 60 pictures per second the original ran at 96 % of the time on its clock. Here game time equals real time at the default
  speed option.
- On wide screens more of the surroundings is visible. The field, the camera height and the rules are the same.
- The sound output "clean" is about 2 dB quieter where many loud sounds overlap: it limits where the original clips.

## Behaviour of the original that was kept

- A trail longer than 512 cells overwrites other variables of the program, from cell 515 on the position of the first ball.
- If the time runs out in the step that completes the level, the life is lost.
- A saved game with no restarts left that is loaded during play gets unlimited restarts.
- A program check can alter the score from level 8 on if the private data in `setup.bin` are damaged. This did not happen in any run.

## Graphics drivers

- Creating many Vulkan devices at the same moment can fail with `VK_ERROR_INITIALIZATION_FAILED` (NVIDIA 580). Tests that use the graphics
  card therefore run one after the other.
- If the device is lost twice, the classic picture stays on until the next start. If the picture stops altogether, start with `--safe-mode`.
