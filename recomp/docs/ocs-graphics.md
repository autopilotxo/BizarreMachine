# Using the OCS/ECS (floppy) graphics in the CD32 port: findings

Extracted with `tools/extract_chaos.py` (see README). Compared file by file with the CD32 data.

## Identical on both versions
am_back, am_font, am_itext, am_outr0-2, am_tapes, levsdat, the instrument files (lev1-4.ins,
lev9.ins, shop.ins, shop1.ins), shop1.sng, lev6bak and several map files (b1, c1, d1, f1, o1, p1chaos.cas).

## Same format, small differences (drop-in replacements)
* Level graphics `lev1bak..lev5bak.bin`: 1-3% of bytes differ (touch-ups). Swapping them in works.
* Screens `am_equip`, `am_dead`: about 1% differ.
* Maps `?1chaos.cas`: 11-36 bytes differ (a few tiles/placements), not palettes.
* `sngarc.bin`/`sngarc2.bin`: the music banks are identical; the pictures in them differ.

## Sprites: different file layout, same art (mostly)
The CD32 sprite files of types 4 (32x32 frames) and 8 (32x48) hold 4-bit chunky pixels (two
per byte); the CD32 game converts them to planar frames after loading (routine $2A3E, via
$2B04/$2B4C). The floppy files hold the frames already planar (per line: left 16 pixels as 4
plane words, then the right 16 pixels). `tools/ocs2cd32.py` converts floppy sprites to the CD32
layout; types 3 and 5 are stored the same way on both. The type of each file is in the game's
table at $17F7E (`tools/sprite_types.txt`: name, type, frames).

How close the floppy art is to the CD32 art (after conversion):

| Match | Files |
|---|---|
| 99-100% | robot, frogger, rat, blob, barongun |
| 95-99% | brigand, gentlman, navvie, preacher, compost, guard, dustdevl, cocoon, mace, emplacmt, gyro_big, halftrak, engyball, steamjet, spider, slug, emplgun, mechanic, thumper |
| 86-94% | mercenry, thug, lizman, sewer, kangaroo, misslink, beast, dhturret, fire_man, beetle, revdome |
| 74-79% | hand, stonewat, lobber, thebaron |
| 39% | rockman (largely redrawn for the CD32) |

Tested in the port: the game runs and draws correctly with all floppy graphics swapped in.
The catch is colour: the CD32 changed some sprite palettes (they are in the program, not in
the data files) and recoloured sprites to match, so e.g. the floppy Rock Man shows up teal
with the CD32 palette. Using the floppy art properly also needs the floppy palettes, taken
from the floppy program (`achaos` in chaos_ocs).

CD32-only sprite files (`panel`, `getready`, `nodes`, `sp8x8`, `expl1616`, `expl3232`,
`tranmask`) are stored inside other files (`static.bin` and others) on the floppies.

## Palettes (graphics = ocs)

On the floppy version the sprites and the background share one 16-colour palette per world
(sprites are 4 bitplanes over a 4-bitplane playfield). The CD32 version adds a 16-colour set
per sprite type (bitplanes 4-7 select the set) and recoloured some sprites for that. With
`graphics = ocs` every set is drawn with the world's floppy palette.

The floppy palettes are not stored as plain colour tables anywhere in the floppy files, so
they are read from screenshots of the floppy version: each 16x16 block of the screenshot is
matched against the level tiles (index -> colour), and the two colours only sprites use from
a matching sprite frame. World 1 (from the Mercenary sprite at 237,138 and the tiles):

    000 DFD DD5 E90 9BD 964 750 540 665 678 554 321 88A 586 364 243

Worlds 2-4 were read the same way from screenshots, mostly from sprite frames (Gentleman,
Navvie, Lobber, Thug, Guard, Preacher matched pixel for pixel):

    world 2 ($232DE): 000 DFD DD5 E90 9BC A70 850 540 765 878 654 321 998 686 465 243
    world 3 ($235E0): 000 FFF DD5 E90 9BD 965 753 543 666 679 555 322 88A 586 366 044
    world 4 ($238E2): 000 FFF DD5 E96 AAB 866 655 444 566 678 455 322 88A 586 465 433

Which CD32 table belongs to which world comes from the maps: the map header's third word
(low byte) is the palette number ($B24): maps a-d 3, e-h 0, i-l 4, m-p 9. The tables used by
the last levels ($23EE6, $241E8, $244EA) have no floppy palette yet and keep the CD32
background colours for sprites. Colour 0 of a sprite set is sometimes the ground colour
(items on the ground are drawn opaque with it); it is mapped to the nearest ground colour.
Only gameplay is recoloured; the status bar in the copper list (line 231) is what marks a
gameplay frame (menus have a similar section at line 255).

The world is recognised each frame by matching colours 1-15 against the CD32 world palettes
(tables at $22FDC, $232DE, $235E0, $238E2, $23BE4, $23EE6, $241E8, $244EA in the program);
the same fit gives the fade level, so fades still work.
