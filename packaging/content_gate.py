#!/usr/bin/env python3
"""Refuses a package that contains anything except this project's own files and reviewed runtime libraries.

    content_gate.py [--originals DIR]... APPDIR|IMAGE.AppImage|PORTABLE.tar.xz
    content_gate.py --write-hashes DIR...       refresh original-files.sha256 from extracted games

The licence texts and the source list for the bundled libraries must be complete.

A file must pass every rule: its path is on the allow list, its content matches its type (ELF, text, icon), it is not
an original game file (SHA-256), its extension is not a game or media format, and it is below the size limits.
original-files.sha256 holds only hashes, so CI can check without owning the game. The project's executables are also
searched for 32-bit Windows programs, Ogg Vorbis music and photographs, and with --originals (an extracted game) for
pieces of the original files. Texts that came with the media and carry "registration" or "serial" in their name are never opened.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import tarfile
import tempfile

HERE = Path(__file__).resolve().parent
HASHES = HERE / "original-files.sha256"
APP_ID = r"io\.github\.sergen213\.AirXonix(Native|Editor)"
OWN = r"airxonix-(native|launcher|editor|trace|render)"
MAX_FILE = 48 << 20
MAX_TOTAL = 320 << 20

# path pattern -> kind of content
ALLOWED = [(re.compile(p), kind) for p, kind in [
    (r"AppRun|airxonix|airxonix-editor", "script"),
    (rf"usr/bin/({OWN}|innoextract)", "elf"),
    (r"usr/bin/qt\.conf", "text"),
    (r"usr/lib/[A-Za-z0-9_+.-]+\.so(\.[0-9]+)*", "elf"),
    (r"usr/lib/qt6/plugins/[a-z-]+/[A-Za-z0-9_-]+\.so", "elf"),
    (rf"(usr/share/applications/)?{OWN}\.desktop", "text"),
    (rf"usr/share/metainfo/{APP_ID}\.(metainfo|appdata)\.xml", "text"),
    (rf"(\.DirIcon|{OWN}\.(svg|png)|usr/share/icons/hicolor/[a-z0-9]+/apps/{OWN}\.(svg|png))", "icon"),
    (r"usr/share/licenses/[A-Za-z0-9_+./-]+", "text"),
    (r"usr/share/doc/airxonix-native/[A-Za-z0-9_-]+\.(md|txt|json)", "text"),
]]
GAME_EXTENSIONS = frozenset(
    ".exe .dll .bin .fmt .mus .mxp .url .ico .cue .iso .img .mdf .mds .cab .msi .zip .7z .rar .tar .gz .xz .dat .db .pak .reg .dmp .sav"
    " .wav .ogg .mp3 .mid .avi .mpg .tga .pcx .bmp .jpg .jpeg .gif .webp .dds .ktx .ttf .otf .frame .ppm .htm".split())


def sha256(path):
    with path.open("rb") as f:
        return hashlib.file_digest(f, "sha256").hexdigest()


def is_registration(path):
    """Also serial numbers: even the digest of so short a text would give it away."""
    return any(word in path.name.lower() for word in ("registration", "serial")) and path.suffix.lower() in ("", ".txt", ".reg", ".ini", ".key")


def originals_in(directory):
    if not directory.is_dir():
        raise SystemExit(f"{directory} is not a directory")
    return sorted(p for p in directory.rglob("*") if p.is_file() and not p.is_symlink() and not is_registration(p) and p.stat().st_size)


def content_error(path, kind):
    data = path.read_bytes()
    if kind == "elf":
        if data[:6] != b"\x7fELF\x02\x01" or data[18:20] != b"\x3e\x00":
            return "not an x86-64 ELF file"
    elif kind == "icon":
        if len(data) > 512 << 10:
            return "icon larger than 512 KiB"
        if data[:8] != b"\x89PNG\r\n\x1a\n" and data not in [p.read_bytes() for p in (HERE / "icon").glob("*.svg")]:
            return "not the project icon"
    else:
        if len(data) > 2 << 20 or b"\0" in data:
            return "not a text file"
    return None


def offsets(data, magic):
    at = data.find(magic)
    while at >= 0:
        yield at
        at = data.find(magic, at + 1)


# What the development-only runtime for the original program leaves in a stripped binary: type names, messages, names of the
# Windows functions it provides. A shipped program contains none of it.
REFERENCE_MARKERS = (b"3axy5guest", b"3axy5win32", b"3axy6proton", b"axy::guest", b"make_thunk", b"modify_ldt",
                     b"cannot reserve guest memory", b"guest process fault", b"DirectDrawCreateEx")


def reference_error(program):
    for marker in REFERENCE_MARKERS:
        if marker in program:
            return f"contains the development-only runtime of the original program (\"{marker.decode()}\")"
    return None


def embedded_error(data, samples=()):
    """Looks for a 32-bit Windows program, Ogg Vorbis music, a photograph or a piece of an original file."""
    for at in offsets(data, b"MZ"):
        header = int.from_bytes(data[at + 60:at + 64], "little")
        if 64 <= header < 4096 and data[at + header:at + header + 6] == b"PE\0\0\x4c\x01":
            return f"contains a 32-bit Windows program at offset {at:#x}"
    for at in offsets(data, b"OggS\0\x02"):  # first page of a stream, whose first packet is the Vorbis header
        if data[at + 28:at + 35] == b"\x01vorbis":
            return f"contains Ogg Vorbis music at offset {at:#x}"
    for at in offsets(data, b"\xff\xd8\xff\xe0"):
        if data[at + 6:at + 11] == b"JFIF\0":
            return f"contains a JPEG picture at offset {at:#x}"
    for name, sample in samples:
        if sample in data:
            return f"contains data from the original file {name}"
    return None


def fingerprints(originals):
    """Up to eight varied 64-byte samples from every original, spread over the file."""
    result = []
    for path in originals:
        size = path.stat().st_size
        with path.open("rb") as f:
            for part in range(8 if size >= 1 << 16 else 1):
                f.seek(size * (2 * part + 1) // 16 if size >= 1 << 16 else size // 3)
                block = f.read(8192)
                windows = (block[i:i + 64] for i in range(0, max(len(block) - 63, 0), 32))
                best = max(windows, key=lambda w: len(set(w)), default=b"")
                if len(set(best)) >= 16:
                    result.append((path.name, best))
    return result


def licence_errors(root):
    """Every licence text that a notice refers to must be in the package, and every library must be named."""
    notices = root / "usr/share/licenses"
    texts = [p.read_text(errors="replace") for p in notices.rglob("*") if p.is_file() and not is_registration(p)]
    names = {n for t in texts for n in re.findall(r"/usr/share/common-licenses/([A-Za-z0-9+-]+(?:\.[0-9]+)*)", t)}
    problems = [f"licence text {n} is referred to but missing" for n in sorted(names) if not (notices / "common" / n).is_file()]
    if (root / "usr/bin/innoextract").exists() and not any((notices / "innoextract").glob("*")):
        problems.append("the licence of innoextract is missing")
    listing = root / "usr/share/doc/airxonix-native/bundled-libraries.json"
    if listing.is_file():
        packages = json.loads(listing.read_text())["packages"]
        problems += [f"{name}: licence is not named" for name, entry in packages.items() if not entry.get("licence") or "see " in entry["licence"]]
        named = {f for entry in packages.values() for f in entry["files"]}
        problems += [f"{p.relative_to(root)}: not in bundled-libraries.json" for p in sorted((root / "usr/lib").rglob("*.so*"))
                     if p.relative_to(root).as_posix() not in named]
        if not (listing.parent / "SOURCES.md").is_file():
            problems.append("SOURCES.md is missing")
    elif (root / "usr/lib").is_dir():
        problems.append("bundled-libraries.json is missing")
    return problems


def check(root, *, originals=(), hashes=None):
    """Returns the list of violations; empty means the tree may be packaged."""
    root = Path(root)
    problems, total = [], 0
    if hashes is None:
        hashes = set(HASHES.read_text().split()) if HASHES.is_file() else set()
    files = [p for directory in originals for p in originals_in(Path(directory))]
    hashes = hashes | {sha256(p) for p in files}
    if not hashes:
        problems.append("no original-file hashes are available, so the check would be incomplete")
    samples = fingerprints(files)
    for directory, folders, names in os.walk(root):
        # os.walk does not follow links to directories, so what is behind them would not be checked.
        for name in names + [f for f in folders if (Path(directory) / f).is_symlink()]:
            path = Path(directory) / name
            relative = path.relative_to(root).as_posix()
            fail = lambda reason: problems.append(f"{relative}: {reason}")
            if path.is_symlink():
                target = Path(os.path.realpath(path))
                if not target.is_relative_to(root.resolve()) or not target.is_file():
                    fail("link leaves the package or is broken")
                continue
            if is_registration(path):
                fail("registration text")
                continue
            size = path.stat().st_size
            total += size
            if sha256(path) in hashes:
                fail("is an original game file")
            if path.suffix.lower() in GAME_EXTENSIONS:
                fail(f"extension {path.suffix} is not allowed")
            if size > MAX_FILE:
                fail(f"{size} bytes, larger than {MAX_FILE}")
                continue
            kind = next((k for pattern, k in ALLOWED if pattern.fullmatch(relative)), None)
            if kind is None:
                fail("not on the list of expected files")
            elif error := content_error(path, kind):
                fail(error)
            if relative.startswith("usr/bin/airxonix-"):
                program = path.read_bytes()
                if error := reference_error(program) or embedded_error(program, samples):
                    fail(error)
    problems += licence_errors(root)
    if total > MAX_TOTAL:
        problems.append(f"{total} bytes in total, more than {MAX_TOTAL}")
    return problems


def unpack(package, scratch):
    """Unpacks an AppImage or the portable archive, which must consist of one folder with its own name."""
    if not package.name.endswith(".tar.xz"):
        subprocess.run([package, "--appimage-extract"], cwd=scratch, check=True, stdout=subprocess.DEVNULL)
        return scratch / "squashfs-root"
    folder = package.name.removesuffix(".tar.xz")
    with tarfile.open(package) as tar:
        if stray := [m.name for m in tar if m.name.split("/")[0] != folder]:
            raise SystemExit(f"content gate: REFUSED, {stray[0]} is outside {folder}/")
        tar.extractall(scratch, filter="data")
    return scratch / folder


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("target", nargs="?", type=Path)
    parser.add_argument("--originals", type=Path, metavar="DIR", action="append", default=[], help="extracted game to compare with")
    parser.add_argument("--write-hashes", type=Path, metavar="DIR", nargs="+")
    args = parser.parse_args()
    if args.write_hashes:
        found = sorted({sha256(p) for directory in args.write_hashes for p in originals_in(directory)})
        HASHES.write_text("\n".join(found) + "\n")
        print(f"{HASHES}: {len(found)} hashes")
        return 0
    if not args.target:
        parser.error("an AppDir, AppImage or portable archive is required")
    target = args.target.resolve(strict=True)
    with tempfile.TemporaryDirectory(prefix="axy-gate-") as scratch:
        if target.is_file():
            target = unpack(target, Path(scratch))
        problems = check(target, originals=args.originals)
    for problem in problems:
        print("content gate:", problem, file=sys.stderr)
    print(f"content gate: {'REFUSED, ' + str(len(problems)) + ' problem(s)' if problems else 'passed'}")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
