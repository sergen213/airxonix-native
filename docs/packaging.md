# Packaging

| File in `packaging/` | Purpose |
|---|---|
| `build-appimage.sh` | both AppImages and the portable archive from this machine's libraries |
| `build-in-container.sh` | the same inside Ubuntu 24.04: **the images to hand out** |
| `smoke-test.sh` | tries a finished image, here or in a clean Ubuntu 24.04 |
| `content_gate.py` | refuses game files and anything unexpected in an AppDir or image |
| `check_repository.py` | refuses game files, sound, pictures and decompiler output among tracked and new files |
| `bundle_runtime.py` | copies libraries, Qt plugins and their licence texts |
| `collect_sources.py` | packs and checks the source code of the bundled LGPL components |

```sh
packaging/build-in-container.sh                              # all packages and their .sha256 in dist/
AIRXONIX_GAME_DIR=~/AirXonix AXY_MEDIA=~/AirXonix.iso packaging/smoke-test.sh dist/AirXonix-Native-*-x86_64.AppImage
packaging/build-appimage.sh --bin-dir build/linux-release    # local use: package what is already built
```

`<version>` in the file names is the CMake version on a release tag, otherwise `<version>-dev.<commit>`, with `-dirty` for
uncommitted changes. `--help` lists the options of each script.

## Contents

| Image | Programs |
|---|---|
| `AirXonix-Native-<version>-x86_64.AppImage` | `airxonix-launcher`, `airxonix-native`, `innoextract` |
| `AirXonix-Editor-<version>-x86_64.AppImage` | `airxonix-editor`, and the programs it starts: `airxonix-trace` runs the game for its pages, `airxonix-render` draws with the graphics card, `airxonix-native` plays a level |
| `AirXonix-<version>-x86_64.tar.xz` | all of them, in one folder with one set of libraries |

The portable archive needs no installation and no FUSE: unpack it anywhere and start `airxonix` or `airxonix-editor`. It keeps settings and
imported games in the same places as the AppImages.

The programs contain the native game. Nothing in a package can load or run a Windows program: the development-only reference
(`AXY_BUILD_REFERENCE`) is off in these builds, and the content gate refuses its programs and any trace of its runtime. The user's `program.exe` is
only read, as a file, and may be deleted after the import.

All also hold a menu entry, AppStream data, the icon, SDL3, libarchive, OpenSSL's libcrypto, Qt 6 with the Wayland, xcb and
offscreen platforms, what these need, and all licence texts. innoextract is upstream's 1.9 binary with boost, lzma, bzip2 and
zlib linked in; it needs only glibc 2.6 and lies beside the programs, where the importer looks first.

Taken from the host: C and C++ runtime, GPU drivers and loaders (OpenGL, Vulkan), X11 and Wayland client libraries, audio,
D-Bus, fontconfig and freetype.

Without arguments the main image starts the launcher; any arguments go to `airxonix-native`. The editor image passes its
arguments to `airxonix-editor`. No library path is exported to child programs.

## Which image for whom

| Build | glibc | Use |
|---|---|---|
| Container | the build fails above 2.39 (Ubuntu 24.04); C++ runtime of GCC 14 | distribution |
| Directly | at least that of the build machine; CachyOS packages also need an x86-64-v3 processor | this computer |

The build prints what each image needs. `build-in-container.sh` fails when the sources change while it runs: build from a separate clone when others work in the same directory.

`build-in-container.sh` uses podman, docker or bubblewrap, in this order. The bubblewrap path needs no daemon and no
root: it unpacks Ubuntu's base image below `build/container` and runs the same `container/setup-noble.sh`. CMake, SDL3, Qt and
libarchive come from upstream, pinned by SHA-256. libarchive is built without XML and cryptography, because Ubuntu's own
package would add libxml2 and a second copy of ICU for archive formats that no edition of the game uses.

## Content gate

`content_gate.py` runs on the directory and again on the finished image, and stops the build when a file

- is identical to a file of one of the six AirXonix editions or their CDs (SHA-256; `original-files.sha256` holds hashes only, so CI
  needs no game),
- is not on the list of expected paths, or its content does not match its type (x86-64 ELF, text, project icon),
- has a game or media extension, is larger than 48 MiB, or takes the total above 320 MiB,
- has the name of a registration text or serial number; the packaging tools never open or hash such files,
- is one of our programs and contains the runtime for the original program (type names, messages and Windows function names that
  survive stripping; `REFERENCE_MARKERS`), a 32-bit Windows program, Ogg Vorbis music, a JPEG picture or, when an extracted game is
  available, a sample from one of its files.

It also needs a licence for every bundled library. `check_repository.py` applies the same rules to the repository, where in
addition every file must be text, pictures belong into the icon and art folders, and nothing may look like a decompiler
listing.

Limit: the game's sound and pictures are raw samples without a signature. Altered *and* compiled into one of our programs
they would not be recognised. Refresh the hashes with
`packaging/content_gate.py --write-hashes .local/extracted .local/original`.

## Smoke test

`smoke-test.sh PACKAGE` runs the content gate over the unpacked AppImage or archive, then checks that all libraries resolve, `--version`,
`--help`, `--runtime-info`, the errors for missing media, unsuitable media and AxySnake, innoextract, and that the launcher or
editor starts on Qt's offscreen platform. In the editor image it also asks `airxonix-trace`, `airxonix-render` and `airxonix-native` for an answer. With
`AXY_MEDIA` it imports your own medium with the bundled tools, repairs a deleted file and verifies the result. With `AIRXONIX_GAME_DIR` it plays
your installed game where it is, and imports it if `AXY_MEDIA` was not used. It then deletes `program.exe` and `AirXonix.exe` from the
import and plays the first level for 3000 steps without a window. What has no input is reported as SKIPPED. `--engine podman|docker|bwrap` runs all of it in a clean Ubuntu 24.04 with only the libraries a desktop
provides. The first start with the import wizard has to be tried by hand.

## Licences and source code

`bundle_runtime.py` and `build-appimage.sh` put into the image:

- the notice of each library, and every text in Debian's `common-licenses` that a notice refers to
- notices for code compiled into our programs: `licences/compiled-in`, and the licence of each directory in
  `runtime/axy-runtime/renderer/third_party`; a directory without one stops the build
- the notices of innoextract and what is linked into it, of the AppImage runtime, and of third-party code inside Qt and SDL
- `bundled-libraries.json` with name, version, licence and origin of each library. The licence of an Ubuntu library comes
  from `component-licences.json`; a library that is not in it stops the build
- `SOURCES.md`: exact source packages of the LGPL components, a written offer, and how to replace a library

```sh
packaging/collect_sources.py IMAGE.AppImage IMAGE-sources.tar
packaging/collect_sources.py --check IMAGE.AppImage IMAGE-sources.tar
```

The first command downloads those sources and checks their hashes (`sources.json` for Qt and the AppImage runtime, Launchpad for
Ubuntu packages). A file in `sources.json` can have `mirrors`, which are tried in turn and must have the same hash; musl has two,
because its own server was once unreachable from GitHub. Publish the archive beside the package. Images built directly on another system are refused here, because they
are for local use.

## Problems

| Symptom | Remedy |
|---|---|
| "Cannot mount AppImage" | Install fuse3, or set `APPIMAGE_EXTRACT_AND_RUN=1` |
| "version `GLIBC_…` not found" | The image was built directly on a newer system; use the container image |
