import hashlib
import os
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
import make_release  # noqa: E402


class MakeReleaseTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = self.tmp.name
        self.runner = os.path.join(self.root, "runner")
        self.launcher = os.path.join(self.root, "launcher")
        os.makedirs(self.runner)
        os.makedirs(self.launcher)
        for name, data in (("ps2EntryRunner.exe", b"MZrunner"), ("SDL2.dll", b"dll"), ("notes.txt", b"x"), ("ps2EntryRunner.pdb", b"p")):
            with open(os.path.join(self.runner, name), "wb") as f:
                f.write(data)
        with open(os.path.join(self.launcher, "WuShiLauncher.exe"), "wb") as f:
            f.write(b"MZlauncher")

    def tearDown(self):
        self.tmp.cleanup()

    def test_release_files_and_manifest(self):
        out = os.path.join(self.root, "out")
        make_release.main(["--runner", self.runner, "--launcher", self.launcher, "--out", out])
        self.assertEqual(sorted(os.listdir(out)), ["SDL2.dll", "WuShiLauncher.exe", "manifest.txt", "ps2EntryRunner.exe"])
        with open(os.path.join(out, "manifest.txt")) as f:
            lines = [line.split(" ") for line in f.read().splitlines() if not line.startswith("#")]
        self.assertEqual([line[2] for line in lines], ["SDL2.dll", "ps2EntryRunner.exe", "WuShiLauncher.exe"])
        self.assertEqual(lines[1][0], hashlib.sha256(b"MZrunner").hexdigest())
        self.assertEqual(lines[1][1], "8")

    def test_asset_name(self):
        self.assertEqual(make_release.asset_name("assets/fonts/a.ttf"), "assets__fonts__a.ttf")

    def test_needs_both_programs(self):
        os.remove(os.path.join(self.launcher, "WuShiLauncher.exe"))
        with self.assertRaises(SystemExit):
            make_release.collect(self.runner, self.launcher)


if __name__ == "__main__":
    unittest.main()
