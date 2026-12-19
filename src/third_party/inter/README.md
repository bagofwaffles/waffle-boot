# Inter

The boot menu's smooth font: [Inter](https://github.com/rsms/inter) 4.1 by The Inter Project Authors,
under the SIL Open Font License 1.1 (`LICENSE.txt`). Only rasterized glyphs are kept here, no font file.

Each `.txt` file holds one face at one pixel size, the characters 0x20 to 0x7E as 4-bit coverage, written by
`tools/ttf2gray.py` from Inter 4.1's static TrueType files with Pillow (FreeType's default hinting, no
kerning):

| File | Face | Size | Used as |
| --- | --- | --- | --- |
| `inter-medium-16.txt` | Inter Medium | 16 px | body (Normal) |
| `inter-bold-16.txt` | Inter Bold | 16 px | bold body (Normal), bold small (Large) |
| `inter-regular-14.txt` | Inter Regular | 14 px | small (Normal) |
| `inter-bold-14.txt` | Inter Bold | 14 px | bold small (Normal) |
| `inter-bold-18.txt` | Inter Bold | 18 px | titles (Normal), bold body (Large) |
| `inter-medium-15.txt` | Inter Medium | 15 px | body (Small) |
| `inter-bold-15.txt` | Inter Bold | 15 px | bold body (Small) |
| `inter-regular-13.txt` | Inter Regular | 13 px | small (Small) |
| `inter-bold-13.txt` | Inter Bold | 13 px | bold small (Small) |
| `inter-bold-17.txt` | Inter Bold | 17 px | titles (Small) |
| `inter-medium-18.txt` | Inter Medium | 18 px | body (Large) |
| `inter-regular-16.txt` | Inter Regular | 16 px | small (Large) |
| `inter-bold-20.txt` | Inter Bold | 20 px | titles (Large) |

Small, Normal and Large are the Display screen's text sizes. All thirteen files were rasterized with Pillow
13.0.0 and FreeType 2.14.3.

`tools/gray2c.py` turns them into `src/core/display/font_inter.c`; `tools/gray2c.py` without arguments
checks that file, and `tools/regen.py --check` runs it. To change a face or a size, rasterize it again from
the TrueType file and rewrite the C file:

    python3 -I -B tools/ttf2gray.py Inter-Bold.ttf 18 "Inter 4.1 Bold" src/third_party/inter/inter-bold-18.txt
    python3 -I -B tools/gray2c.py --write
