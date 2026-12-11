#!/usr/bin/env python3
"""Prepares a release of the port for the launcher's updater (launcher/src/updates.h).

    python tools/make_release.py --runner <folder of ps2EntryRunner.exe> --launcher <folder of WuShiLauncher.exe>
                                 --version v0.1.0 --out <folder>

Writes into --out the three files of a GitHub release:

- WuShiLauncher.exe, the only file a player downloads by hand;
- WuShiRecomp-files.wspak, every file the game needs (the runner and its DLLs, in bin/, and the launcher itself)
  in a package only the launcher reads;
- release-notes.md, the release's text (how to install, the release checksum).

The package (all numbers little-endian):

    "WSPAK\\0\\0\\1"   8 bytes, the magic and format version 1
    u32             size of the index in bytes
    u32             0
    64 bytes        SHA-256 of the index, in hex: the release checksum, which names this exact set of files
    index           UTF-8 lines; "#version <tag>", then a line per file:
                    "<sha256> <size> <method> <packed size> <offset> <path>"
    data            each file's bytes at its offset (from the start of the package)

method 0 is stored, 1 is LZMS (the Windows Compression API, cabinet.dll; used where it makes the file smaller, and
only when the script runs on Windows). The launcher reads the header and the index with HTTP range requests, then
downloads only the byte ranges of the files whose SHA-256 differs from the player's copy. Nothing of the game (no
ELF, no disc file) may be in a release.
"""
import argparse
import ctypes
import hashlib
import os
import shutil
import struct
import sys

MAGIC = b"WSPAK\0\0\1"
HEADER_SIZE = 8 + 4 + 4 + 64
PACKAGE_NAME = "WuShiRecomp-files.wspak"
STORED, LZMS = 0, 1

# what a release never carries: the game's own files, the player's data, debug symbols
REFUSED_SUFFIXES = (".iso", ".elf", ".irx", ".wad", ".sfd", ".pdb", ".ilk")
REFUSED_NAMES = {"SLES_535.24", "SYSTEM.CNF", "settings.ini", "continue.txt"}


def sha256_of(data):
    return hashlib.sha256(data).hexdigest()


def collect(runner_dir, launcher_dir):
    """(path in the release, source file) for the runner and its DLLs (in bin/, which keeps the player's folder
    tidy) and the launcher (beside the folders)."""
    files = []
    for name in sorted(os.listdir(runner_dir)):
        lower = name.lower()
        if lower == "ps2entryrunner.exe" or lower.endswith(".dll"):
            files.append(("bin/" + name, os.path.join(runner_dir, name)))
    launcher = os.path.join(launcher_dir, "WuShiLauncher.exe")
    if not os.path.isfile(launcher):
        raise SystemExit("no WuShiLauncher.exe in " + launcher_dir)
    if not any(path == "bin/ps2EntryRunner.exe" for path, _ in files):
        raise SystemExit("no ps2EntryRunner.exe in " + runner_dir)
    files.append(("WuShiLauncher.exe", launcher))
    for path, _ in files:
        if path.lower().endswith(REFUSED_SUFFIXES) or os.path.basename(path) in REFUSED_NAMES:
            raise SystemExit("refusing to release " + path)
    return files


def lzms_compress(data):
    """LZMS through cabinet.dll (buffer mode, which the launcher's Decompress() reads); None off Windows."""
    if os.name != "nt" or not data:
        return None
    cabinet = ctypes.WinDLL("cabinet")
    handle = ctypes.c_void_p()
    if not cabinet.CreateCompressor(5, None, ctypes.byref(handle)):  # COMPRESS_ALGORITHM_LZMS
        return None
    try:
        cabinet.Compress.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_size_t, ctypes.c_void_p,
                                     ctypes.c_size_t, ctypes.POINTER(ctypes.c_size_t)]
        needed = ctypes.c_size_t(0)
        cabinet.Compress(handle, data, len(data), None, 0, ctypes.byref(needed))
        out = ctypes.create_string_buffer(needed.value)
        written = ctypes.c_size_t(0)
        if not cabinet.Compress(handle, data, len(data), out, needed.value, ctypes.byref(written)):
            return None
        return out.raw[: written.value]
    finally:
        cabinet.CloseCompressor(handle)


def build_package(files, version, compress=True):
    """The package's bytes and its release checksum (the index's SHA-256)."""
    entries, blobs = [], []
    for path, source in files:
        with open(source, "rb") as f:
            data = f.read()
        packed = lzms_compress(data) if compress else None
        if packed is not None and len(packed) < len(data):
            entries.append((sha256_of(data), len(data), LZMS, len(packed), path))
            blobs.append(packed)
        else:
            entries.append((sha256_of(data), len(data), STORED, len(data), path))
            blobs.append(data)

    def index_for(base):
        lines, offset = ["#version " + version], base
        for (digest, size, method, packed, path) in entries:
            lines.append("%s %d %d %d %d %s" % (digest, size, method, packed, offset, path))
            offset += packed
        return ("\n".join(lines) + "\n").encode("utf-8")

    # the offsets count from the start of the package, so they depend on the index's own length: settle it
    index = index_for(HEADER_SIZE)
    while True:
        again = index_for(HEADER_SIZE + len(index))
        if len(again) == len(index):
            index = again
            break
        index = again
    checksum = sha256_of(index)
    header = MAGIC + struct.pack("<II", len(index), 0) + checksum.encode("ascii")
    return header + index + b"".join(blobs), checksum, entries


NOTES = """## Installing

1. Download **WuShiLauncher.exe** below (the only file to download: the other one is the launcher's package of the
   game's files, which it fetches by itself).
2. Run it. On its first start it makes a folder named after the game beside it and moves itself inside.
3. Put your own PAL disc image (SLES-53524) in that folder's `games` subfolder and press **Install** in the launcher.
4. Press **Play**.

Updates: the launcher's Updates page compares your files with the newest release and downloads only those that
changed.

The game itself is not included: you need your own copy of the PAL disc.

## Release checksum

`{checksum}`

The SHA-256 of the package's file list: it names this exact set of files. The launcher shows the checksum of what
is installed and of the newest release; the same checksum means the same files.

| File | Size | SHA-256 |
|---|---|---|
{files}
"""


def write_release(files, version, out_dir, compress=True):
    os.makedirs(out_dir, exist_ok=True)
    package, checksum, entries = build_package(files, version, compress)
    with open(os.path.join(out_dir, PACKAGE_NAME), "wb") as f:
        f.write(package)
    launcher = dict(files)["WuShiLauncher.exe"]
    shutil.copy2(launcher, os.path.join(out_dir, "WuShiLauncher.exe"))
    table = "\n".join("| %s | %d | `%s` |" % (path, size, digest) for (digest, size, _, _, path) in entries)
    with open(os.path.join(out_dir, "release-notes.md"), "w", newline="\n", encoding="utf-8") as f:
        f.write(NOTES.format(checksum=checksum, files=table))
    return checksum, entries


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--runner", required=True)
    parser.add_argument("--launcher", required=True)
    parser.add_argument("--version", required=True, help="the release's tag, v0.1.0")
    parser.add_argument("--out", required=True)
    parser.add_argument("--store", action="store_true", help="no compression")
    args = parser.parse_args(argv)
    checksum, entries = write_release(collect(args.runner, args.launcher), args.version, args.out, not args.store)
    packed = sum(e[3] for e in entries)
    print("%d files (%d bytes, %d packed) in %s; release checksum %s" %
          (len(entries), sum(e[1] for e in entries), packed, args.out, checksum))
    return 0


if __name__ == "__main__":
    sys.exit(main())
