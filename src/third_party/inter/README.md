# Inter

The boot menu's smooth font: [Inter](https://github.com/rsms/inter) 4.1 by The Inter Project Authors,
under the SIL Open Font License 1.1 (`LICENSE.txt`). Only rasterized glyphs are kept here, no font file.

Each `.txt` file holds one face at one pixel size, the characters 0x20 to 0x7E as 4-bit coverage, written by
`tools/ttf2gray.py` from Inter 4.1's static TrueType files with Pillow (FreeType's default hinting, no
kerning):

| File | Face | Size | Used as |
| --- | --- | --- | --- |
| `inter-medium-13.txt` | Inter Medium | 13 px | body |
| `inter-bold-13.txt` | Inter Bold | 13 px | bold body |
| `inter-regular-11.txt` | Inter Regular | 11 px | small |
| `inter-bold-11.txt` | Inter Bold | 11 px | bold small |
| `inter-bold-15.txt` | Inter Bold | 15 px | titles |

`tools/gray2c.py` turns them into `src/core/display/font_inter.c`; `tools/gray2c.py` without arguments
checks that file, and `tools/regen.py --check` runs it. To change a face or a size, rasterize it again from
the TrueType file and rewrite the C file:

    python3 -I -B tools/ttf2gray.py Inter-Bold.ttf 15 "Inter 4.1 Bold" src/third_party/inter/inter-bold-15.txt
    python3 -I -B tools/gray2c.py --write
