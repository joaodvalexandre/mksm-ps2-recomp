#!/usr/bin/env python3
"""Inspect and repair the Mortal Kombat: Shaolin Monks save file (BESLES-53524 or the US name).

Layout (docs/MKSM.md, "Save data layout"; 198,876 bytes, little endian):
  0x0000  CRC-32 of bytes 4..end (reflected 0xEDB88320, initial value 0, NO final xor)
  0x0004  header (to 0x40), options (0x664 bytes), 0xC84 bytes
  0x1328  9 saved games of 0x5430 bytes
Saved game: word +0x84 is 1 when used; an empty one is all zeros with 0xFFFFFFFF at +0xD8.

Commands: info, verify, fix-crc, delete <n> (1-based), copy-slot <src file> <n> <dst file> <m>, parts, diff <a> <b>,
backup. Standard library only.
Every command that writes first copies the file to saves/backups/<name>.bak-<timestamp> in the repository (never
next to the save: the game takes any other file in the save's folder for a damaged save and offers to create new save
data), then writes through a temporary file renamed over the original.
"""
import argparse
import os
import shutil
import struct
import sys
import time
import zlib

FILE_SIZE = 198876
SLOTS_OFFSET = 0x1328
SLOT_SIZE = 0x5430
SLOT_COUNT = 9
USED_OFFSET = 0x84
EMPTY_MARK_OFFSET = 0xD8
# Known from the layout notes (read from the game's code and a verified save): see docs/MKSM.md.
UPGRADES_P1 = 0x1C4   # 28 words, upgrade levels
UPGRADES_P2 = 0x1E0
PLAYER_RECORDS = 0x4BA0  # 0x60 per player: +4 experience, +0x18 maximum health, +0x40 fatality level
PLAYER_RECORD_SIZE = 0x60
# The Progress percent of the Load Game screen (checked on 2026-12-10: two saves read 3 and 7, the screen shows 3% and 7%).
PROGRESS_GUESS = 0xDC


def crc_of(data):
    """The game's CRC: reflected CRC-32, initial value 0, no final xor."""
    return (~zlib.crc32(data, 0xFFFFFFFF)) & 0xFFFFFFFF


def stored_crc(data):
    return struct.unpack_from("<I", data, 0)[0]


def slot_range(index):
    start = SLOTS_OFFSET + index * SLOT_SIZE
    return start, start + SLOT_SIZE


def slot_used(data, index):
    return struct.unpack_from("<I", data, slot_range(index)[0] + USED_OFFSET)[0] == 1


def clear_slot(data, index):
    start, end = slot_range(index)
    data[start:end] = bytes(SLOT_SIZE)
    struct.pack_into("<I", data, start + EMPTY_MARK_OFFSET, 0xFFFFFFFF)


def slot_is_blank(data, index):
    start, end = slot_range(index)
    expect = bytearray(SLOT_SIZE)
    struct.pack_into("<I", expect, EMPTY_MARK_OFFSET, 0xFFFFFFFF)
    return bytes(data[start:end]) == bytes(expect)


def set_crc(data):
    struct.pack_into("<I", data, 0, crc_of(bytes(data[4:])))


def read_file(path):
    with open(path, "rb") as f:
        return bytearray(f.read())


def check_size(data):
    return len(data) == FILE_SIZE


# the backups' folder: saves/ is git-ignored and outside the game's card folder
BACKUP_DIR = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "saves", "backups")


def make_backup(path):
    os.makedirs(BACKUP_DIR, exist_ok=True)
    target = os.path.join(BACKUP_DIR, "%s.bak-%s" % (os.path.basename(path), time.strftime("%Y%m%d-%H%M%S")))
    n = 1
    base = target
    while os.path.exists(target):
        n += 1
        target = "%s-%d" % (base, n)
    shutil.copy2(path, target)
    return target


def write_safely(path, data):
    """Backup, then write through a temporary file and rename."""
    backup = make_backup(path)
    tmp = path + ".tmp"
    try:
        with open(tmp, "wb") as f:
            f.write(data)
            f.flush()
            os.fsync(f.fileno())
        os.replace(tmp, path)
    except BaseException:
        # never leave the temporary file beside the save: the game calls the save corrupt when another file is there
        try:
            os.remove(tmp)
        except OSError:
            pass
        raise
    return backup


def slot_summary(data, index):
    start, _ = slot_range(index)
    words = lambda off, n: struct.unpack_from("<%dI" % n, data, start + off)
    info = {"used": slot_used(data, index)}
    info["player1_experience"] = words(PLAYER_RECORDS + 4, 1)[0]
    info["player1_max_health"] = words(PLAYER_RECORDS + 0x18, 1)[0]
    info["player1_fatality_level"] = words(PLAYER_RECORDS + 0x40, 1)[0]
    info["player2_experience"] = words(PLAYER_RECORDS + PLAYER_RECORD_SIZE + 4, 1)[0]
    info["upgrades_p1"] = words(UPGRADES_P1, 28)
    info["upgrades_p2"] = words(UPGRADES_P2, 28)
    info["word_0xDC"] = words(PROGRESS_GUESS, 1)[0]
    return info


def cmd_info(args):
    data = read_file(args.file)
    ok_size = check_size(data)
    print("file: %s" % args.file)
    print("size: %d bytes (%s)" % (len(data), "expected" if ok_size else "EXPECTED %d" % FILE_SIZE))
    if len(data) < 8:
        return 1
    stored, actual = stored_crc(data), crc_of(bytes(data[4:]))
    print("crc: stored %08X, computed %08X (%s)" % (stored, actual, "ok" if stored == actual else "MISMATCH"))
    if len(data) < SLOTS_OFFSET + SLOT_COUNT * SLOT_SIZE:
        print("file too short for the 9 saved games")
        return 1
    for i in range(SLOT_COUNT):
        if not slot_used(data, i):
            state = "empty" if slot_is_blank(data, i) else "not used, but not the game's empty pattern"
            print("slot %d: %s" % (i + 1, state))
            continue
        s = slot_summary(data, i)
        print("slot %d: used" % (i + 1))
        print("   P1 experience %d, max health %d, fatality level %d (layout notes)" %
              (s["player1_experience"], s["player1_max_health"], s["player1_fatality_level"]))
        print("   P2 experience %d" % s["player2_experience"])
        print("   upgrades P1 %s" % list(s["upgrades_p1"]))
        print("   upgrades P2 %s" % list(s["upgrades_p2"]))
        print("   progress %d%% (word +0xDC)"
              % s["word_0xDC"])
        print("   Player / Level / Time columns: offsets not known yet (not decoded)")
    return 0 if ok_size and stored == actual else 2


def cmd_verify(args):
    data = read_file(args.file)
    problems = []
    if not check_size(data):
        problems.append("size %d, expected %d" % (len(data), FILE_SIZE))
    elif stored_crc(data) != crc_of(bytes(data[4:])):
        problems.append("CRC mismatch (stored %08X, computed %08X)" % (stored_crc(data), crc_of(bytes(data[4:]))))
    if check_size(data):
        for i in range(SLOT_COUNT):
            if not slot_used(data, i) and not slot_is_blank(data, i):
                problems.append("slot %d is not used but not the empty pattern" % (i + 1))
    for p in problems:
        print("PROBLEM: " + p)
    if not problems:
        print("ok")
    return 1 if problems else 0


def cmd_fix_crc(args):
    data = read_file(args.file)
    if not check_size(data):
        print("refusing: size %d, expected %d" % (len(data), FILE_SIZE))
        return 1
    if stored_crc(data) == crc_of(bytes(data[4:])):
        print("crc already correct, nothing written")
        return 0
    set_crc(data)
    print("crc fixed; backup: %s" % write_safely(args.file, bytes(data)))
    return 0


def cmd_delete(args):
    data = read_file(args.file)
    if not check_size(data):
        print("refusing: size %d, expected %d" % (len(data), FILE_SIZE))
        return 1
    if not 1 <= args.slot <= SLOT_COUNT:
        print("slot must be 1..%d" % SLOT_COUNT)
        return 1
    if not slot_used(data, args.slot - 1):
        print("slot %d is not in use, nothing written" % args.slot)
        return 1
    clear_slot(data, args.slot - 1)
    set_crc(data)
    print("slot %d deleted; backup: %s" % (args.slot, write_safely(args.file, bytes(data))))
    return 0


# The save's parts, by the loader 0x1A6BC0 (docs/research/2026-12-12-save-manager.md): file range, where the game keeps it.
PARTS = (
    ("crc", 0x0000, 0x0004),
    ("header", 0x0004, 0x0044),       # 0x40 bytes, a 512-bit table at RAM 0x5E8580
    ("options", 0x0044, 0x06A4),      # 0x660 bytes at RAM 0x5C3F80: sound volumes, output, brightness, camera
    ("world", 0x06A4, SLOTS_OFFSET),  # 0xC84 bytes at RAM 0x5C9010: the unlock lists are built from it
    ("slots", SLOTS_OFFSET, SLOTS_OFFSET + SLOT_COUNT * SLOT_SIZE),
    ("tail", SLOTS_OFFSET + SLOT_COUNT * SLOT_SIZE, FILE_SIZE),
)


def part_summary(data, start, end):
    chunk = bytes(data[start:end])
    return len(chunk), sum(1 for b in chunk if b), "%08X" % (zlib.crc32(chunk) & 0xFFFFFFFF)


def cmd_parts(args):
    data = read_file(args.file)
    if not check_size(data):
        print("refusing: size %d, expected %d" % (len(data), FILE_SIZE))
        return 1
    for name, start, end in PARTS:
        size, nonzero, digest = part_summary(data, start, end)
        print("%-8s 0x%05X-0x%05X  %6d bytes  %6d not zero  crc32 %s" % (name, start, end, size, nonzero, digest))
    return 0


def part_of(offset):
    for name, start, end in PARTS:
        if start <= offset < end:
            if name == "slots":
                return "slot %d +0x%X" % ((offset - SLOTS_OFFSET) // SLOT_SIZE + 1, (offset - SLOTS_OFFSET) % SLOT_SIZE)
            return name
    return "?"


def cmd_diff(args):
    """The byte ranges that differ between two saves, by part: finds where an unlock or a setting is kept (save, unlock,
    save again, diff). The CRC is left out."""
    a, b = read_file(args.a), read_file(args.b)
    if not (check_size(a) and check_size(b)):
        print("refusing: both files must be %d bytes" % FILE_SIZE)
        return 1
    ranges = []
    for i in range(4, FILE_SIZE):
        if a[i] != b[i]:
            if ranges and ranges[-1][1] == i:
                ranges[-1][1] = i + 1
            else:
                ranges.append([i, i + 1])
    for start, end in ranges:
        print("0x%05X-0x%05X (%d bytes) %s: %s -> %s" % (start, end, end - start, part_of(start),
                                                        bytes(a[start:end][:16]).hex(), bytes(b[start:end][:16]).hex()))
    print("%d range(s) differ" % len(ranges))
    return 0


def copy_slot(src, src_slot, dst, dst_slot):
    """Copies saved game src_slot of one save buffer over dst_slot of another (1-based); the slot is self-contained."""
    s0, s1 = slot_range(src_slot - 1)
    d0, _ = slot_range(dst_slot - 1)
    dst[d0:d0 + SLOT_SIZE] = src[s0:s1]
    set_crc(dst)


def cmd_copy_slot(args):
    src, dst = read_file(args.src), read_file(args.dst)
    for data in (src, dst):
        if not check_size(data):
            print("refusing: size %d, expected %d" % (len(data), FILE_SIZE))
            return 1
    if not (1 <= args.src_slot <= SLOT_COUNT and 1 <= args.dst_slot <= SLOT_COUNT):
        print("slots must be 1..%d" % SLOT_COUNT)
        return 1
    if not slot_used(src, args.src_slot - 1):
        print("slot %d of the source is not in use, nothing written" % args.src_slot)
        return 1
    copy_slot(src, args.src_slot, dst, args.dst_slot)
    print("slot %d copied over slot %d; backup: %s" % (args.src_slot, args.dst_slot, write_safely(args.dst, bytes(dst))))
    return 0


def cmd_backup(args):
    print("backup: %s" % make_backup(args.file))
    return 0


def main(argv=None):
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = p.add_subparsers(dest="cmd", required=True)
    for name, fn in (("info", cmd_info), ("verify", cmd_verify), ("fix-crc", cmd_fix_crc), ("backup", cmd_backup)):
        s = sub.add_parser(name)
        s.add_argument("file")
        s.set_defaults(fn=fn)
    s = sub.add_parser("parts")
    s.add_argument("file")
    s.set_defaults(fn=cmd_parts)
    s = sub.add_parser("diff")
    s.add_argument("a")
    s.add_argument("b")
    s.set_defaults(fn=cmd_diff)
    s = sub.add_parser("copy-slot")
    s.add_argument("src")
    s.add_argument("src_slot", type=int)
    s.add_argument("dst")
    s.add_argument("dst_slot", type=int)
    s.set_defaults(fn=cmd_copy_slot)
    s = sub.add_parser("delete")
    s.add_argument("file")
    s.add_argument("slot", type=int)
    s.set_defaults(fn=cmd_delete)
    args = p.parse_args(argv)
    return args.fn(args)


if __name__ == "__main__":
    sys.exit(main())
