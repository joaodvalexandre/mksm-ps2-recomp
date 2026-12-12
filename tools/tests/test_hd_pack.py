import io
import os
import sys
import tempfile
import unittest
import zipfile
from contextlib import redirect_stdout

sys.path.insert(0, os.path.join(os.path.dirname(__file__), ".."))
import hd_pack  # noqa: E402


class ParseNameTest(unittest.TestCase):
    def test_palette_whole(self):
        n = hd_pack.parse_name("b0533312bc9afd02-aa96aed0cd5ca2ce-00001994.png")
        self.assertEqual((n["tex"], n["clut"], n["bits"], n["psm"], n["tw"], n["th"]),
                         (0xB0533312BC9AFD02, 0xAA96AED0CD5CA2CE, 0x1994, 0x14, 6, 6))
        self.assertTrue(n["has_palette"])
        self.assertIsNone(n["region"])

    def test_direct_colour(self):
        n = hd_pack.parse_name("1f-00000d80.dds")
        self.assertEqual((n["tex"], n["clut"], n["has_palette"], n["dds"]), (0x1F, 0, False, True))

    def test_regions(self):
        n = hd_pack.parse_name("a-b-r641x201-00001994.png")
        self.assertEqual(n["region"], (641, 201))
        self.assertIsNone(n["old_region"])
        n = hd_pack.parse_name("a-r16x8-00000000.png")
        self.assertEqual((n["region"], n["has_palette"]), ((16, 8), False))
        n = hd_pack.parse_name("a-b-r0020000000400000-00000013.png")
        self.assertEqual((n["old_region"], n["region"]), (0x20000000400000, (64, 32)))
        n = hd_pack.parse_name("a-b-00005994.png")
        self.assertEqual(n["bits"], 0x1994)
        n = hd_pack.parse_name("a-r10-00000001.png")
        self.assertEqual((n["old_region"], n["has_palette"]), (0x10, False))

    def test_case_and_paths(self):
        n = hd_pack.parse_name("dir\\sub/ABC-DEF-0000ABCD.PNG")
        self.assertEqual((n["tex"], n["clut"], n["bits"]), (0xABC, 0xDEF, 0xABCD))

    def test_bad_names(self):
        for bad in ["abc-00000001-mip1.png", "abc-00000001.jpg", "abc.png", "-00000001.png", "abc--00000001.png",
                    "abc-zz-00000001.png", "abc-def-r5-r6-00000001.png", "abc-r16x-00000001.png",
                    "abc-def-rzz-00000001.png", "abc-000000001.png", "00000000000000001-1.png",
                    "abc-def-ghi-jkl-00000001.png", "abc-def-r1x1-00000001-mip1.png", "readme", ".png"]:
            self.assertIsNone(hd_pack.parse_name(bad), bad)


class StatsTest(unittest.TestCase):
    NAMES = ["a/1-2-00000013.png", "b/1-2-00000013.png", "1-r4x4-00000013.png", "1-00000013.dds",
             "1-2-00000013-mip1.png", "notes.txt", "3-4-00000014.png", "5-00000000.png"]

    def check(self, res):
        self.assertEqual(res["files"], 8)
        self.assertEqual((res["ignored"], res["unparsed"], res["duplicates"], res["textures"]), (1, 1, 1, 5))
        self.assertEqual(res["per_psm"], {"T8": 3, "T4": 1, "CT32": 1})
        self.assertEqual((res["palette"], res["direct"], res["regions"], res["dds"]), (2, 3, 1, 1))
        self.assertEqual(res["bad"], ["1-2-00000013-mip1.png"])
        self.assertEqual(res["bytes"], 5 * 10)

    def test_folder(self):
        with tempfile.TemporaryDirectory() as d:
            for n in self.NAMES:
                p = os.path.join(d, *n.split("/"))
                os.makedirs(os.path.dirname(p), exist_ok=True)
                with open(p, "wb") as f:
                    f.write(b"x" * 10)
            self.check(hd_pack.stats(d))

    def test_zip_stored_and_deflated(self):
        with tempfile.TemporaryDirectory() as d:
            path = os.path.join(d, "pack.zip")
            with zipfile.ZipFile(path, "w") as z:
                z.writestr(zipfile.ZipInfo("pack/"), "")
                for i, n in enumerate(self.NAMES):
                    z.writestr(n, b"x" * 10, compress_type=zipfile.ZIP_STORED if i % 2 else zipfile.ZIP_DEFLATED)
            res = hd_pack.stats(path)
            self.check(res)
            text = hd_pack.format_stats(res)
            self.assertIn("names that do not parse: 1", text)
            self.assertIn("T8", text)

    def test_cli(self):
        with tempfile.TemporaryDirectory() as d:
            with open(os.path.join(d, "1-2-00000013.png"), "wb") as f:
                f.write(b"x")
            out = io.StringIO()
            with redirect_stdout(out):
                self.assertEqual(hd_pack.main(["stats", d]), 0)
            self.assertIn("textures: 1", out.getvalue())
            self.assertEqual(hd_pack.main(["stats", os.path.join(d, "missing")]), 2)


if __name__ == "__main__":
    unittest.main()
