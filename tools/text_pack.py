#!/usr/bin/env python3
"""Checker for the port's text packs (docs/TRANSLATING.md).

    text_pack.py check <pack> [--base <exported template>] [--strict]
    text_pack.py diff <old template> <new template>

The parser mirrors `loadTextPack` / `decodePackValue` in src/mksm_overrides.cpp, quirks included (the pack is read
as bytes, the UTF-8 decoder does not validate continuation bytes, a truncated lead byte stays a Latin-1 byte).
Standard library only. Pack contents are never stored in the repository.
"""
import argparse
import os
import re
import sys

SECTIONS = {"[system]": "system", "[text]": "text", "[port]": "port"}
# The port's strings, in the order of kPortStrings in src/mksm_overrides.cpp: key -> English text. Kept here for when
# the source is not beside the tool; tools/tests/test_text_pack.py checks that it equals the source's table.
PORT_STRINGS = {
    "delete_title": "Delete saved game?",
    "delete_label": "* Delete",
    "pc_aspect": "Aspect Ratio",
    "pc_scaling": "Scaling",
    "pc_deinterlace": "Deinterlace",
    "pc_supersampling": "Super-sampling",
    "pc_progressive": "Resolution",
    "pc_skip_movies": "Skip Movies",
    "pc_language": "Language",
    "pc_fill_window": "Fill Window",
    "pc_smooth": "Smooth",
    "pc_sharp": "Sharp",
    "pc_next_start": "%s (next start)",
    "pc_framerate": "Frame Rate Limit",
    "pc_monitor_rate": "Monitor",
    "label_versus": "Versus Mode",
    "label_controller": "Controller",
    "label_audio": "Audio",
    "label_gameplay": "Gameplay",
    "label_mode": "Mode",
    "label_match_time": "Vs Match Time",
    "label_rounds": "Vs Rounds",
    "label_concept_art": "Concept Art",
    "label_character_select": "Character Select",
    "label_level_select": "Level Select",
    "label_pc_settings": "PC Settings",
    "pc_save": "Save",
    "pc_change": "Change",
    "label_quit_game": "Quit Game",
    "quit_title": "Quit the game?",
    "delete_screen_title": "Delete Game",
    "pc_volume": "Volume",
}
SOURCE = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "src", "mksm_overrides.cpp")


def source_port_strings(path=SOURCE):
    """kPortStrings of the override module as {key: text}, or None when the source is not there."""
    try:
        with open(path, encoding="utf-8", errors="replace") as f:
            text = f.read()
    except OSError:
        return None
    m = re.search(r"kPortStrings\[\]\s*=\s*\{(.*?)\n    \};", text, re.S)
    if not m:
        return None
    out = {}
    for key, value in re.findall(r'\{"([^"]+)",\s*"((?:[^"\\]|\\.)*)"\}', m.group(1)):
        out[key] = value.replace('\\"', '"').replace("\\\\", "\\")
    return out


def port_strings():
    return source_port_strings() or PORT_STRINGS


PORT_KEYS = set(port_strings())
BASES = {"en", "fr", "it", "de", "es"}
MAX_ID = 0xFFFF
# Latin-1 characters the game's font lacks (docs/MKSM.md, "Text packs"): drawn as "A" or a gap.
MISSING_GLYPHS = {0xE3: "ã", 0xF5: "õ", 0xC3: "Ã", 0xD5: "Õ", 0xAB: "«", 0xBB: "»", 0xBA: "º", 0xAA: "ª"}
LONG_RATIO = 1.5
LONG_EXTRA = 16
FORMAT = re.compile(rb"%[-+ #0]*\d*(?:\.\d+)?[a-zA-Z%]")
_HEX = b"0123456789abcdefABCDEF"


def decode_value(value: bytes):
    """value (UTF-8 bytes, escapes) -> (Latin-1 bytes, number of '?' made). Mirrors decodePackValue."""
    out = bytearray()
    question = 0
    i, n = 0, len(value)
    while i < n:
        c = value[i]
        if c == 0x5C and i + 1 < n:  # backslash
            e = value[i + 1]
            i += 2
            if e == ord("n"):
                out.append(0x0A)
            elif e == ord("t"):
                out.append(0x09)
            elif e == ord("s"):
                out.append(0x20)
            elif e == 0x5C:
                out.append(0x5C)
            elif e == ord("x") and i + 2 <= n and value[i] in _HEX and value[i + 1] in _HEX:
                out.append(int(value[i:i + 2], 16))
                i += 2
            else:
                out += b"\\" + bytes([e])
            continue
        code, length = c, 1
        if c >= 0xF0 and i + 3 < n:
            code = ((c & 7) << 18) | ((value[i + 1] & 0x3F) << 12) | ((value[i + 2] & 0x3F) << 6) | (value[i + 3] & 0x3F)
            length = 4
        elif c >= 0xE0 and i + 2 < n:
            code = ((c & 0x0F) << 12) | ((value[i + 1] & 0x3F) << 6) | (value[i + 2] & 0x3F)
            length = 3
        elif c >= 0xC0 and i + 1 < n:
            code = ((c & 0x1F) << 6) | (value[i + 1] & 0x3F)
            length = 2
        i += length
        if code in (0x2018, 0x2019):
            out.append(0x27)
        elif code in (0x201C, 0x201D):
            out.append(0x22)
        elif code in (0x2013, 0x2014):
            out.append(0x2D)
        elif code == 0x2026:
            out += b"..."
        elif 0 < code <= 0xFF:
            out.append(code)
        else:
            out.append(0x3F)
            question += 1
    return bytes(out), question


def trimmed(b: bytes) -> bytes:
    return b.strip(b" \t\r")


class Pack:
    def __init__(self):
        self.header = {}
        self.base = None
        self.strings = {"system": {}, "text": {}}  # id -> Latin-1 bytes
        self.port = {}
        self.issues = []  # (level, line, message)

    def add(self, level, line, message):
        self.issues.append((level, line, message))


def parse(content: bytes) -> Pack:
    """Parse a pack like loadTextPack. Problems the game logs, and those it does not, go to pack.issues."""
    pack = Pack()
    if content.startswith(b"\xEF\xBB\xBF"):
        content = content[3:]
    section = -1  # header
    name = None
    number = 0
    start = 0
    while start < len(content):
        end = content.find(b"\n", start)
        if end < 0:
            end = len(content)
        line = trimmed(content[start:end])
        start = end + 1
        number += 1
        if not line or line[:1] == b"#":
            continue
        if line[:1] == b"[":
            text = line.decode("latin-1")
            name = SECTIONS.get(text)
            section = 0 if name else -2
            if name is None:
                pack.add("error", number, f"unknown section {text}, skipped by the game")
            continue
        eq = line.find(b"=")
        if eq < 0:
            pack.add("error", number, 'no "=", line skipped by the game')
            continue
        key = trimmed(line[:eq]).decode("latin-1")
        value, question = decode_value(trimmed(line[eq + 1:]))
        if question:
            pack.add("error", number, f"{question} character(s) outside Latin-1 become \"?\"")
        if name is None and section == -1:
            if key == "base":
                text = value.decode("latin-1").lower()
                if text in BASES:
                    pack.base = text
                else:
                    pack.add("error", number, f'base "{text}" is not en, fr, it, de or es; en is used')
                    pack.base = "en"
            pack.header[key] = value.decode("latin-1")
            continue
        if section == -2:
            continue
        if name == "port":
            if key not in PORT_KEYS:
                pack.add("warning", number, f'unknown [port] key "{key}" (known: {", ".join(sorted(PORT_KEYS))})')
            pack.port[key] = value
            continue
        if not key.isascii() or not key.isdigit() or int(key) > MAX_ID:
            pack.add("error", number, f'"{key}" is not a string number (0-{MAX_ID}), skipped by the game')
            continue
        string_id = int(key)
        if string_id in pack.strings[name]:
            pack.add("warning", number, f"[{name}] {string_id} defined twice, the last one wins")
        pack.strings[name][string_id] = value
        for byte in value:
            if byte in MISSING_GLYPHS:
                pack.add("warning", number,
                         f"[{name}] {string_id}: the font has no glyph for \"{MISSING_GLYPHS[byte]}\"")
                break
    return pack


def formats(value: bytes):
    return [f for f in FORMAT.findall(value) if f != b"%%"]


def check(pack: Pack, base: Pack = None):
    if base is not None:
        for name in ("system", "text"):
            known = base.strings[name]
            for string_id, value in sorted(pack.strings[name].items()):
                if string_id not in known:
                    pack.add("error", 0, f"[{name}] {string_id} is past the base's {len(known)} strings (unknown id)")
                    continue
                original = known[string_id]
                if formats(value) != formats(original):
                    pack.add("error", 0, f"[{name}] {string_id}: format sequence {formats(value)} "
                             f"differs from the base's {formats(original)}")
                if len(value) > LONG_RATIO * len(original) + LONG_EXTRA:
                    pack.add("warning", 0, f"[{name}] {string_id}: {len(value)} characters against the base's "
                             f"{len(original)} (may overflow its box)")
        for key in pack.port:
            if key in base.port and formats(pack.port[key]) != formats(base.port[key]):
                pack.add("error", 0, f"[port] {key}: format sequence differs from the base's")
    return pack.issues


def diff(old: Pack, new: Pack):
    lines = []
    for name in ("system", "text"):
        a, b = old.strings[name], new.strings[name]
        for string_id in sorted(set(a) | set(b)):
            if a.get(string_id) != b.get(string_id):
                kind = "added" if string_id not in a else "removed" if string_id not in b else "changed"
                lines.append((name, string_id, kind))
    for key in sorted(set(old.port) | set(new.port)):
        if old.port.get(key) != new.port.get(key):
            kind = "added" if key not in old.port else "removed" if key not in new.port else "changed"
            lines.append(("port", key, kind))
    return lines


def read(path):
    with open(path, "rb") as f:
        return f.read()


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    sub = parser.add_subparsers(dest="command", required=True)
    c = sub.add_parser("check", help="check a pack")
    c.add_argument("pack")
    c.add_argument("--base", help="the exported template (MKSM_TEXT_EXPORT) of the same disc language")
    c.add_argument("--strict", action="store_true", help="warnings fail too")
    d = sub.add_parser("diff", help="ids whose text differs between two templates")
    d.add_argument("old")
    d.add_argument("new")
    args = parser.parse_args(argv)

    if args.command == "check":
        pack = parse(read(args.pack))
        base = parse(read(args.base)) if args.base else None
        issues = check(pack, base)
        for level, line, message in sorted(issues, key=lambda x: (x[1], x[2])):
            where = f"{args.pack}:{line}" if line else args.pack
            print(f"{level}: {where}: {message}")
        errors = sum(1 for i in issues if i[0] == "error")
        warnings = len(issues) - errors
        print(f"{len(pack.strings['system'])} system, {len(pack.strings['text'])} text, {len(pack.port)} port strings; "
              f"{errors} error(s), {warnings} warning(s)")
        return 1 if errors or (args.strict and warnings) else 0
    changes = diff(parse(read(args.old)), parse(read(args.new)))
    for name, key, kind in changes:
        print(f"[{name}] {key}: {kind}")
    print(f"{len(changes)} string(s) differ")
    return 0


if __name__ == "__main__":
    sys.exit(main())
