#!/usr/bin/env python3
"""The repository check against a synthetic Git repository."""
import hashlib
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
import check_repository  # noqa: E402

LISTING = "\n".join(f"undefined4 FUN_00{n:06x}(void) {{ int iVar{n}; }}" for n in range(0x401000, 0x401010)).encode()


class RepositoryCheck(unittest.TestCase):
    def setUp(self):
        scratch = tempfile.TemporaryDirectory()
        self.addCleanup(scratch.cleanup)
        self.root = Path(scratch.name)
        subprocess.run(["git", "init", "-q"], cwd=self.root, check=True)
        self.put("packaging/icon/airxonix-native.svg", b"<svg/>")
        self.put("docs/notes.md", b"FUN_00401000 draws the menu")

    def put(self, name, data):
        path = self.root / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)

    def refused(self, name, data, reason):
        self.put(name, data)
        problems = check_repository.check(self.root, set())
        self.assertTrue(any(p.startswith(f"{name}: ") and reason in p for p in problems), problems)

    def test_own_files_pass(self):
        self.assertEqual(check_repository.check(self.root, set()), [])

    def test_game_file_by_extension_and_by_content(self):
        self.refused("tests/data/00.mus", b"x", "extension .mus")
        self.refused("tests/data/music", b"\x80\x81\0\x7f", "binary file")

    def test_original_known_only_by_hash(self):
        self.put("docs/help.md", b"text of the game")
        digest = hashlib.sha256(b"text of the game").hexdigest()
        self.assertEqual(check_repository.check(self.root, {digest}), ["docs/help.md: is an original game file"])

    def test_registration_text(self):
        self.refused("docs/Registration.txt", b"x", "registration text")
        self.put("docs/registration-dialog.md", b"notes")
        self.assertEqual(len(check_repository.check(self.root, set())), 1)

    def test_art_by_extension_and_by_content(self):
        self.refused("tools/art/menu.png", b"\x89PNG\r\n", "image outside")
        self.refused("tools/art/menu.txt", b"\x89PNG\r\n\x1a\n\0", "binary file")
        self.refused("src/launcher/art/title.svg", b"\xff\xd8\xff\xe0..JFIF\0", "JPEG picture")
        self.refused("src/launcher/art/title.jpg", b"text", "image outside")

    def test_decompiler_output_in_any_file(self):
        self.refused("src/game/all.cpp", LISTING, "decompiler output")

    def test_address_map_may_have_labels_but_no_code(self):
        labels = b"\n".join(b'{"name": "FUN_%08x"}' % n for n in range(0x10001000, 0x10001020))
        self.put("docs/data/map.json", labels)
        self.assertEqual(check_repository.check(self.root, set()), [])
        self.refused("docs/data/other.json", LISTING, "decompiler output")

    def test_ignored_files_are_not_checked(self):
        self.put(".gitignore", b"/.local/\n")
        self.put(".local/decomp.c", LISTING)
        self.assertEqual(check_repository.check(self.root, set()), [])


if __name__ == "__main__":
    unittest.main()
