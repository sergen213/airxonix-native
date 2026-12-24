# Continuous integration

Three GitHub Actions workflows in `.github/workflows`. None of them has or needs game files.

| Workflow | Started by | Does |
|---|---|---|
| `ci.yml` | push to `main`, pull request, by hand | builds with GCC and Clang on Arch Linux with warnings as errors, public tests, address and undefined-behaviour sanitizers; ShellCheck, packaging tests, `check_repository.py`, menu entries and AppStream data. The GCC job uses the preset `linux-reference`, so the development-only comparison with the original is built too; the Clang job builds what players get |
| `appimage.yml` | push to `main`, by hand | `build-in-container.sh`, `smoke-test.sh` in a clean Ubuntu, source archives; keeps the result as a workflow artifact |
| `release.yml` | **only by hand** | the two above, checks the files again, then creates a **draft** release |

Nothing is published automatically. `release.yml` must be started from an existing tag, with `draft` typed as confirmation, and
waits for approval of the `release` environment. **That environment must be created with required reviewers in the repository
settings first; without them GitHub does not ask.** It also needs release notes in `docs/release-notes/<tag>.md` without a
`DRAFT` line. A person reads the draft and publishes it.

The sanitizer job runs OpenGL on Mesa's software driver with `.github/lsan-drivers.supp`, which hides leak reports from Mesa's and LLVM's
libraries. The file explains where they come from and what else it hides.

Tests that need the game, a GPU or a display are skipped there, also every comparison with the original. They are run on a developer's computer
with `scripts/test.sh --game DIR`, see [testing.md](testing.md).

The workflows have not run on GitHub in this repository yet.

The same checks at home:

```sh
scripts/build.sh --preset linux-reference -- -DAXY_WERROR=ON
scripts/build.sh --clang -- -DAXY_WERROR=ON
python3 packaging/check_repository.py
shellcheck --severity=warning packaging/*.sh packaging/container/*.sh packaging/AppRun* scripts/*.sh scripts/tests/*.sh
LSAN_OPTIONS="suppressions=$PWD/.github/lsan-drivers.supp:print_suppressions=0" LIBGL_ALWAYS_SOFTWARE=1 scripts/build.sh --preset linux-asan
```
