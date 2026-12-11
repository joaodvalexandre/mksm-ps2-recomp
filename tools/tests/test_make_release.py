import hashlib
import os
import struct
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
import make_release  # noqa: E402


def read_package(data):
    """(version, checksum, {path: bytes stored}) of a package, checking its header."""
    assert data[:8] == make_release.MAGIC
    size, zero = struct.unpack("<II", data[8:16])
    checksum = data[16:80].decode("ascii")
    index = data[80:80 + size]
    assert zero == 0 and hashlib.sha256(index).hexdigest() == checksum
    lines = index.decode("utf-8").splitlines()
    version = lines[0].split(" ", 1)[1]
    files = {}
    for line in lines[1:]:
        digest, length, method, packed, offset, path = line.split(" ", 5)
        files[path] = (digest, int(length), int(method), data[int(offset):int(offset) + int(packed)])
    return version, checksum, files


class MakeReleaseTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = self.tmp.name
        self.runner = os.path.join(self.root, "runner")
        self.launcher = os.path.join(self.root, "launcher")
        os.makedirs(self.runner)
        os.makedirs(self.launcher)
        for name, data in (("ps2EntryRunner.exe", b"MZrunner" * 4096), ("SDL2.dll", b"dll"), ("notes.txt", b"x"),
                           ("ps2EntryRunner.pdb", b"p")):
            with open(os.path.join(self.runner, name), "wb") as f:
                f.write(data)
        with open(os.path.join(self.launcher, "WuShiLauncher.exe"), "wb") as f:
            f.write(b"MZlauncher")

    def tearDown(self):
        self.tmp.cleanup()

    def release(self, *extra):
        out = os.path.join(self.root, "out")
        make_release.main(["--runner", self.runner, "--launcher", self.launcher, "--version", "v1.2.3", "--out", out]
                          + list(extra))
        return out

    def test_release_files(self):
        out = self.release()
        self.assertEqual(sorted(os.listdir(out)), ["WuShiLauncher.exe", "WuShiRecomp-files.wspak", "release-notes.md"])

    def test_package_holds_every_file(self):
        out = self.release("--store")
        with open(os.path.join(out, make_release.PACKAGE_NAME), "rb") as f:
            version, checksum, files = read_package(f.read())
        self.assertEqual(version, "v1.2.3")
        self.assertEqual(list(files), ["bin/SDL2.dll", "bin/ps2EntryRunner.exe", "WuShiLauncher.exe"])
        digest, length, method, stored = files["bin/ps2EntryRunner.exe"]
        self.assertEqual((digest, length, method, stored),
                         (hashlib.sha256(b"MZrunner" * 4096).hexdigest(), 8 * 4096, 0, b"MZrunner" * 4096))
        with open(os.path.join(out, "release-notes.md")) as f:
            self.assertIn(checksum, f.read())

    @unittest.skipUnless(os.name == "nt", "LZMS comes from cabinet.dll")
    def test_compression_shrinks_repeated_data(self):
        out = self.release()
        with open(os.path.join(out, make_release.PACKAGE_NAME), "rb") as f:
            _, _, files = read_package(f.read())
        _, length, method, stored = files["bin/ps2EntryRunner.exe"]
        self.assertEqual(method, make_release.LZMS)
        self.assertLess(len(stored), length)
        self.assertEqual(files["bin/SDL2.dll"][2], make_release.STORED)  # too small to gain

    def test_checksum_follows_the_files(self):
        files = make_release.collect(self.runner, self.launcher)
        _, first, _ = make_release.build_package(files, "v1", compress=False)
        _, same, _ = make_release.build_package(files, "v1", compress=False)
        with open(os.path.join(self.runner, "SDL2.dll"), "wb") as f:
            f.write(b"dll2")
        _, changed, _ = make_release.build_package(files, "v1", compress=False)
        self.assertEqual(first, same)
        self.assertNotEqual(first, changed)

    def test_needs_both_programs(self):
        os.remove(os.path.join(self.launcher, "WuShiLauncher.exe"))
        with self.assertRaises(SystemExit):
            make_release.collect(self.runner, self.launcher)


if __name__ == "__main__":
    unittest.main()
