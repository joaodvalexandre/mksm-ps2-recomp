"""Writes the game's icon (assets/icon.ico) from the colour logo (assets/logo-1024.png, see assets/LOGO.md).

    python tools/make_icon.py [--source <png>] [--output <ico>]

The icon holds the sizes Windows asks for (16 to 256 px), each scaled down from the logo with Lanczos filtering
(the small ones are not left to Windows, which scales with a cruder filter). The build adds it to the executable as
the resource GLFW_ICON (scripts/app-icon.cmake): GLFW's window class loads that resource, so the executable, its
window and the taskbar show the logo. Requires Pillow.
"""

import argparse
import os
import sys

SIZES = (16, 24, 32, 48, 64, 128, 256)
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def make_icon(source, output, sizes=SIZES):
    from PIL import Image

    logo = Image.open(source).convert('RGBA')
    if logo.width != logo.height:
        raise ValueError('the logo is not square: %dx%d' % logo.size)
    images = [logo.resize((size, size), Image.Resampling.LANCZOS) for size in sorted(sizes, reverse=True)]
    # Pillow writes one entry for each size in `sizes`, taking the image of that size from append_images
    images[0].save(output, format='ICO', sizes=[(i.width, i.height) for i in images], append_images=images[1:])
    return [i.width for i in images]


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument('--source', default=os.path.join(ROOT, 'assets', 'logo-1024.png'))
    parser.add_argument('--output', default=os.path.join(ROOT, 'assets', 'icon.ico'))
    args = parser.parse_args(argv)
    sizes = make_icon(args.source, args.output)
    print('%s: %s px' % (args.output, ', '.join(str(s) for s in sorted(sizes))))
    return 0


if __name__ == '__main__':
    sys.exit(main())
