#!/usr/bin/env python3
"""Statistics of a texture replacement pack in PCSX2's format (a folder or a .zip). Standard library only.

    hd_pack.py stats <folder or zip> [--list-bad N]

Only the file names are read, with the name shapes of PCSX2's GSTextureReplacements::ParseReplacementName (the same
rules as ps2xRuntime/include/runtime/gs/gs_texture_pack_index.h):

    <tex>-<clut>-r<W>x<H>-<bits>   <tex>-r<W>x<H>-<bits>   (region, decimal)
    <tex>-<clut>-r<hex64>-<bits>   <tex>-r<hex64>-<bits>   (old region encoding)
    <tex>-<clut>-<bits>            <tex>-<bits>

then .png or .dds (any case). Nothing is extracted and no texture is ever added to the repository.
"""
import argparse
import os
import sys
import zipfile
from collections import Counter

PSM_NAMES = {0x00: "CT32", 0x01: "CT24", 0x02: "CT16", 0x0A: "CT16S", 0x13: "T8", 0x14: "T4", 0x1B: "T8H",
             0x24: "T4HL", 0x2C: "T4HH", 0x30: "Z32", 0x31: "Z24", 0x32: "Z16", 0x3A: "Z16S"}


def _hex(s, max_digits):
    if not s or len(s) > max_digits or any(c not in "0123456789abcdefABCDEF" for c in s):
        return None
    return int(s, 16)


def _dec(s):
    return int(s) if s and len(s) <= 9 and s.isascii() and s.isdigit() else None


def _s16(v):
    """The low 16 bits of v as a signed number (PCSX2's SourceRegion fields)."""
    v &= 0xFFFF
    return v - 0x10000 if v & 0x8000 else v


def parse_name(path):
    """The fields of a replacement texture name, or None. `path` may hold folders ('/' or '\\')."""
    name = path.replace("\\", "/").rsplit("/", 1)[-1]
    dot = name.rfind(".")
    if dot <= 0:
        return None
    ext = name[dot + 1:].lower()
    if ext not in ("png", "dds"):
        return None
    tok = name[:dot].split("-")
    if not 2 <= len(tok) <= 4:
        return None
    tex, bits = _hex(tok[0], 16), _hex(tok[-1], 8)
    if tex is None or bits is None:
        return None
    bits &= ~(1 << 14)  # PCSX2's RemoveUnusedBits: the old TCC bit
    mid = tok[1:-1]
    clut, region, old = None, None, None
    if mid and (not mid[0] or mid[0][0] != "r"):
        clut = _hex(mid[0], 16)
        if clut is None:
            return None
        mid = mid[1:]
    if mid:
        t = mid[0]
        if len(mid) != 1 or len(t) < 2 or t[0] != "r":
            return None
        t = t[1:]
        if "x" in t:
            w, h = _dec(t.split("x", 1)[0]), _dec(t.split("x", 1)[1])
            if w is None or h is None:
                return None
            region = (w, h)
        else:
            raw = _hex(t, 16)
            if raw is None:
                return None
            old = raw
            region = (_s16(raw >> 16) - _s16(raw), _s16(raw >> 48) - _s16(raw >> 32))  # PCSX2's SourceRegion fields
    return {"tex": tex, "clut": clut or 0, "has_palette": clut is not None, "bits": bits, "psm": bits & 0x3F,
            "tw": (bits >> 6) & 0xF, "th": (bits >> 10) & 0xF, "region": region, "old_region": old, "dds": ext == "dds"}


def files_of(path):
    """(name, size) of every file in a folder (recursively) or a zip's entries (directories left out)."""
    if os.path.isdir(path):
        for root, _dirs, names in os.walk(path):
            for n in names:
                full = os.path.join(root, n)
                yield os.path.relpath(full, path).replace(os.sep, "/"), os.path.getsize(full)
    else:
        with zipfile.ZipFile(path) as z:
            for i in z.infolist():
                if not i.filename.endswith("/"):
                    yield i.filename, i.file_size


def stats(path, list_bad=20):
    """A dict: counts per PSM, with palette or not, sizes, regions, duplicates, ignored and unparsed names."""
    res = {"files": 0, "ignored": 0, "unparsed": 0, "duplicates": 0, "textures": 0, "bytes": 0, "regions": 0,
           "old_regions": 0, "dds": 0, "palette": 0, "direct": 0, "per_psm": Counter(), "bytes_per_psm": Counter(),
           "bad": []}
    seen = set()
    for name, size in files_of(path):
        res["files"] += 1
        ext = name.rsplit(".", 1)[-1].lower() if "." in name.rsplit("/", 1)[-1] else ""
        if ext not in ("png", "dds"):
            res["ignored"] += 1
            continue
        n = parse_name(name)
        if n is None:
            res["unparsed"] += 1
            if len(res["bad"]) < list_bad:
                res["bad"].append(name)
            continue
        key = (n["tex"], n["clut"], n["bits"], n["region"] or (0, 0))
        if key in seen:
            res["duplicates"] += 1
            continue
        seen.add(key)
        res["textures"] += 1
        res["bytes"] += size
        label = PSM_NAMES.get(n["psm"], "PSM 0x%02x" % n["psm"])
        res["per_psm"][label] += 1
        res["bytes_per_psm"][label] += size
        res["palette" if n["has_palette"] else "direct"] += 1
        res["dds"] += n["dds"]
        if n["region"]:
            res["regions"] += 1
            res["old_regions"] += n["old_region"] is not None
    return res


def format_stats(res):
    out = ["files: %d (%d ignored, not .png or .dds)" % (res["files"], res["ignored"]),
           "textures: %d (%d bytes), %d duplicate names" % (res["textures"], res["bytes"], res["duplicates"]),
           "with palette: %d, direct colour: %d, dds: %d" % (res["palette"], res["direct"], res["dds"]),
           "regions: %d (old encoding: %d)" % (res["regions"], res["old_regions"]),
           "names that do not parse: %d" % res["unparsed"], "per format:"]
    for label, count in sorted(res["per_psm"].items(), key=lambda kv: (-kv[1], kv[0])):
        out.append("  %-8s %6d  %d bytes" % (label, count, res["bytes_per_psm"][label]))
    if res["bad"]:
        out.append("first names that do not parse:")
        out.extend("  " + b for b in res["bad"])
    return "\n".join(out)


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    sub = ap.add_subparsers(dest="cmd", required=True)
    st = sub.add_parser("stats", help="count the textures of a pack")
    st.add_argument("pack", help="a folder or a .zip")
    st.add_argument("--list-bad", type=int, default=20, metavar="N", help="how many unparsed names to list")
    a = ap.parse_args(argv)
    if not os.path.exists(a.pack):
        print("not found: " + a.pack, file=sys.stderr)
        return 2
    try:
        res = stats(a.pack, a.list_bad)
    except zipfile.BadZipFile as e:
        print("not a zip: %s" % e, file=sys.stderr)
        return 2
    print(format_stats(res))
    return 0


if __name__ == "__main__":
    sys.exit(main())
