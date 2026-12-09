# The Wu Shi Recomp logo

How the logo is built and how to change it. The SVG files are the source: edit them in Inkscape (or any SVG editor,
or by hand), then export the PNGs again.

## Files

| File | What |
|---|---|
| `logo-dragon-blades.svg` | the base: disc, whole dragon, blades and blood, no centrepiece |
| `logo.svg` / `logo.png` / `logo-1024.png` | colour logo with the **shrine** (the main logo) |
| `logo-statue.svg` / `logo-statue.png` / `logo-statue-1024.png` | colour logo with the **statue** (the hooded monk) |
| `logo-black.*`, `logo-statue-black.*` | one colour, black, **no blood**: for light backgrounds |
| `logo-white.*`, `logo-statue-white.*` | one colour, white, **no blood**: for dark backgrounds |
| `logo-editable.svg` | both centrepieces as layers (the shrine layer is hidden); toggle them in Inkscape |
| `logo-v1*`, `logo-v3*` | earlier designs, kept for reference |

PNGs are 512 px (`*.png`) and 1024 px (`*-1024.png`), transparent background. The README shows `logo-white.png` in
dark mode and `logo-black.png` in light mode.

## How a colour logo is built (bottom to top)

The canvas is 1280 x 1280 with the origin in the middle (`viewBox="-640 -640 1280 1280"`).

1. **`disc`**: a circle of radius 490.5 in `#151517`, with a faint dust texture (the `dust` filter at 10%).
2. **`dragon`**: one red path (`#921d1d`, `grain` filter), clipped to the disc (`discClip`, radius 490). The dragon is
   **always whole**: its body is a full S down to the tail. It is never reshaped around a centrepiece.
3. **The centrepiece** (`shrine` or `statue`), also clipped to the disc:
   - `padding-<name>`: the outline, 20 units wide around the gold shape, in the disc's colour and with the same dust
     texture (`padding-dust-<name>`), so it reads as part of the background. It hides the dragon behind the
     centrepiece. The statue's padding also fills its face and the gaps in the robe and runs down to the edge of the
     disc, so no dragon shows through the statue; the shrine's padding closes the slits under the roof but leaves the
     openings between the pillars.
   - `gold-<name>`: the gold shape (`#d6a243`, `grain` filter).
4. **`blades`**: 8 ring segments between radius 489.5 and 572.5, gradient `bladeShade`, `metal` filter and a dark
   outline. The cuts between blades curve from the inner to the outer edge, so the ring reads like Kung Lao's hat; the
   disc meets the blades on the inside all the way round.
5. **`blood`** (colour logos only): flat red (`#a3141a`, `grain` filter) with a dark outline, clipped to the blades
   (`bladeClip`). It is splattered as off a spinning saw blade: a smear along each blade's outer edge, thick at the start
   and tapering in the direction of the spin, then trails of teardrops flung after it. Paths: `blood-outline` and
   `blood-fill` (the same shapes, the outline drawn first).

## How the black and white versions are built

One colour (`#000000` or `#ffffff`), **no blood, no disc, no textures**: the dragon and the blades in the colour, the
centrepiece's padding cut out of the dragon (a mask), the gold shape in the colour on top. Keep them in step with the
colour logos whenever the dragon, the blades or a centrepiece change.

## Common changes

- **Change the dragon or the blades**: change them in `logo-dragon-blades.svg`, then copy the same `dragon` / `blades`
  paths into `logo.svg`, `logo-statue.svg` and `logo-editable.svg` (and the one-colour versions), so every logo keeps
  the identical base.
- **Change a centrepiece**: edit its `gold-<name>` path, then redraw its `padding-<name>` path as the gold shape grown by
  20 units (Inkscape: duplicate the gold path, Path > Linked Offset or Outset, and close any openings the dragon must
  not show through).
- **Add a new centrepiece**: copy `logo-dragon-blades.svg`, add a group with a `padding-<name>` and a `gold-<name>`
  path between the dragon and the blades, inside the disc clip, and make its black and white versions the same way.
- **Remove the blood** (or change it): the `blood` group is independent; it only ever sits on the blades.

## Export the PNGs

```
rsvg-convert -w 512  -h 512  logo.svg -o logo.png
rsvg-convert -w 1024 -h 1024 logo.svg -o logo-1024.png
```

or with Inkscape: `inkscape logo.svg --export-type=png --export-filename=logo.png -w 512 -h 512`. Do the same for every
SVG that changed.

## Rules

- The game is called only **MKSM** in the project's text and images (no full title, no Midway / NetherRealm / Warner
  Bros. names or marks). The logo has no lettering.
- Blood only on the blades, and only in the colour versions.
- The outline around a centrepiece has the disc's colour and texture, never a different colour.
- Every logo uses the same dragon, disc, blades and blood; only the centrepiece differs.
