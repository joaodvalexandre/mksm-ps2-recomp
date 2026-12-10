"""Tests of tools/make_icon.py (skipped without Pillow)."""

import os
import struct
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))))

try:
    from PIL import Image
except ImportError:  # pragma: no cover
    Image = None

import make_icon


def ico_sizes(path):
    """The sizes in an ICO's directory (0 in a byte means 256)."""
    with open(path, 'rb') as f:
        reserved, kind, count = struct.unpack('<HHH', f.read(6))
        assert (reserved, kind) == (0, 1)
        sizes = []
        for _ in range(count):
            width, height = struct.unpack('<BB', f.read(16)[:2])
            sizes.append((width or 256, height or 256))
    return sizes


@unittest.skipIf(Image is None, 'Pillow is not installed')
class MakeIconTest(unittest.TestCase):
    def test_every_size_in_the_icon(self):
        with tempfile.TemporaryDirectory() as folder:
            source = os.path.join(folder, 'logo.png')
            Image.new('RGBA', (512, 512), (200, 30, 30, 255)).save(source)
            output = os.path.join(folder, 'icon.ico')
            make_icon.make_icon(source, output)
            self.assertEqual(sorted(ico_sizes(output)), [(s, s) for s in make_icon.SIZES])

    def test_keeps_transparency(self):
        with tempfile.TemporaryDirectory() as folder:
            source = os.path.join(folder, 'logo.png')
            Image.new('RGBA', (256, 256), (0, 0, 0, 0)).save(source)
            output = os.path.join(folder, 'icon.ico')
            make_icon.make_icon(source, output, sizes=(32,))
            with Image.open(output) as icon:
                icon.size = (32, 32)
                self.assertEqual(icon.convert('RGBA').getpixel((16, 16))[3], 0)

    def test_refuses_a_logo_that_is_not_square(self):
        with tempfile.TemporaryDirectory() as folder:
            source = os.path.join(folder, 'logo.png')
            Image.new('RGBA', (300, 200)).save(source)
            with self.assertRaises(ValueError):
                make_icon.make_icon(source, os.path.join(folder, 'icon.ico'))


if __name__ == '__main__':
    unittest.main()
