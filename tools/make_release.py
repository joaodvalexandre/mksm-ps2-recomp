#!/usr/bin/env python3
"""Prepares a release of the port for the launcher's updater (launcher/src/updates.h).

    python tools/make_release.py --runner <folder of ps2EntryRunner.exe> --launcher <folder of WuShiLauncher.exe> --out <folder>

Writes into --out every file a player needs (the runner and the DLLs beside it, the launcher) as release assets, a
path's '/' written as '__', and manifest.txt: a line per file, "<sha256> <size> <path>". Upload the whole folder as
the assets of a GitHub release (gh release create <tag> <out>/*): the launcher downloads manifest.txt, then only the
files whose SHA-256 differs from the player's copy. Nothing of the game (no ELF, no disc file) may be in a release.
"""
import argparse
import hashlib
import os
import shutil
import sys

# what a release never carries: the game's own files, the player's data, debug symbols
REFUSED_SUFFIXES = (".iso", ".elf", ".irx", ".wad", ".sfd", ".pdb", ".ilk")
REFUSED_NAMES = {"SLES_535.24", "SYSTEM.CNF", "settings.ini", "continue.txt"}


def asset_name(path):
    return path.replace("/", "__")


def sha256_of(file):
    digest = hashlib.sha256()
    with open(file, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            digest.update(chunk)
    return digest.hexdigest()


def collect(runner_dir, launcher_dir):
    """(path in the release, source file) for the runner, its DLLs and the launcher."""
    files = []
    for name in sorted(os.listdir(runner_dir)):
        lower = name.lower()
        if lower == "ps2entryrunner.exe" or lower.endswith(".dll"):
            files.append((name, os.path.join(runner_dir, name)))
    launcher = os.path.join(launcher_dir, "WuShiLauncher.exe")
    if not os.path.isfile(launcher):
        raise SystemExit("no WuShiLauncher.exe in " + launcher_dir)
    if not any(path == "ps2EntryRunner.exe" for path, _ in files):
        raise SystemExit("no ps2EntryRunner.exe in " + runner_dir)
    files.append(("WuShiLauncher.exe", launcher))
    for path, _ in files:
        if path.lower().endswith(REFUSED_SUFFIXES) or path in REFUSED_NAMES:
            raise SystemExit("refusing to release " + path)
    return files


def write_release(files, out_dir):
    os.makedirs(out_dir, exist_ok=True)
    lines = []
    for path, source in files:
        shutil.copy2(source, os.path.join(out_dir, asset_name(path)))
        lines.append("%s %d %s" % (sha256_of(source), os.path.getsize(source), path))
    with open(os.path.join(out_dir, "manifest.txt"), "w", newline="\n") as f:
        f.write("# Wu Shi Recomp release files: sha256 size path\n")
        f.write("\n".join(lines) + "\n")
    return lines


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--runner", required=True)
    parser.add_argument("--launcher", required=True)
    parser.add_argument("--out", required=True)
    args = parser.parse_args(argv)
    lines = write_release(collect(args.runner, args.launcher), args.out)
    print("%d files and manifest.txt in %s" % (len(lines), args.out))
    return 0


if __name__ == "__main__":
    sys.exit(main())
