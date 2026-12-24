#!/usr/bin/env python3
"""Writes a gameinf.bin whose first saved game starts any level: make_saved_game.py <file> <mode> <level> [lives] [score]

mode 0 to 4 as in the choice of the game, level from 1. All options are the program's defaults, and the choice stands on "load game", so
Enter three times leads into the level. The layout is GameOptions in src/game/profile_records.h.
"""
import struct
import sys

if len(sys.argv) < 4:
    sys.exit(__doc__)
mode, level = int(sys.argv[2]), int(sys.argv[3])
lives = int(sys.argv[4]) if len(sys.argv) > 4 else 3
score = int(sys.argv[5]) if len(sys.argv) > 5 else 0
LOAD_GAME, RESTARTS = 5, 5
data = struct.pack("<3f2I4II", 800, 1000, 800, LOAD_GAME, 0, 0x41, 0x5A, 0x58, 0x43, 1)
data += struct.pack("<6i", 1, mode, level, score, lives, RESTARTS) + bytes(9 * 24) + struct.pack("<I", 0)
assert len(data) == 284
open(sys.argv[1], "wb").write(data)
