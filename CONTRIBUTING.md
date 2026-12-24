# Contributing

- Read [AGENTS.md](AGENTS.md): layout, conventions, hard rules.
- **Never add game files**, art, sound, levels or text from the game, decompiler output, or anything derived from them, also
  not in issues. Describe formats and addresses in your own words. `packaging/check_repository.py` checks tracked and new files.
- The native game has no registration. Changes that analyse or avoid the check in the original program are not accepted.
- Do not copy code from projects without a licence. Reused code goes into a `third_party` directory with its licence and gets
  an entry in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
- State how you know something: address, measurement, or "hypothesis".
- Behaviour that differs from the original belongs behind an option that Classic mode leaves off. After a change of behaviour in `src/game` or
  `src/engine`, `airxonix-lockstep` must still find no difference, or the difference is listed in
  [docs/port-status.md](docs/port-status.md) under "Differences on purpose".
- Nothing in `runtime/axy-runtime` may depend on a particular game.

Before a pull request:

```sh
scripts/build.sh
scripts/build.sh --clang
python3 packaging/check_repository.py
shellcheck --severity=warning packaging/*.sh packaging/container/*.sh packaging/AppRun* scripts/*.sh
```

If you own the game, also `scripts/test.sh --game DIR`, and for changes of the game or engine the same tests in a build with the
original as the judge: `scripts/build.sh --preset linux-reference --no-test`, then
`scripts/test.sh --preset linux-reference --game DIR`. Tests use synthetic data; one that needs the game or a GPU skips itself
without them, and a skipped test is never reported as passed. More: [docs/building.md](docs/building.md),
[docs/ci.md](docs/ci.md).

For a bug report, give the distribution, kernel, GPU and driver, and the file written by
`airxonix-native --export-diagnostics FILE`.
