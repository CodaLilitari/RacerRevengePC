"""A private save for agent sessions: every course and racer open, one racer remembered.

The player's own save is never opened. The base is a progress file the game itself wrote on
this computer (Agent.base_save starts the game once to get one), and only fields the game's
own unlocks and its own Rider Confirm write are changed. The layout is the one
saveNativeBetaProgress writes in platform/linux/native/original_ui_rider_profile50kg.cpp;
tools/capture/run_windows_takeover.py seeds its test saves the same way.
"""
from __future__ import annotations

import struct
import zlib

MAGIC = 0x42505252  # "RRPB"
RACERS = tuple(r for r in range(1, 27) if r not in (5, 6, 13))
COURSES = 13


def _word(data, at):
    return struct.unpack_from('<I', data, at)[0]


def check(data):
    if len(data) < 16 or _word(data, 0) != MAGIC or _word(data, 4) != 1 or _word(data, 8) != len(data) - 16 or \
            _word(data, 12) != zlib.crc32(bytes(data[16:])) & 0xffffffff:
        raise ValueError('this is not an intact Racer Revenge progress file')


def prepared(data, racer=19, main_slot=1):
    """The base save with all 13 courses and all 23 racers open, and `racer` remembered for
    Free Play. main_slot 1 puts the main menu's cursor on Free Play."""
    if racer not in RACERS:
        raise ValueError(f'unknown racer number: {racer}')
    check(data)
    d = bytearray(data)
    put = lambda at, value: struct.pack_into('<I', d, at, value)
    put(16 + 4, (_word(d, 16 + 4) & 0xe0) | COURSES)  # availability 11018
    put(16 + 8, main_slot)                            # Main's remembered row 6E0
    unlock = 16 + 12
    for each in RACERS:
        put(unlock + 4 * each, 1)                     # 10FAC
    remembered = unlock + 27 * 4 * 2
    put(remembered, racer)                            # 6F0, Free Play
    put(12, zlib.crc32(bytes(d[16:])) & 0xffffffff)
    return bytes(d)
