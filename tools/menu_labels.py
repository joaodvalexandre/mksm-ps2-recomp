"""Builds menu label pictures in the game's style for any text (docs/QOL.md, sections 1 and 5).

The game's menu labels ("Single Player", "Options", the Options rows, the gold page titles) are pictures, not text:
each is a texture of its own (256x64 or 128x64, 8-bit). To translate them, or to add menu entries, new pictures are
needed in the same lettering. This tool takes the letters from an HD texture pack of those labels (PCSX2's format,
Packs/replacements, never committed), whose texts are known, and composes new labels from them; a letter the samples
do not have comes from a fallback font (Cinzel, OFL, close to the game's chiseled small capitals) drawn in the same
colours and shadow.

    python tools/menu_labels.py glyphs                     # cuts the letters out: Packs/fonts/menu_labels/
    python tools/menu_labels.py sheet <out.png>            # every cut letter, for checking
    python tools/menu_labels.py render "PC Config" <out.png> [--style silver|gold] [--native]
    python tools/menu_labels.py compare <out.png>          # the known labels, original above, rebuilt below

The letters, the sheet and the rendered labels hold game art: keep them in Packs/ (git-ignored) or outside the
repository. Requires Pillow and numpy.
"""
import argparse
import glob
import json
import os
import sys

import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
PACK = os.path.join(ROOT, 'Packs', 'replacements')
OUT = os.path.join(ROOT, 'Packs', 'fonts', 'menu_labels')

# The labels of the pack whose text is known: the first 8 hex digits of the texture hash, the text. All are 256x64 or
# 128x64 PSMT8 textures upscaled 4x (1024x256, 512x256).
SILVER = {
    '1f20b14a': 'Speech Volume', '2c3da23f': 'Sound Effects', '44ffa530': 'Versus Mode', '4ba8bb09': 'Mode',
    '825b1263': 'Controller', '9bb9b438': 'Concept Art', 'a4835567': 'Brightness', 'aa53d013': 'Load Game',
    'b081e382': 'Suffering 2 Demo', 'c56e3638': 'Gameplay', 'e760551b': 'Single Player', 'e79bf668': 'Vs Rounds',
    'f2fe7c16': 'Music Volume', 'f864d544': 'Camera Control', '2c4ae762': 'Photos', '594c2b07': 'Options',
    '6aa678ad': 'Audio', '969aea06': 'Kontent', 'a717e94e': 'Arenas', 'b94a0b79': 'Ko-op', 'ce4e758d': 'Kredits',
    'd8c3b34e': 'Movies', '2d7bcfbe': 'Vs Match Time',
}
GOLD = {'23836b86': 'Audio', '44890bb1': 'Kontent', 'b8cadb85': 'Load Game', 'cc31f7f5': 'Options'}
STYLES = {'silver': SILVER, 'gold': GOLD}

SCALE = 4             # the pack's upscale
INK_LEVEL = 60        # a letter's body: brightness x alpha above this (the shadow is dark)
FALLBACK_FONT = os.path.join(ROOT, 'Packs', 'fonts', 'Cinzel.ttf')


def find_texture(prefix):
    found = glob.glob(os.path.join(PACK, prefix + '*.png'))
    if not found:
        raise SystemExit('the pack has no texture %s* (Packs/replacements)' % prefix)
    return np.asarray(Image.open(found[0]).convert('RGBA')).astype(np.int32)


def ink_of(pixels):
    return pixels[:, :, :3].mean(axis=2) * pixels[:, :, 3] / 255.0


def runs(on, minimum=3):
    found, x = [], 0
    while x < len(on):
        if on[x]:
            start = x
            while x < len(on) and on[x]:
                x += 1
            if x - start >= minimum:
                found.append([start, x])
        else:
            x += 1
    return found


def is_capital(word, i):
    """Drawn as a full capital: an upper-case letter as written ("PC Config"), or a word's first digit."""
    c = word[i]
    return c.isupper() or (i == 0 and c.isdigit())


def expected_width(c, first):
    if first:
        return {'I': 0.55, 'M': 1.6, 'W': 1.7}.get(c, 1.35)
    return {'i': 0.45, 'm': 1.35, 'w': 1.4, '-': 0.6, '2': 0.9}.get(c, 1.0)


def split_label(pixels, text):
    """The columns of each letter of text in a label: [(char, first_of_word, x0, x1)], cut between touching letters
    at the column of least ink."""
    ink = ink_of(pixels)
    column = ink.max(axis=0)
    segments = runs(column > INK_LEVEL)
    # a sliver (a serif's tip, the rough edge of the gold letters) joins its nearer neighbour
    rows = np.where(ink.max(axis=1) > INK_LEVEL)[0]
    sliver = max(8, (rows.max() - rows.min()) // 6)
    merged = True
    while merged and len(segments) > 1:
        merged = False
        for k, (a, b) in enumerate(segments):
            if b - a >= sliver:
                continue
            if k == 0:
                j = 1
            elif k == len(segments) - 1:
                j = k - 1
            else:
                j = k - 1 if a - segments[k - 1][1] <= segments[k + 1][0] - b else k + 1
            lo, hi = min(k, j), max(k, j)
            segments[lo:hi + 1] = [[segments[lo][0], segments[hi][1]]]
            merged = True
            break
    letters = []
    for word in text.split(' '):
        for i, c in enumerate(word):
            letters.append((c, is_capital(word, i)))
    if len(segments) > len(letters):
        raise ValueError('%s: %d pieces for %d letters' % (text, len(segments), len(letters)))
    # give each piece of ink a run of consecutive letters, the widths in proportion (dynamic programming)
    widths = [expected_width(c, f) for c, f in letters]
    n, m = len(letters), len(segments)
    unit = sum(s[1] - s[0] for s in segments) / sum(widths)
    inf = float('inf')
    cost = [[inf] * (m + 1) for _ in range(n + 1)]
    back = [[0] * (m + 1) for _ in range(n + 1)]
    cost[0][0] = 0.0
    for j in range(1, m + 1):
        seg = segments[j - 1][1] - segments[j - 1][0]
        for i in range(1, n + 1):
            for k in range(1, i + 1):  # letters i-k .. i-1 in segment j-1
                if cost[i - k][j - 1] == inf:
                    continue
                want = sum(widths[i - k:i]) * unit
                c = cost[i - k][j - 1] + ((seg - want) / unit) ** 2
                if c < cost[i][j]:
                    cost[i][j] = c
                    back[i][j] = k
    groups, i = [], n
    for j in range(m, 0, -1):
        k = back[i][j]
        groups.append((segments[j - 1], letters[i - k:i]))
        i -= k
    groups.reverse()
    cuts = []
    for (x0, x1), group in groups:
        total = sum(expected_width(c, f) for c, f in group)
        position = x0
        bounds = [x0]
        for c, f in group[:-1]:
            target = position + expected_width(c, f) / total * (x1 - x0)
            window = max(4, int((x1 - x0) / total * 0.3))
            lo, hi = int(target - window), int(target + window)
            lo, hi = max(lo, bounds[-1] + 2), min(hi, x1 - 2)
            cut = lo + int(np.argmin(ink[:, lo:hi].sum(axis=0))) if hi > lo else int(target)
            bounds.append(cut)
            position = target
        bounds.append(x1)
        for (c, f), a, b in zip(group, bounds[:-1], bounds[1:]):
            cuts.append((c, f, a, b, len(group) == 1))  # alone: its piece of ink touched no other letter
    return cuts


def bottom_of(pixels, x0, x1):
    """The lowest row of a letter's ink (a row counts when a few of its columns have ink)."""
    ink = ink_of(pixels[:, x0:x1]) > INK_LEVEL
    rows = np.where(ink.sum(axis=1) >= 3)[0]
    return int(rows.max()) if len(rows) else pixels.shape[0] - 1


def baseline_of(pixels, cuts):
    """A label's baseline: the median bottom of its letters (a V's point or an R's tail go lower)."""
    return int(np.median([bottom_of(pixels, c[2], c[3]) for c in cuts]))


def cmd_glyphs(args):
    os.makedirs(OUT, exist_ok=True)
    index = {}
    for style, table in STYLES.items():
        glyphs = {}
        samples = {}
        for prefix, text in table.items():
            pixels = find_texture(prefix)
            try:
                cuts = split_label(pixels, text)
            except ValueError as error:
                print('skipped:', error)
                continue
            base = baseline_of(pixels, cuts)
            for c, first, x0, x1, alone in cuts:
                key = ('cap_' if first else 'small_') + ('%04x' % ord(c.lower() if not first else c))
                samples.setdefault(key, []).append((prefix, text, x0, x1, alone, base))
        # per letter: a sample that stood alone if there is one, else the one nearest the letters' usual width (a cut
        # between touching letters can go wrong; the median width marks the good ones)
        chosen = []
        for key, found in samples.items():
            median = float(np.median([s[3] - s[2] for s in found]))
            alone = [s for s in found if s[4]]
            pool = alone or found
            chosen.append((key, min(pool, key=lambda s: abs((s[3] - s[2]) - median))))
        cache = {}
        for key, (prefix, text, x0, x1, alone, base) in chosen:
            if prefix not in cache:
                cache[prefix] = find_texture(prefix)
            pixels = cache[prefix]
            c = chr(int(key.split('_')[1], 16))
            first = key.startswith('cap_')
            if True:
                width = x1 - x0
                pad = 10  # the shadow reaches past the ink
                a, b = max(0, x0 - pad), min(pixels.shape[1], x1 + pad)
                piece = pixels[:, a:b].astype(np.uint8).copy()
                # outside the cut, only the shadow of this letter's own side: fade the neighbours' ink away
                fade = np.ones(b - a)
                fade[:x0 - a] = np.linspace(0.0, 1.0, x0 - a, endpoint=False) if x0 > a else fade[:0]
                fade[x1 - a:] = np.linspace(1.0, 0.0, b - x1) if b > x1 else fade[:0]
                ink = ink_of(piece.astype(np.int32)) > INK_LEVEL
                alpha = piece[:, :, 3].astype(float)
                outside = np.zeros_like(alpha, dtype=bool)
                outside[:, :x0 - a] = True
                outside[:, x1 - a:] = True
                alpha[outside & ink] = 0
                alpha *= fade[None, :] ** 0.5
                piece[:, :, 3] = alpha.astype(np.uint8)
                name = '%s_%s.png' % (style, key)
                Image.fromarray(piece, 'RGBA').save(os.path.join(OUT, name))
                glyphs[key] = {'file': name, 'char': c, 'first': first, 'width': width, 'left_pad': x0 - a,
                               'baseline': base, 'from': text, 'alone': alone}
        index[style] = glyphs
        print('%s: %d letters' % (style, len(glyphs)))
    with open(os.path.join(OUT, 'glyphs.json'), 'w', encoding='utf-8') as f:
        json.dump(index, f, indent=1, ensure_ascii=False)


def load_index():
    path = os.path.join(OUT, 'glyphs.json')
    if not os.path.exists(path):
        raise SystemExit('run "glyphs" first')
    with open(path, encoding='utf-8') as f:
        return json.load(f)


class Fallback:
    """The letters the samples lack, drawn with the fallback font in the style's colours, sized to the samples."""

    def __init__(self, style, glyphs):
        self.style = style
        self.cap = self.small = None
        if not os.path.exists(FALLBACK_FONT):
            return
        caps = [g for g in glyphs.values() if g['first']]
        smalls = [g for g in glyphs.values() if not g['first']]
        self.cap_height = self.measure(caps)
        self.small_height = self.measure(smalls)
        self.cap = ImageFont.truetype(FALLBACK_FONT, int(self.cap_height * 1.45))
        self.small = ImageFont.truetype(FALLBACK_FONT, int(self.small_height * 1.45))
        for font in (self.cap, self.small):
            try:
                font.set_variation_by_axes([600])  # between regular and bold, as the game's
            except Exception:
                pass
        self.colours = self.sample_colours(glyphs)

    def measure(self, glyphs):
        heights = []
        for g in glyphs:
            if g['char'] not in 'HEIKLMNTXZhekilmntxz':
                continue
            px = np.asarray(Image.open(os.path.join(OUT, g['file']))).astype(np.int32)
            rows = np.where(ink_of(px).max(axis=1) > INK_LEVEL)[0]
            heights.append(rows.max() - rows.min())
        return float(np.median(heights)) if heights else 60.0

    def sample_colours(self, glyphs):
        # the mean colour and alpha of the letters' ink, row by row from the baseline up (the pack keeps the GS's
        # alpha, 128 for opaque), and the shadow's colour and strength
        sums = {}
        shadow_rgb, shadow_alpha = [], []
        for g in glyphs.values():
            px = np.asarray(Image.open(os.path.join(OUT, g['file']))).astype(np.float64)
            mask = ink_of(px.astype(np.int32)) > INK_LEVEL
            around = (px[:, :, 3] > 16) & ~mask
            shadow_rgb.append(np.median(px[:, :, :3][around], axis=0))
            shadow_alpha.append(np.percentile(px[:, :, 3][around], 90))
            for y in range(px.shape[0]):
                row = mask[y]
                if row.any():
                    up = g['baseline'] - y
                    s = sums.setdefault(up, [np.zeros(4), 0])
                    s[0] += px[y, row, :4].sum(axis=0)
                    s[1] += row.sum()
        self.shadow_rgb = np.median(shadow_rgb, axis=0)
        self.shadow_alpha = float(np.median(shadow_alpha))
        return {up: s[0] / s[1] for up, s in sums.items() if s[1]}

    def glyph(self, c, first, baseline, height):
        if not self.cap:
            raise SystemExit('no sample of %r and no fallback font (%s)' % (c, FALLBACK_FONT))
        font = self.cap if first else self.small
        text = c if first else c.lower()
        width = int(font.getlength(text)) + 40
        mask = Image.new('L', (width, height), 0)
        ImageDraw.Draw(mask).text((20, baseline), text, font=font, fill=255, anchor='ls')
        m = np.asarray(mask.filter(ImageFilter.GaussianBlur(1.2))).astype(np.float64) / 255.0
        colour = np.zeros((height, width, 4))
        known = sorted(self.colours)
        for y in range(height):
            up = baseline - y
            nearest = min(known, key=lambda k: abs(k - up)) if known else 0
            colour[y, :] = self.colours.get(nearest, (230, 230, 230, 120))
        # the soft shadow around the letter, a little below and to the right
        shadow = np.asarray(mask.filter(ImageFilter.GaussianBlur(8))).astype(np.float64) / 255.0
        shadow = np.roll(np.roll(shadow, 3, axis=0), 3, axis=1)
        shadow = np.clip(shadow * 1.6, 0.0, 1.0) * self.shadow_alpha
        ink_alpha = m * colour[:, :, 3]
        alpha = ink_alpha + shadow * (1.0 - m)
        weight = (ink_alpha / np.maximum(alpha, 1e-6))[:, :, None]
        rgb = colour[:, :, :3] * weight + self.shadow_rgb[None, None, :] * (1.0 - weight)
        out = np.dstack([rgb, alpha]).clip(0, 255).astype(np.uint8)
        ink = np.where(m.max(axis=0) > 0.25)[0]
        return out, int(ink.min()), int(ink.max()) + 1


def compose(text, style, index):
    glyphs = index[style]
    fallback = None
    pieces = []
    height = None
    baseline = None
    for g in glyphs.values():
        img = Image.open(os.path.join(OUT, g['file']))
        height = img.height
        baseline = g['baseline']
        break
    word_start = True
    space = 0.45 * (np.median([g['width'] for g in glyphs.values() if not g['first']]))
    for c in text:
        if c == ' ':
            pieces.append(('space', space))
            word_start = True
            continue
        first = c.isupper() or (word_start and c.isdigit())
        word_start = False
        g = glyphs.get(('cap_' if first else 'small_') + '%04x' % ord(c if first else c.lower()))
        if g is not None:
            px = np.asarray(Image.open(os.path.join(OUT, g['file'])))
            shift = baseline - g['baseline']
            px = np.roll(px, shift, axis=0)
            pieces.append(('glyph', px, g['left_pad'], g['left_pad'] + g['width']))
        else:
            if fallback is None:
                fallback = Fallback(style, glyphs)
            px, x0, x1 = fallback.glyph(c, first, baseline, height)
            pieces.append(('glyph', px, x0, x1))
    tracking = 2
    width = 20 + sum(p[1] if p[0] == 'space' else (p[3] - p[2]) + tracking for p in pieces) + 40
    canvas = np.zeros((height, int(width), 4), dtype=np.float64)
    x = 20.0
    for p in pieces:
        if p[0] == 'space':
            x += p[1]
            continue
        px, x0, x1 = p[1].astype(np.float64), p[2], p[3]
        left = int(round(x - x0))
        a0, a1 = max(0, left), min(canvas.shape[1], left + px.shape[1])
        src = px[:, a0 - left:a1 - left]
        dst = canvas[:, a0:a1]
        sa = src[:, :, 3:4] / 255.0
        da = dst[:, :, 3:4] / 255.0
        oa = sa + da * (1 - sa)
        dst[:, :, :3] = (src[:, :, :3] * sa + dst[:, :, :3] * da * (1 - sa)) / np.maximum(oa, 1e-6)
        dst[:, :, 3:4] = oa * 255
        x += (x1 - x0) + tracking
    return Image.fromarray(canvas.clip(0, 255).astype(np.uint8), 'RGBA')


def fit(image, size):
    """Into the texture size the game uses (the label at the left, as the game's), 4x."""
    w, h = size
    out = Image.new('RGBA', (w * SCALE, h * SCALE), (0, 0, 0, 0))
    if image.width > out.width:
        image = image.resize((out.width, image.height * out.width // image.width), Image.LANCZOS)
    out.alpha_composite(image, (0, 0))
    return out


def cmd_render(args):
    index = load_index()
    image = compose(args.text, args.style, index)
    natural = image.width / SCALE
    size = (128, 64) if natural <= 120 else (256, 64)
    image = fit(image, size)
    if args.native:
        image = image.resize(size, Image.LANCZOS)
    image.save(args.out)
    print('%s: %dx%d (%s texture %dx%d)' % (args.out, image.width, image.height, args.style, size[0], size[1]))


def cmd_sheet(args):
    index = load_index()
    tiles = []
    for style, glyphs in index.items():
        for key in sorted(glyphs):
            tiles.append((style, glyphs[key]))
    cols = 12
    cell = (110, 150)
    sheet = Image.new('RGB', (cols * cell[0], ((len(tiles) + cols - 1) // cols) * cell[1]), (45, 35, 55))
    draw = ImageDraw.Draw(sheet)
    for i, (style, g) in enumerate(tiles):
        img = Image.open(os.path.join(OUT, g['file'])).convert('RGBA')
        img = img.resize((img.width // 2, img.height // 2))
        x, y = (i % cols) * cell[0], (i // cols) * cell[1]
        bg = Image.new('RGBA', img.size, (45, 35, 55, 255))
        bg.alpha_composite(img)
        sheet.paste(bg.convert('RGB').crop((0, 0, min(cell[0], bg.width), min(cell[1] - 16, bg.height))), (x, y + 16))
        draw.text((x + 2, y + 2), '%s %s %s' % (style[0], g['char'], 'C' if g['first'] else ''), fill=(255, 255, 0))
    sheet.save(args.out)
    print(args.out, len(tiles), 'letters')


def cmd_compare(args):
    index = load_index()
    rows = []
    for style, table in STYLES.items():
        for prefix, text in list(table.items())[: args.count]:
            original = Image.fromarray(find_texture(prefix).astype(np.uint8), 'RGBA')
            rebuilt = compose(text, style, index)
            rows += [original, rebuilt]
    extra = [compose(t, 'silver', index) for t in args.extra]
    rows += extra
    width = 512
    tile = 64
    sheet = Image.new('RGB', (width, tile * len(rows)), (45, 35, 55))
    for i, img in enumerate(rows):
        img = img.resize((img.width // 2, img.height // 2))
        bg = Image.new('RGBA', img.size, (45, 35, 55, 255))
        bg.alpha_composite(img)
        sheet.paste(bg.convert('RGB').crop((0, 0, min(width, bg.width), min(tile, bg.height))), (0, i * tile))
    sheet.save(args.out)
    print(args.out)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = parser.add_subparsers(dest='command', required=True)
    sub.add_parser('glyphs').set_defaults(run=cmd_glyphs)
    p = sub.add_parser('sheet')
    p.add_argument('out')
    p.set_defaults(run=cmd_sheet)
    p = sub.add_parser('render')
    p.add_argument('text')
    p.add_argument('out')
    p.add_argument('--style', choices=sorted(STYLES), default='silver')
    p.add_argument('--native', action='store_true', help='the size the game uses, not 4x')
    p.set_defaults(run=cmd_render)
    p = sub.add_parser('compare')
    p.add_argument('out')
    p.add_argument('--count', type=int, default=6, help='known labels of each style')
    p.add_argument('--extra', nargs='*', default=[], help='more texts to render below')
    p.set_defaults(run=cmd_compare)
    args = parser.parse_args()
    args.run(args)


if __name__ == '__main__':
    main()
