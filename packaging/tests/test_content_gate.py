#!/usr/bin/env python3
"""The content gate against a synthetic AppDir and synthetic "original" files."""
import hashlib
import json
from pathlib import Path
import random
import sys
import tarfile
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
import content_gate  # noqa: E402

ELF = b"\x7fELF\x02\x01\x01" + bytes(11) + b"\x3e\x00" + bytes(200)
ORIGINAL = random.Random(1).randbytes(9000)
PE32 = b"MZ" + bytes(58) + (128).to_bytes(4, "little") + bytes(64) + b"PE\0\0\x4c\x01" + bytes(64)


class ContentGate(unittest.TestCase):
    def setUp(self):
        scratch = tempfile.TemporaryDirectory()
        self.addCleanup(scratch.cleanup)
        self.app, self.game = Path(scratch.name) / "app", Path(scratch.name) / "game"
        self.game.mkdir()
        (self.game / "sound.fmt").write_bytes(ORIGINAL)
        self.put("AppRun", b"#!/bin/sh\n")
        self.put("usr/bin/airxonix-native", ELF)
        self.put("usr/lib/libSDL3.so.0", ELF + b"sdl")
        self.put("usr/share/licenses/sdl3/LICENSE.txt", b"text\n")
        self.libraries("Zlib", "usr/lib/libSDL3.so.0")
        self.put("usr/share/doc/airxonix-native/SOURCES.md", b"text\n")

    def libraries(self, licence, *files):
        data = {"packages": {"sdl3": {"version": "3", "licence": licence, "files": files}}}
        self.put("usr/share/doc/airxonix-native/bundled-libraries.json", json.dumps(data).encode())

    def put(self, name, data):
        path = self.app / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)

    def problems(self):
        return content_gate.check(self.app, originals=[self.game], hashes=set())

    def refused(self, expected):
        problems = self.problems()
        self.assertTrue(any(expected in p for p in problems), problems)

    def test_clean_tree_passes(self):
        self.assertEqual(self.problems(), [])

    def test_every_program_of_both_images_is_expected_and_others_are_not(self):
        for program in ("native", "launcher", "editor", "trace", "render"):
            self.put(f"usr/bin/airxonix-{program}", ELF)
        self.assertEqual(self.problems(), [])
        self.put("usr/bin/airxonix-probe", ELF)
        self.refused("usr/bin/airxonix-probe: not on the list")

    def test_runtime_of_the_original_is_refused_in_every_program(self):
        for program in ("native", "launcher", "editor", "trace", "render"):
            for trace in (b"N3axy5guest12ThreadObjectE", b"modify_ldt failed (%s)", b"cannot reserve guest memory at"):
                self.put(f"usr/bin/airxonix-{program}", ELF + trace + b"\0")
                self.refused(f"usr/bin/airxonix-{program}: contains the development-only runtime")
            self.put(f"usr/bin/airxonix-{program}", ELF + b"program.exe\0N3axy6render7BackendE\0")
        self.assertEqual(self.problems(), [])

    def test_portable_archive_is_one_folder_and_checked_like_an_image(self):
        for name in ("airxonix", "airxonix-editor"):
            self.put(name, b"#!/bin/sh\n")
        (self.app / "AppRun").unlink()
        self.assertEqual(self.problems(), [])
        package = self.app.parent / "AirXonix-1-x86_64.tar.xz"

        def pack(*names):
            with tarfile.open(package, "w:xz") as tar:
                for name in names:
                    tar.add(self.app, name)
            with tempfile.TemporaryDirectory() as scratch:
                return content_gate.check(content_gate.unpack(package, Path(scratch)), originals=[self.game], hashes=set())
        self.assertEqual(pack("AirXonix-1-x86_64"), [])
        with self.assertRaises(SystemExit):
            pack("AirXonix-1-x86_64", "elsewhere")
        self.put("usr/lib/libsound.so.1", ORIGINAL)
        self.assertTrue(any("original game file" in p for p in pack("AirXonix-1-x86_64")))

    def test_original_under_an_expected_name(self):
        self.put("usr/lib/libsound.so.1", ORIGINAL)
        self.refused("libsound.so.1: is an original game file")

    def test_original_known_only_by_hash(self):
        self.put("usr/share/licenses/x/NOTICE", b"readme of the game\n")
        digest = hashlib.sha256(b"readme of the game\n").hexdigest()
        self.assertTrue(any("original" in p for p in content_gate.check(self.app, hashes={digest})))

    def test_modified_original_by_extension(self):
        self.put("usr/lib/sound.fmt", ORIGINAL + b"x")
        self.refused("extension .fmt")

    def test_unknown_file(self):
        self.put("usr/share/extra", b"text")
        self.refused("usr/share/extra: not on the list")

    def test_binary_disguised_as_licence(self):
        self.put("usr/share/licenses/x/NOTICE", ORIGINAL + b"\0")
        self.refused("not a text file")

    def test_game_data_inside_our_program(self):
        self.put("usr/bin/airxonix-native", ELF + ORIGINAL)
        self.refused("data from the original file sound.fmt")

    def test_windows_program_inside_our_program(self):
        self.put("usr/bin/airxonix-native", ELF + PE32)
        self.refused("32-bit Windows program")

    def test_music_and_picture_inside_our_program(self):
        self.put("usr/bin/airxonix-native", ELF + b"OggS\0\x02" + bytes(20) + b"\x01\x1e\x01vorbis")
        self.refused("Ogg Vorbis music")
        self.put("usr/bin/airxonix-native", ELF + b"\xff\xd8\xff\xe0\0\x10JFIF\0")
        self.refused("JPEG picture")

    def test_registration_text_is_refused_unread(self):
        text = self.app / "usr/share/licenses/x/Registration.txt"
        self.put("usr/share/licenses/x/Registration.txt", b"text")
        text.chmod(0)
        self.refused("registration text")

    def test_registration_text_among_the_originals_is_not_opened(self):
        for name in ("My Registration.txt", "serialno.txt"):
            (self.game / name).write_bytes(b"text")
            (self.game / name).chmod(0)
        self.assertEqual([p.name for p in content_gate.originals_in(self.game)], ["sound.fmt"])

    def test_innoextract_needs_its_licence(self):
        self.put("usr/bin/innoextract", ELF)
        self.refused("licence of innoextract")
        self.put("usr/share/licenses/innoextract/LICENSE", b"text\n")
        self.assertEqual(self.problems(), [])

    def test_link_to_a_directory(self):
        (self.app / "usr/share/doc/more").symlink_to("/etc")
        self.refused("link leaves the package")

    def test_oversized_file(self):
        with (self.app / "usr/lib/libbig.so").open("wb") as f:
            f.write(ELF)
            f.truncate(content_gate.MAX_FILE + 1)
        self.refused("larger than")

    def test_link_leaving_the_package(self):
        (self.app / "usr/lib/libx.so").symlink_to("/etc/hostname")
        self.refused("link leaves the package")

    def test_missing_common_licence(self):
        self.put("usr/share/licenses/x/copyright", b"see /usr/share/common-licenses/LGPL-2.1.\n")
        self.refused("LGPL-2.1 is referred to but missing")
        self.put("usr/share/licenses/common/LGPL-2.1", b"text\n")
        self.assertEqual(self.problems(), [])

    def test_unnamed_licence_and_unlisted_library(self):
        self.libraries("see copyright")
        self.refused("sdl3: licence is not named")
        self.refused("libSDL3.so.0: not in bundled-libraries.json")

    def test_missing_source_list(self):
        (self.app / "usr/share/doc/airxonix-native/SOURCES.md").unlink()
        self.refused("SOURCES.md is missing")

    def test_no_hashes_at_all(self):
        self.assertTrue(content_gate.check(self.app, hashes=set()))


if __name__ == "__main__":
    unittest.main()
