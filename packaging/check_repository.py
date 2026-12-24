#!/usr/bin/env python3
"""Checks every file that is tracked, or would be added by `git add -A`: no game files, art, sound, registration texts or
decompiler output.

    check_repository.py [--originals DIR]...    also look for pieces of the files of an extracted game
"""
import argparse
from pathlib import Path
import re
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
from content_gate import GAME_EXTENSIONS, HASHES, embedded_error, fingerprints, is_registration, originals_in, sha256  # noqa: E402

ROOT = Path(__file__).resolve().parent.parent
MAX_TRACKED = 2 << 20
IMAGE_EXTENSIONS = {".png", ".jpg", ".jpeg", ".jxl", ".avif", ".webp", ".gif", ".bmp", ".tif", ".tiff", ".tga", ".pcx", ".qoi",
                    ".dds", ".ktx", ".ktx2", ".psd", ".xcf", ".kra", ".ico", ".svg", ".ppm", ".pgm"}
IMAGE_FOLDERS = ("packaging/icon/", "src/launcher/art/", "src/editor/art/")
# Names that Ghidra and IDA invent. A few may be quoted in documents; a listing has many. An address map in docs/data has
# invented labels, but never invented types or variables.
LABELS = rb"(?:FUN|DAT|LAB|PTR_FUN|PTR_DAT)_[0-9a-f]{8}|(?:sub|dword|loc)_[0-9A-F]{6,8}"
CODE = rb"undefined[1248]|[a-z]{1,3}Var[0-9]+|unaff_[A-Z]+|in_FS_OFFSET|__thiscall"
LISTING = re.compile(rb"\b(?:" + LABELS + rb"|" + CODE + rb")\b")
LISTING_IN_MAP = re.compile(rb"\b(?:" + CODE + rb")\b")
MAX_DECOMPILER = 12


def problems_in(name, path, hashes, samples):
    if is_registration(path):
        yield "registration text"
        return
    data = path.read_bytes()
    suffix = path.suffix.lower()
    if data and sha256(path) in hashes:
        yield "is an original game file"
    if len(data) > MAX_TRACKED:
        yield f"larger than {MAX_TRACKED} bytes"
    own_image = name.startswith(IMAGE_FOLDERS) and suffix in (".svg", ".png")
    if suffix in IMAGE_EXTENSIONS and not own_image:
        yield f"image outside {', '.join(IMAGE_FOLDERS)}"
    elif suffix in GAME_EXTENSIONS and not own_image:
        yield f"extension {path.suffix} is not allowed"
    # Everything in this repository is text, and the game's data has no signatures to look for.
    if b"\0" in data and not (own_image and data.startswith(b"\x89PNG\r\n\x1a\n")):
        yield "binary file"
    if error := embedded_error(data, samples):
        yield error
    pattern = LISTING_IN_MAP if name.startswith("docs/data/") and suffix == ".json" else LISTING
    if len(found := pattern.findall(data)) > MAX_DECOMPILER:
        yield f"looks like decompiler output ({len(found)} generated names, such as {found[0].decode()})"


def check(root, hashes, samples=()):
    names = subprocess.run(["git", "ls-files", "-z", "--cached", "--others", "--exclude-standard"], cwd=root, check=True,
                           stdout=subprocess.PIPE).stdout.split(b"\0")
    result = []
    for name in sorted({n.decode() for n in names if n}):
        path = root / name
        if path.is_file() and not path.is_symlink():
            result += [f"{name}: {problem}" for problem in problems_in(name, path, hashes, samples)]
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--originals", type=Path, metavar="DIR", action="append", default=[])
    originals = [p for directory in parser.parse_args().originals for p in originals_in(directory)]
    problems = check(ROOT, set(HASHES.read_text().split()) | {sha256(p) for p in originals}, fingerprints(originals))
    print("\n".join(problems) or "repository content: passed")
    return bool(problems)


if __name__ == "__main__":
    sys.exit(main())
