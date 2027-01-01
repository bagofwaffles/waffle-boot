How the boot menu's screens look and read, so that a new screen or line fits with the rest. The menu's
logic and its lines are in `src/core/ui/menu.c` and `src/core/ui/lines.c`; the view that draws them and
turns the keys and knobs into the menu's keys is in `src/core/ui/view.c` and `src/core/ui/view_draw.c`,
with a file for each further [navigation style](#navigation-styles),
over the drawing layer in `src/core/ui/gfx.c`. Everything here may change except the rules under
[Menus and keys](#menus-and-keys), the gray formula (S-15.173) and the hand-over frame (S-15.132). The
pictures in `docs/ui/` are drawn by the bootloader's own code (`tools/ui-shots.sh`); see
[The screens](#the-screens).

## The view over the menu

The menu is the logic: every screen, item, setting, hold and action is its own, with a digit for each
item. The view reads the menu's lines and draws them as rows, and sends the menu the digits' key events
for the M keys and the knobs. It never acts on its own, so every rule below holds whichever keys are
used. The number keys go to the menu unchanged.

The sections from here to [Keys and knobs](#keys-and-knobs) describe the default navigation style, Tabs;
[Navigation styles](#navigation-styles) has the other four.

In Buttons the menu draws every screen itself, in the console's look of earlier versions
([The console look](#the-console-look)); in Pages it draws the key test, and in every style but Tabs the
boot logo's picture before its save. [Recovery](#recovery) has the view's look, drawn by the front's own
code (`src/front/`). The installer and the boot prompt (`make image BOOT_PROMPT=1`) use the view's parts
outside the menu (see [The installer](#the-installer)).

## The frame

Every screen is one frame on the 480 × 222 panel (S-13c); x counts from the left, y from the top.

| Part | Where | What |
| --- | --- | --- |
| Notice | y 0 to 25, while protected writes is on | `Protected writes on` with the lock, in the danger color |
| Title | the next 23 pixels, below a tab's page | the screen's name as a heading |
| Rows | from the top (4 on a tab's page) to 196 over a bar, to 218 with none | sections, items and text, scrolled to keep the selection in view (the first item with every row above it, the last with every row below, when they fit with it; past that a knob scrolls a row a detent); a thin scroll bar at the right when they do not fit |
| Bar | y 198–221 | the tab bar on a tab's page, the soft keys below it, nothing on a screen with no soft key |

- **No header.** A tab's page starts its rows at the top: the tab bar names the page. A screen below a
  tab's page has its name as its first line, in capitals with a rule like a section's heading, and it
  stays there while the rows scroll. The running slot and the version are on Device Info.
- **Protected writes on** is always shown: on every screen of the view, a notice pinned at the top, the
  lock and `Protected writes on` on the danger color, over the title and the rows.
- **Rows.** Every item is one row at all times: its icon, its label and, at the right, its value. The
  selected item has a panel with an accent stripe at its left; its label keeps the body face. A section's
  heading (`START`, `DEVICE`, `OS FILES`, `UNIT`, `ACCESS`) stands over its first row with a rule. Content lines (a result, a
  run's steps, Device Info's values, a dim line under an item) are text rows in their console style. A
  list longer than its room ends at the last row that fits whole.
- **Bar.** On the four tab pages the tab bar names the tabs, the current one in the accent with a line
  over it. Below them each M key has a cell: `Back`, a key the screen names (`Restart`, `Other`),
  `Select` or a hold (`Hold 5 s`); a cell with nothing is empty, and a screen with no soft key at all has
  no bar.

### Tabs

| Tab | M key | Page |
| --- | --- | --- |
| Boot | M1 | the main screen: Continue to OS, Device info, Developer menu, then the OS files of `/os` |
| Install | M2 | Install firmware, from a computer (the main screen's 1) |
| Settings | M3 | Settings |
| System | M4 | System |

A screen opened from a tab's page is under that tab, and its bar has the soft keys.

The Boot page's last section, `OS files`, has a row for each OS file of `/os` with its size, as the OS
Files screen lists them, or that screen's line when there are none or the folder cannot be read. `/os` is
read once the page's first frame has gone out (`Reading /os...` until then), and again when the page comes
back from a screen below it, never on a tab change. A file's row opens its OS File screen, whose back key,
and the back key on its install's or removal's result, return to the Boot page. The menu's 6 still opens
the OS Files screen.

### Motion

Every motion is a function of time, never of a number of frames. The highlight and the scroll of a long
list follow their target as a critically damped spring: from rest a single detent's move is about a
third done after one TE period, more than two thirds after two, 95 % done at 64 ms and at rest by about 85 ms,
with no overshoot. A turn during a move retargets it from where it is with its speed kept, so a fast spin
tracks the knob, a little behind it, and stops on the row. Several steps in one frame move the selection
by all of them, held at the list's ends. The tab line slides in 180 ms and a sheet rises in 200 ms, each
eased out (cubic). A new screen and a changed value appear at once.

While the motion is on, the boot menu draws into two frame buffers in turn: a frame is drawn into the
buffer that is not going out, timed to be done just before the panel's next TE edge, and starts at that
edge, so a motion can get a frame every TE period (about 60 a second), with the knobs' latest turns in
it. A frame that only a motion changed redraws the band that moved since the frame its buffer holds.
During a long operation, an install, a scan or while the host is held, and on the screens the menus draw
themselves, there is one frame buffer and frames go out as before. With one buffer a frame waits for the
panel's last transfer (about 15 ms) and then for its TE edge: the maintainer read 9 frames 35 ms apart
for a detent's glide there, two TE periods a frame.

### Sheets

An item that removes, erases, formats or overwrites opens a sheet as the key that chooses it goes down:
the item's question (`Factory reset?`) with its warning icon, a line on what it does (the view's own help
for that item), and a bar. The rows behind it dim, and the hold has begun. That key (M4 below a tab's
page, a knob's click anywhere) kept down for 5 s confirms it: the bar fills in the danger color,
`Keep holding. Release to cancel.` under it, and M4's cell says `Keep holding`. Let go early, any other
key pressed (M1 is `Cancel`) or a knob turned, the sheet closes and nothing is done.

<img src="../docs/ui/view-system-sheet.png" width="480" alt="The factory reset's sheet as the click goes down"> <img src="../docs/ui/view-system-held.png" width="480" alt="The click held for half the time">

The boot logo's picture before its save keeps the whole screen: no sheet covers it, and the hold fills M4's
cell alone.

<img src="../docs/ui/view-logo.png" width="480" alt="A picture before its save"> <img src="../docs/ui/view-logo-held.png" width="480" alt="Its save held">

### The installer

`ui_form_render()` (`waffle/ui/form.h`) draws a screen of console lines outside the menu: a heading with the
version at its right, the lines as text rows, one dim line over the soft keys, the soft keys and a hold's
sheet. It is always in Large and Compact, in the device's default scheme.

- M1 is the way out (`Old OS`) and M4 the main action (`Write trial`, `Install`, `Try again`); the commit
  screen has `Trial again` on M2. Each is held for 5 s: its press opens the sheet and starts the hold, the
  other end of the bar is `Cancel`, and letting go or any other key cancels. The number keys 1, 2 and 8 do the same.
- `Hold a key for 5 s to confirm.` stands over the soft keys on a screen where one has to be held.
- On the key check M4 is the key under test, so its cell is empty.
- The knobs do nothing: no row is selected.

<img src="../docs/ui/installer-commit.png" width="480" alt="The installer: the trial booted"> <img src="../docs/ui/installer-commit-held.png" width="480" alt="The installer: Install held">

## Keys and knobs

| Key | On a tab's page | Below a tab's page | On a sheet |
| --- | --- | --- | --- |
| M1 to M4 | the tab | the soft keys: M1 Back (the screen's 8), M2 and M3 the screen's other keys, M4 Select (held on an item a hold confirms: its hold) | M4 kept down from Select: 5 s confirms; any other M key cancels (M1 is `Cancel`) |
| Knob click (any of the four) | chooses the selected item; held on an item a hold confirms, its hold | the same | the click that opened it, kept down 5 s, confirms; any other click cancels |
| Knob 1, 3 or 4 turned | moves the selection, a step a detent: to the next item while it shows, else the rows scroll a row toward it (or toward the list's end past the first or last item, or on a screen with no item) | the same | cancels the hold |
| Knob 2 turned | turns the selected switch on (clockwise) or off; on the scheme picker it moves the selection | the same | cancels the hold |
| Number keys | as the menu reads them | as the menu reads them | as the menu reads them |
| Shift, tempo | the digits shown or hidden, and to the menu | the same | during a hold, cancels it |

Choosing an item is its digit pressed. Choosing an item that a hold confirms opens its sheet and starts
its hold at once, held by the key that chose it. A knob turn never presses a digit that a hold confirms.
While a hold runs, any key down but the holding one, or a knob turned, cancels it and does nothing else. Rows the list scrolled away from are never chosen:
a click with the selected item out of view brings it back into view and does nothing else.

Shift or tempo (the project key too, once its number is known) shows each item's number key in place of
its icon: the digit the menu reads for that row, in the small bold face, centered in the icon's 12 × 12
place and in the icon's color; nothing else in the row moves. Another press hides them. They stay as set
on every screen until the boot menu is left; no setting keeps them. Rows with no digit of their own (an
OS file on Boot, the scheme picker's rows, text) keep their icon or none, and the tabs and soft keys are
not labeled. The keys do nothing before the first screen, when down as it opens (until let go), during a
long operation or a hold, and on the screens the menus draw themselves.

| Digits on Boot | Digits on System |
| --- | --- |
| <img src="../docs/ui/view-boot-digits.png" width="480" alt="Boot, the digits shown"> | <img src="../docs/ui/view-system-digits.png" width="480" alt="System, the digits shown"> |

## Navigation styles

Display's Navigation (S-15.223) picks how the menu is drawn and moved through. It is the first item of
Display, and the number key 1 there reaches it in every style, so no style can lock anybody out. It is kept with
the other settings and `Tabs` is the default. The menu, its items, their digits and the holds are the same
in all five; a style is only another view of them.

| Style | In short | Code |
| --- | --- | --- |
| Tabs | what the sections above describe | `view.c`, `view_draw.c` |
| Buttons | the menu's own numbered list, keys alone | `console.c` |
| Pages | a page of numbered rows on each of M1 to M4, number keys act | `view_pages.c` |
| One knob | the sections down the left, any knob turns and clicks | `view_knob.c` |
| Unfold | a knob each for the tabs, the rows and the values; submenus open in the list | `view_unfold.c` |

In Tabs, Pages and One knob the item opens a list of the five, the one in force marked `In use`. In Unfold it is a
value that a click takes. In Buttons a press steps to the next. The menu stays on Display after a change, and a
key still down from it does nothing until it is let go.

Pages, One knob and Unfold have no soft keys: the way back and a screen's other keys (`Restart`, `Other`)
are rows. A screen that cannot be left shows no way back. `Protected writes on` stays pinned at the top.
The color scheme applies in every style, Text size and Row spacing in Tabs, One knob and Unfold.

### Buttons

The menu draws every screen in [the console look](#the-console-look) and reads every key itself: the number keys, and
M1 to M4 and the knobs' clicks as 1 to 4. Knob turns do nothing. The look's colors are mapped to the scheme's:
the title bar and the badges take the accent, the text on them the ink. With Amber and Mono it is the console look unchanged.

| <img src="../docs/ui/view-buttons-boot.png" width="480" alt="Buttons: the main menu"> | <img src="../docs/ui/view-buttons-display.png" width="480" alt="Buttons: Display"> |
| --- | --- |
| Buttons: the main menu | Buttons: Display |
| <img src="../docs/ui/view-buttons-os-file.png" width="480" alt="Buttons: an OS file"> | <img src="../docs/ui/view-buttons-held.png" width="480" alt="Buttons: a factory reset, its key held"> |
| Buttons: an OS file | Buttons: a factory reset, its key held |
| <img src="../docs/ui/view-buttons-info.png" width="480" alt="Buttons: Device Info"> | <img src="../docs/ui/view-buttons-boot-glacier.png" width="480" alt="Buttons in Glacier"> |
| Buttons: Device Info | Buttons in Glacier |

### Pages

- **Rows** are in Spleen: a badge with the row's number, the label, the value at the right. A row a hold confirms has its
  badge and `Hold` in the danger color. Number *n* stands at the *n*th place on a page of items alone, so
  a missing one leaves a gap.
- **Number keys** choose. M1 to M4 open their page; below a page the lit tab names the screen, with a
  chevron, and its key goes back up to the page. Where 8 is a `Cancel`, that key alone acts and cancels. Any knob
  scrolls, and a click does nothing.
- **Boot** has numbers of its own: 1 Continue to OS, 2 Device info, 3 Developer menu (a gap with developer mode
  off), 4 to 6 the first OS files, and 7 the fourth when there are four, or `All OS files` when there are more. No other
  digit does anything there. Every other screen has the menu's digits.
- **A hold** fills its own row in the danger color from the left, its label `Release to cancel`, its value the seconds
  left; the bar says what is lost.

| <img src="../docs/ui/view-pages-boot.png" width="480" alt="Pages: Boot"> | <img src="../docs/ui/view-pages-display.png" width="480" alt="Pages: Display"> |
| --- | --- |
| Pages: Boot | Pages: Display |
| <img src="../docs/ui/view-pages-os-file.png" width="480" alt="Pages: an OS file"> | <img src="../docs/ui/view-pages-held.png" width="480" alt="Pages: a factory reset held"> |
| Pages: an OS file | Pages: a factory reset held |
| <img src="../docs/ui/view-pages-select.png" width="480" alt="Pages: the choice of what to install"> | <img src="../docs/ui/view-pages-boot-glacier.png" width="480" alt="Pages in Glacier"> |
| Pages: the choice of what to install | Pages in Glacier |

### One knob

- **Rail** (x 0–109, the panel color): the four sections and, at its foot, the running slot. Below a section's page
  its name has a chevron.
- **List** (from x 110): bold labels, the selected row a bar in the accent across the list. Below a page the screen's name is a dim
  heading over it.
- **Any knob** does everything: a turn moves the bar, a click chooses. `< Back` is the row before the first item; a
  screen opens on its first item. On a section's page `< Back` moves to the rail, where a turn changes the
  section and a click goes into it. Switches change with a click, never a turn.
- **M1 to M4** open a section from anywhere, as in Pages. The number keys are the menu's digits; shift or tempo shows them.
- **A hold** has the sheet of [Sheets](#sheets) over the list.

| <img src="../docs/ui/view-knob-boot.png" width="480" alt="One knob: Boot"> | <img src="../docs/ui/view-knob-sections.png" width="480" alt="One knob: choosing a section"> |
| --- | --- |
| One knob: Boot | One knob: choosing a section |
| <img src="../docs/ui/view-knob-display.png" width="480" alt="One knob: Display"> | <img src="../docs/ui/view-knob-held.png" width="480" alt="One knob: a factory reset held"> |
| One knob: Display | One knob: a factory reset held |
| <img src="../docs/ui/view-knob-info.png" width="480" alt="One knob: Device Info"> | <img src="../docs/ui/view-knob-boot-glacier.png" width="480" alt="One knob in Glacier"> |
| One knob: Device Info | One knob in Glacier |

### Unfold

- **Knob 1** turns the tabs, **knob 2** the rows, **knob 3 or 4** the value in the selected row. Any knob's click acts
  on the row.
- **Strip** (y 171–197, the panel color): what the selected row is for, and at the right what a click does. A row's help is at most 34
  characters (`tip` in the table of `view.c`).
- **Display, Power, Device info and the Developer menu** open in the list, under their own row (`+`, open
  `-`), one at a time. The number keys are then that screen's. Every other screen is drawn whole, with `< Back`.
- **Values** stand side by side in the row, three at a time when there are more than four. A switch changes as it is turned.
  Any other setting is saved once: by a click, when the row is left, when another key acts, or 700 ms after the last turn.
  Navigation is taken by a click alone. A turn never turns Protected writes on.
- **An OS file's row** has `Boot once`, `Install` and `Remove`. A click runs the one chosen; Install and
  Remove open their sheet over Boot and are held.

| <img src="../docs/ui/view-unfold-boot.png" width="480" alt="Unfold: Boot"> | <img src="../docs/ui/view-unfold-display.png" width="480" alt="Unfold: Display open in Settings"> |
| --- | --- |
| Unfold: Boot | Unfold: Display open in Settings |
| <img src="../docs/ui/view-unfold-file.png" width="480" alt="Unfold: an OS file's actions in its row"> | <img src="../docs/ui/view-unfold-file-held.png" width="480" alt="Unfold: its install held"> |
| Unfold: an OS file's actions in its row | Unfold: its install held |
| <img src="../docs/ui/view-unfold-info.png" width="480" alt="Unfold: Device info open"> | <img src="../docs/ui/view-unfold-scheme.png" width="480" alt="Unfold: the color scheme turned"> |
| Unfold: Device info open | Unfold: the color scheme turned |

## Color schemes

Display's Color scheme (Settings, Display) picks one of sixteen. With no saved setting it is Mono on the
OP-XY and Amber on the OP-1F. The constants are in `src/core/ui/gfx.c`.

Selecting Color scheme opens a list of the sixteen, the one in force marked `In use` and selected. Turning
a knob moves the selection and shows its scheme on the whole screen at once; Select (M4 or a knob's click)
keeps it and saves it with the other settings, Back (M1) leaves the scheme as it was and writes nothing.
The menu's 3 on Display steps to the next scheme in the table's order, round from Mint to Amber.

| Scheme | Background | Text | Accent | Danger | Done |
| --- | --- | --- | --- | --- | --- |
| Amber | `000000` | `E8E8E8` | `FFB020` | `FF5040` | `50D870` |
| Mono | `000000` | `F0F0F0` | `E8E8E8` | `BDBDBD` | `A5A5A5` |
| Paper | `E9E6DC` | `16150F` | `E2571C` | `C81E1E` | `1F8A4C` |
| Night | `0B1020` | `E6ECFF` | `6EE7C8` | `FF6B7D` | `6EE7C8` |
| Ember | `140C08` | `F4E8E0` | `FF7A1F` | `FF3366` | `8FD870` |
| Moss | `141A15` | `E4EDE5` | `8FD694` | `FF6B5E` | `D2E870` |
| Glacier | `0A1424` | `E6F2FF` | `8CD8FF` | `FF6F7A` | `7FE3B0` |
| Phosphor | `000000` | `66FF66` | `A8FFA8` | `FF5533` | `66FF66` |
| Grape | `1A1024` | `F0E8FA` | `C9A2FF` | `FF6B8A` | `7FE0A6` |
| Cobalt | `101722` | `FFFFFF` | `3D8BFF` | `FF5C5C` | `5CD6A0` |
| Copper | `1C130E` | `F5E9DE` | `DB8E50` | `FF4A6A` | `9FD68A` |
| Neon | `050308` | `F5F0FF` | `FF2BD6` | `FF5A2B` | `2BF0FF` |
| Slate | `2B3138` | `EEF2F5` | `5FB3A8` | `FF7A70` | `9BD88E` |
| Dune | `EFE3CC` | `3A2616` | `B84F2A` | `9E1240` | `2E7D4A` |
| Sakura | `FBF1F3` | `3A1730` | `BF3385` | `B71C1C` | `2F7D5B` |
| Mint | `E6F5EE` | `1F302A` | `0B7A72` | `C62828` | `2E7D32` |

Each scheme also has a panel (the selected item), a line, a dim and a faint gray, and the ink that reads
on its accent. A unit test (`tests/unit/test_ui_gfx.c`) holds every scheme, as RGB565 shows it, to text at
4.5:1 on the background and on the panel, dim text at 3:1, the ink on the accent at 3:1, and the danger
color at least 60 apart from the accent in RGB.

| | | | |
| --- | --- | --- | --- |
| <img src="../docs/ui/view-boot-ember.png" width="240" alt="Ember"> | <img src="../docs/ui/view-boot-moss.png" width="240" alt="Moss"> | <img src="../docs/ui/view-boot-glacier.png" width="240" alt="Glacier"> | <img src="../docs/ui/view-boot-phosphor.png" width="240" alt="Phosphor"> |
| Ember | Moss | Glacier | Phosphor |
| <img src="../docs/ui/view-boot-grape.png" width="240" alt="Grape"> | <img src="../docs/ui/view-boot-cobalt.png" width="240" alt="Cobalt"> | <img src="../docs/ui/view-boot-copper.png" width="240" alt="Copper"> | <img src="../docs/ui/view-boot-neon.png" width="240" alt="Neon"> |
| Grape | Cobalt | Copper | Neon |
| <img src="../docs/ui/view-boot-slate.png" width="240" alt="Slate"> | <img src="../docs/ui/view-boot-dune.png" width="240" alt="Dune"> | <img src="../docs/ui/view-boot-sakura.png" width="240" alt="Sakura"> | <img src="../docs/ui/view-boot-mint.png" width="240" alt="Mint"> |
| Slate | Dune | Sakura | Mint |


### Grayscale

Mono is gray: every pixel is drawn in the gray of its color's luma,
`Y = (77 R + 150 G + 29 B + 128) / 256` on the 8-bit components, the console look's screens too. Lines,
layout and keys do not change. The installer, which reads no saved setting, draws in the device's
default scheme, Mono on the OP-XY and Amber on the OP-1F; its display check's strip of colors, which tests
that the panel shows them, is in color on both.

## Type

The view draws in Inter 4.1 (`src/third_party/inter`, SIL Open Font License 1.1), anti-aliased, at the
text size Display's Text size sets: Large by default, Small or Normal. At Normal: Medium 16 px for
labels, Bold 16 px for a `head` line, Regular and Bold 14 px for headings, values, dim lines, the bars and
the sheets' lines, Bold 18 px for a sheet's question. Line boxes (height, baseline, capital height): 20,
16, 12 for 16 px; 18, 14, 11 for 14 px; 23, 18, 13 for 18 px.

| Size | Labels, bold, small, bold small, question | Item row | Text row | Heading | Item rows on a tab's page | Under a title |
| --- | --- | --- | --- | --- | --- | --- |
| Small | 15, 15, 13, 13, 17 px | 24 | 20 | 22 | 8 | 7 |
| Normal | 16, 16, 14, 14, 18 px | 26 | 21 | 23 | 7 | 6 |
| Large | 18, 18, 16, 16, 20 px | 29 | 24 | 25 | 6 | 5 |

The bars, the sheet's box and the columns stay where they are at every size, except that the columns of
Device Info and Battery move apart where their widest text needs it. A text row wider than the screen goes
on over up to three lines; an item's text wider than its place ends in `...`.

Display's Row spacing `Compact`, the default, sets an item row 3 px over the labels' line box, a text row 2 px under it
and a heading 3 px over its own (22, 17, 20 at Small; 23, 18, 21 at Normal; 26, 21, 23 at Large, the
rows of Normal), a value's chip 3 px inside its row: 8, 8 and 7 item rows on a tab's page, 8, 7 and 6
under a title.

Every other picture here shows the defaults, Large and Compact.

| <img src="../docs/ui/view-boot-small.png" width="480" alt="Boot at Small, Compact"> | <img src="../docs/ui/view-boot-normal.png" width="480" alt="Boot at Normal, Compact"> |
| --- | --- |
| Small, Compact | Normal, Compact |
| <img src="../docs/ui/view-boot-rows-normal.png" width="480" alt="Boot at Large, the Normal row spacing"> | <img src="../docs/ui/view-info-rows-normal.png" width="480" alt="Device Info at Large, the Normal row spacing"> |
| Large, the Normal row spacing | Device Info at Large, the Normal row spacing |

The line under the logo while the boot menu starts (`Loading boot menu...`, S-13c.025), and the test OS's and
the installer's stage lines there, are Medium 18 px, dim and centered, at y 140 to 157.

<img src="../docs/ui/loading.png" width="480" alt="Loading boot menu... under the logo">

`tools/ttf2gray.py` rasterized
the glyph files and `tools/gray2c.py` turns them into `src/core/display/font_inter.c`. The console look
keeps Spleen.

The row heights come from the faces' line boxes (`src/core/ui/view_draw.c`). Do not shrink text to fit:
reword, or split the screen. A sheet's line is at most 50 characters, which fits on one line.

## Icons

Twelve by twelve pixels, one bit each, drawn in the text's or the accent's color
(`src/core/ui/icons.c`): play (Continue to OS), file, list, install, sliders, chip, info, warning, lock,
sun, power, link, half (Color scheme), the two chevrons, check, cross and battery. An item that opens a
screen ends in the right chevron; a run's step shows a dot, a check, a dash or a cross.

## The console look

The menu's own drawing, kept for the Buttons style and in part for Pages. Its frame has a title bar (y 0–23) with the name in title case at x 8 and the four
squares, nine body rows of 56 columns (y 33 + 19 × row, from x 16), and a status bar (y 202–221) with the
status words and `waffle-boot v<version>`; it is drawn in Spleen 8 × 16 alone. A key digit is a key
badge: an amber cell of 16 × 16, its corners left out, the digit in bold black.

### Line styles

The menu writes every screen as console lines, which the view reads and the console look draws.
`tests/vectors/s15/ui/` writes a line as `style:text`; a line with no style is `text`. In the text, a tab
(`\t`) separates the parts of a line, and a backquote (`` ` ``) starts and ends an amber span in a `keys`
line, an item's hint and a step's label.

| Style | Text | In the view | In the console look |
| --- | --- | --- | --- |
| `text`, `dim`, `head` | anything | a text row, a dim row, a heading | white, gray, amber |
| `keys` | a sentence naming keys | its keys become soft keys; the rest a dim row | gray, the spans amber, a digit a key badge |
| `item` | `D Label` or `D Label\tHint` | an item: its icon, label and value (a switch for `On` and `Off`) | the key badge, the label white, the hint gray at the right |
| `item-on` | as `item` | the value in the danger color | the hint red |
| `armed` | as `item` | the item's sheet, its bar filling | the whole row red |
| `back` | `8 Back to <Screen>` | M1's `Back` | the key badge, the label gray |
| `pick`, `pick-on`, `pick-off` | `D Label\tDetail\tNo` | a row of the selection, its state a chip | indented, the state left of the badge |
| `ok`, `warn`, `error` | a sentence | a check or a warning sign, the sentence in its color | a `+` or a `!`, the sentence in its color |
| `kv` | `Key\tValue` or `Key\tValue\tKey\tValue` | a key and its value | keys gray, values white |
| `step-run`, `step-ok`, `step-skip`, `step-fail` | `Label\tStatus` | a step: a dot and a bar, a check, a dash or a cross | `>`, `+`, `-` or `x`, the status in its color |

A tab means something only in the styles with parts; elsewhere it shows as `?`. The log gets the text with
the backquotes removed and each separating tab written as two spaces.

## Recovery

Recovery is drawn by the front (`src/front/display/draw.c`), from its own copies of the view's drawing and of
two of its faces: Inter Medium 18 px and Bold 16 px, the labels and the small bold of the size Large. It reads no
settings, so its colors are always the Amber scheme's. Unit tests hold its glyphs, rules, soft keys and sheet
equal to the view's, pixel for pixel (`tests/unit/test_front_draw.c`, `tests/unit/test_front_view.c`).

- **Heading.** The first row is `RECOVERY` (`RECOVERY: BOOT SLOT` on the slot menu) as a section's heading, in
  the danger color: that is what tells it from the boot menu. There is no title bar.
- **Slot rows** stand under it: the slot's name; the bootloader type (`WB`, `TE`, `??`) as a filled chip; for `WB`
  and a known `TE` build the version; then the state chips, outlined in the color of their meaning (`checked`
  green, `check failed` red, `tried`, `running` and `being written` amber, `boot slot` in the text color). A chip's corners are
  square but for the corner pixel, never a pill.
- **Text rows** are sentences and end with a full stop. Rows that name an action, labels and headings do not.
  A slot is `Slot 1` or `Slot 2`, with a capital, everywhere.
- **Last row** over the bar, small and dim: what the keys do at the left, `USB` and the versions at the right.
- **Bar.** The view's soft keys: four cells over M1 to M4. A label is in the text color, and red only for an action
  whose warning is a red one.
- **Hold.** The view's sheet, outlined in the danger color: the question, what happens, the warning, the bar and
  `Keep holding to confirm.` It opens at the key's press and closes at its release, so an action's warning also
  stands on its row of the slot menu, before the hold.
- **Progress** is the row of a run's step: what is being done, a bar that moves by the pixel, and the percentage.
- **Under the logo**, `Loading recovery menu...` in the labels' face, dim, until recovery's first frame.

## Writing

- **Spelling.** US English: `Color`, `gray`.
- **Capitals.** Screen names are title case (`Content Packs`). Everything else is sentence case: the
  first word and proper names only (`Remove content packs`, `Factory reset`). Abbreviations stay in
  capitals (DSP, BLE, USB, MTP, OS, TE, OP-XY); `waffle-boot` is always written so.
- **Key names** in a `keys` line are set in backquotes: `` `6` Restart   `8` Cancel ``. The view shows them
  as soft keys and leaves the digits out.
- **Length.** A console line is at most 56 characters; an item's label and hint together at most 51.
  Shorter is better: say one thing per line.
- **Punctuation.** Items, hints and headings carry no full stop; sentences and a sheet's line do. `!` only in
  `Done!`.
- **Values** (versions, serials, pack names) are shown as they are, never re-cased.

## Menus and keys

These rules are fixed: only the maintainer changes them. A new item, screen or setting that follows
them and their exclusions needs no sign-off.

### Rules

- Every item has the digit that chooses it (S-15.011), in digit order; gaps are fine, and a digit keeps
  its meaning wherever it is shown. One exception: Boot in the Pages style has its own numbers, 1 to 7
  ([Pages](#pages)). The number keys choose items as before; the view shows the digits
  in place of the icons while shift or tempo has turned them on.
- Digit 8 leaves a screen: every screen below a tab's page that a key leaves is left with 8, as
  `8 Back to <the screen it returns to>`, or `8 Cancel` where it declines what the screen asks; in the
  view it is M1's `Back` or `Cancel`. No screen is left with "any key". A screen with something under
  way goes back only once nothing is (the upgrade screen, S-15.103).
- Whatever removes, erases, formats or overwrites, and turning Protected writes on, is confirmed by one
  rule: a key held for 5 s. In the view that key is the one that chose the item, M4 (Select) or a knob's
  click: its press opens the item's sheet and starts the hold at once. With the number keys it is the
  item's own digit. Held the whole 5 s, the action runs once, and the key's release does nothing more.
  Released earlier, M1 pressed, any other key down or a knob turned, only cancels and draws the screen
  as it was. A key already down when the screen or the item came up starts no hold until it has been
  let go and pressed again.
- A knob's turn never starts or confirms a hold. The white knob confirms nothing in the number keys'
  menus; in the view its click is a select control like the others.
- A factory reset is always confirmed, from every menu that offers it.
- Keys pressed before the boot menu's first screen, while `Loading boot menu...` shows among them, do
  nothing, and a key still down when it opens acts only after it has been let go and pressed again
  (S-15.013). Knob turns made before the first screen do nothing.
- The result of a removal or a reset is a view of its own, left with 8 alone.
- A setting shows its state as the item's value (`Off`, or `On`, in the danger color where it needs
  care).
- Keys that are not items are named in a `keys` line on the screen that reads them; the view shows them
  as soft keys.

### Exclusions

- The main screen holds no destructive item and no setting.
- No setting sits on a digit the white knob also gives.
- 8 is never an item.
- Developer mode is set only by its item on Settings.
- Protected writes is set only on Settings, and never from a host.
- A host never starts a factory reset.

## Current layout

A description of the screens as they are now, free to change within the rules above. The digits are the
number keys; the view shows them on request (shift or tempo).

| Screen | Items |
| --- | --- |
| Main Menu (Boot) | 1 Install firmware (the Install tab), 2 Settings (the Settings tab), 3 Developer menu (while developer mode is on), 4 and the help key Device Info, 5 System (the System tab), 6 OS files (no item where the board lists none, as in the test OS; the view lists the files themselves in its last section), 7 Continue to OS; the failed-start notice above 7 when this boot's start failed |
| OS Files | 1 to 7 the OS files of `/os`, each with its size, in name order (a header says when there are more; a name over 127 characters is only counted), 8 Back to Main Menu; an empty or unreadable folder says so |
| OS File | 1 Boot once (selected when the screen opens), 2 Install (hold to select), 3 Remove (hold to select), 8 Back to OS Files (Back to Main Menu when opened from the main screen's section); Install is the OS write, and 8 on its result goes back the same way; a removal's result is a view left with 8 alone |
| Device Info | 1 More (Device Info 2), 2 Battery, 8 Back to Main Menu; above them the failed start's `OS start` row, or else the unknown device's line |
| Battery | 8 Back to Device Info alone; its rows are values, read again each second while it shows and drawn in place (not logged); without the fuel gauge's reads (the OP-1F) no capacity rows |
| Settings | 1 Developer mode, 2 Protected writes, 3 Display, 4 Power (with power-settings, once the PSoC has answered its read this start; not opened by the white knob), 5 MTP target (with mtp-two-items), 6 Start in boot menu, 7 Host link (`On, no hold` in the danger color while Developer's 4 is on; `On, trusted` while a trusted session is live) |
| Power | 1 Confirm power-on every boot, 2 Auto power-off (`Off`, `15 min`, `30 min`, `1 hour`, one step per press), 8 Back to Settings; saved with Settings' items |
| Display | 1 Navigation (`Tabs`, `Buttons`, `Pages`, `One knob`, `Unfold`, the next at each press; in the view it opens the list of the five), 3 Color scheme (one of the sixteen, the next at each press; in the view it opens the scheme picker), 5 Row spacing (`Normal` or `Compact`, switched at each press), 6 Boot logo (its state as the value: `Built-in`, `Custom`, `No room`, `Unavailable`; the last two open nothing; no item without the logo's store, as in the test OS), 7 Text size (`Small`, `Normal`, `Large`, the next at each press, round from Large to Small), 8 Back to Settings; the scheme, the row spacing and the text size are saved with Settings' items |
| Protected Writes | 2 Turn on (hold to select), 8 Back to Settings; off again after every restart; while it is on, Settings' 2 turns it off at once |
| System | 1 Key test, 2 Reset volume calibration (hold to select; its result a view left with 8 alone), 3 Remove content packs (when there are packs), 4 Save installed OS (when the drive can be read; its result a view left with 8 alone), 5 Format drive, 7 Factory reset (6 is no item); the format is shown on every unit, whatever developer mode is |
| Boot Logo | 5 Remove (hold to select, while one is stored), 8 Back to Display; the disk offered, a picture dropped and ejected opens its view: 1 Save (hold to select) saves it, 8 cancels; the result is a view left with 8 alone |
| Developer | 2 MTP file transfer (one item, its interface the MTP target's; 8 turns MTP off), 3 Start /os.ldr once (does not write), 4 Host link without hold (this start alone, the unit's key alone), 5 Write /os.ldr to boot partition (hold to select), 6 Restart, 7 Trusted key (`Set` or `None`); it offers no reset |
| Trusted Key | No key: 8 Back to Developer. A key set: 5 Forget key (hold to select; its result a view left with 8 alone), 8 Back to Developer. A key offered by a computer: 1 Trust (hold to select), 8 Cancel, no timeout; the unit's own keys alone |
| Host Link | 1 Allow (hold to select), 8 Cancel; 60 s with no key cancels, counted again from each key pressed or let go; the unit's own keys alone |
| Backplane Link, Backplane Reset | A computer's PSoC request. With a PSoC that has not greeted: 8 Cancel during its 15 s countdown, the unit's own key alone, no hold (the keys come from the PSoC); with one that has, the session's hold came first and there is no countdown. Then, for the link, a screen with no key while the computer has it |
| Key Test | Shift + 8 leaves it |
| Recovery's slot menu (its main screen's M4) | M1 Back; on M2, M3 and M4 in this order, each only where it applies: Try Slot N once, Make Slot N the boot slot, Keep Slot N, Put Slot N's record back, each confirmed by its own key held for 5 s; while a keep of Slot N is offered, the switch is not, so there are at most three; the sound key 8 goes back too |

## Behavior

- Start in boot menu is off by default. On, every start that would boot the OS opens the boot menu
  instead (S-15.175), but the one start after Continue to the OS, after the developer menu's start of
  `/os.ldr` once, or after an OS file's Boot once. It is kept with the other settings in the running
  slot's settings sector in the SPI flash; when it cannot be saved, Settings says so and the item shows
  what the next start will read.
- Continue to the OS restarts the unit, and that one start boots the OS even with Start in boot menu on
  (S-15.190). The main screen's 7, the 6 Restart offered after an install that completed, after a
  canceled selection and after an OS write that succeeded, and a host's request (`continue-os`,
  S-10c.076) start it; elsewhere on the developer menu 6 is the plain restart, which repeats this boot's
  reason. It opens no screen of its own: a line under the screen it was chosen on says that the unit is
  restarting to start the OS, and from then no key acts.
- Start `/os.ldr` once restarts the unit, and that one start boots the OS from the drive's `/os.ldr` even
  with Start in boot menu on (S-15.194, S-04.014); it writes nothing to the eMMC. Like Continue to the OS
  it opens no screen of its own.
- An OS file's Boot once is Start `/os.ldr` once for that file (S-15.204): the restart names the file's
  place in the list (S-04.072), the next start lists `/os` again and loads the file at that place
  (S-05.044), and DSP2 finds its copy among the files of `/os` by its length and CRC (S-09.083).
- The OS write has its own screen: its steps and their progress, and on a failure the reason and what the
  eMMC was left with. 8 goes back to where it began; after a success 6 restarts into the OS.
- The upgrade screen's disk form has a back line, and no key there sets Protected writes or starts a
  scan: a scan starts only when the host releases the disk. A host install after reason 40, whose screen
  has no way back, runs with Protected writes off.
- Developer mode is off by default. It shows the developer menu and adds the USB serial port.
- Color scheme is Mono by default on the OP-XY and Amber on the OP-1F. The look follows the settings at
  once when they change.
- The settings are kept per slot in the SPI flash, each at its default when the slot's settings sector
  holds no valid record for the image it runs (S-15.172).
- The main screen shows the failed-start notice only when this boot's start of the OS failed (S-15.163):
  `The OS could not be started.` and a `   Reason: …` line; for an image stored encrypted that could not be opened the
  OS-reinstall line is its reason (S-15.161). Device Info then gives the failed step on its `OS start`
  row.
- The view's motion is off while a long operation holds the keys, a scan or an install runs, or a
  computer's request holds the host link: each move is then drawn at once in its last place.

## The key test

One box per key on a grid of the device's front (17 columns, 6 rows, the four knob clicks 2 × 2), with
faint outlines where the speaker, the volume knob and the display are. The display says how many keys are
confirmed and the number of the last one pressed. On the OP-1F M1 to M4, the number keys and the knobs are
in their places; where its other keys are is not recorded, so they stand below in number order. A box is dark gray (`4A49`
outline, `1082` inside) until its key is confirmed, amber while the key is held (`FE06` outline, `ED04`
inside), and light gray once confirmed (`EF5D` outline, `BDD7` inside), each mapped to the color scheme.
Tabs, One knob and Unfold draw it under the view's heading; Buttons and Pages keep the console look.

| <img src="../docs/ui/view-keytest.png" width="480" alt="Key test in Tabs"> | <img src="../docs/ui/view-keytest-op1f.png" width="480" alt="Key test on the OP-1F"> |
| --- | --- |
| Key test | Key test on the OP-1F |

## The hand-over frame

The one frame shown while the OS loads, until the OS draws its own (S-15.132). It has no title bar, rule
or status words. Sixteen 14 × 14 step squares stand in four groups of four across the middle (x 59–420,
y 104–117): the first of each group white, the others a two-pixel faint outline. It carries no text: the
name and version show only in the boot menu's and the recovery menu's bars.

<img src="../docs/ui/handover.png" width="480" alt="Hand-over frame">

A boot logo stored on the unit ([Boot Logo](Boot-Logo)) takes the frame's place, as the front drew it at
that start: the picture centered on its background, nothing over it. Its view on the unit, before a save,
is the same picture with the soft keys and the sizes over its foot in Tabs, and in the other styles with one
line over its last rows: the sizes and the keys, or the hold's time left.

A build can show its own picture instead: `make image LOGO=<file>.png`, with a PNG of exactly 480 × 222
pixels, shown alone with nothing drawn over it. Translucent pixels blend onto black. The picture is
stored as runs of one color, so flat areas cost little, while gradients, photos and dithering may not fit
(`tools/png2logo.py` refuses one over 160 KiB).

## The screens

Rendered by `tools/ui-shots.sh` from `tools/ui_shots.c`, at twice the panel's size. `tour.gif` shows a
few of them in turn, for the README: the boot menu's in Mono, recovery's in its own colors. They show the
tree's version, and each PNG carries it: after `make bump-version`, redraw them, or `make check` fails
(`tools/ui_shots.py --check`).

### The boot menu

| | |
| --- | --- |
| <img src="../docs/ui/view-boot.png" width="480" alt="Boot"> | <img src="../docs/ui/view-install.png" width="480" alt="Install"> |
| Boot, the main screen (M1) | Install (M2) |
| <img src="../docs/ui/view-settings.png" width="480" alt="Settings"> | <img src="../docs/ui/view-system.png" width="480" alt="System"> |
| Settings (M3) | System (M4) |
| <img src="../docs/ui/view-display.png" width="480" alt="Display"> | <img src="../docs/ui/view-display-picker.png" width="480" alt="The scheme picker, Glacier shown"> |
| Display, from Settings: Navigation, Color scheme, the row spacing, the boot logo and the text size | the scheme picker: Glacier selected and shown, not yet kept |
| <img src="../docs/ui/view-settings-mono.png" width="480" alt="Settings in Mono"> | <img src="../docs/ui/view-settings-paper.png" width="480" alt="Settings in Paper"> |
| Mono, the OP-XY's default | Paper |
| <img src="../docs/ui/view-settings-night.png" width="480" alt="Settings in Night"> | <img src="../docs/ui/view-os-files-none.png" width="480" alt="Boot with no OS files"> |
| Night | Boot with no OS file in `/os` |
| <img src="../docs/ui/view-power.png" width="480" alt="Power"> | <img src="../docs/ui/view-protected.png" width="480" alt="Protected writes on"> |
| Power: a dim line under an item is a row | protected writes on: the notice at the top |
| <img src="../docs/ui/view-result.png" width="480" alt="A factory reset's result"> | <img src="../docs/ui/view-format.png" width="480" alt="Format Drive"> |
| the factory reset's result, left with Back alone | Format Drive |
| <img src="../docs/ui/view-info.png" width="480" alt="Device Info"> | <img src="../docs/ui/view-developer.png" width="480" alt="Developer"> |
| Device Info, with the running slot | Developer |
| <img src="../docs/ui/view-battery.png" width="480" alt="Battery"> | |
| Battery, from Device Info's second item | |
| <img src="../docs/ui/view-os-files.png" width="480" alt="Boot's OS files"> | <img src="../docs/ui/view-os-file.png" width="480" alt="OS File"> |
| Boot scrolled to its OS files | an OS file, from its row |
| <img src="../docs/ui/view-upgrade-wait.png" width="480" alt="Waiting for a package"> | <img src="../docs/ui/view-upgrade-select.png" width="480" alt="The parts of a package"> |
| Install Firmware, waiting for a package | the parts of a package: a click sets the selected row to Yes |
| <img src="../docs/ui/view-upgrade-held.png" width="480" alt="Install selected held"> | <img src="../docs/ui/view-upgrade-run.png" width="480" alt="A run"> |
| Install selected, M4 held: its sheet | a run in progress |
| <img src="../docs/ui/view-upgrade-done.png" width="480" alt="Done"> | <img src="../docs/ui/view-upgrade-failed.png" width="480" alt="Failed"> |
| a run done | a run failed: no soft key, so no bar |
| <img src="../docs/ui/view-approve.png" width="480" alt="Host Link"> | <img src="../docs/ui/view-trusted-key.png" width="480" alt="Trusted Key"> |
| Host Link: a computer asks for the session | Trusted Key, a computer's offer |
| <img src="../docs/ui/view-starting.png" width="480" alt="Starting the OS"> | |
| restarting into the OS: no key acts | |

### The installer

| | |
| --- | --- |
| <img src="../docs/ui/installer-checks.png" width="480" alt="The checks"> | <img src="../docs/ui/installer-keys.png" width="480" alt="The key check"> |
| the checks under way | the key check |
| <img src="../docs/ui/installer-ready.png" width="480" alt="Every check passed"> | <img src="../docs/ui/installer-ready-held.png" width="480" alt="Write trial held"> |
| every check passed | the trial's write, M4 held |
| <img src="../docs/ui/installer-trial.png" width="480" alt="The trial written"> | <img src="../docs/ui/installer-return-held.png" width="480" alt="Old OS held"> |
| the trial written | the way back to the old OS, M1 held |
| <img src="../docs/ui/installer-done.png" width="480" alt="Installed"> | <img src="../docs/ui/installer-locked.png" width="480" alt="A check failed"> |
| installed | a check failed: no install is offered |
| <img src="../docs/ui/installer-keys-op1f.png" width="480" alt="The key check on an OP-1F"> | |
| the key check on an OP-1F, in Amber | |

### The console look

| | |
| --- | --- |
| <img src="../docs/ui/keytest.png" width="480" alt="Key Test"> | <img src="../docs/ui/logo-view.png" width="480" alt="A picture before its save, in Buttons"> |
| Key Test in Buttons and Pages, one key down, one tested | a picture dropped on the disk, in every style but Tabs |

### Recovery

| | |
| --- | --- |
| <img src="../docs/ui/recovery-loading.png" width="480" alt="Loading recovery menu..."> | <img src="../docs/ui/recovery.png" width="480" alt="Recovery"> |
| the line under the logo on the way into recovery | recovery, connected |
| <img src="../docs/ui/recovery-slots.png" width="480" alt="Recovery: slots"> | <img src="../docs/ui/recovery-confirm.png" width="480" alt="Recovery: a hold"> |
| the slot menu (M4, `Boot slot`) | a try, its key held for 3 of the 5 s |
| <img src="../docs/ui/recovery-keep.png" width="480" alt="Recovery: slots after a trial"> | <img src="../docs/ui/recovery-switch.png" width="480" alt="Recovery: a switch held"> |
| the slot menu after Slot 2's trial start came up: `Keep`, no `Set boot slot` | a switch to a slot that is not waffle-boot, its key held |
| <img src="../docs/ui/recovery-countdown.png" width="480" alt="The countdown"> | <img src="../docs/ui/recovery-receiving.png" width="480" alt="Receiving"> |
| the countdown before a write from a computer | an image for Slot 2 arriving |
| <img src="../docs/ui/recovery-writing.png" width="480" alt="Writing"> | <img src="../docs/ui/recovery-te.png" width="480" alt="A TE slot"> |
| Slot 2 being written | Slot 2 holds `TE v1000.0.20` |
| <img src="../docs/ui/recovery-unknown.png" width="480" alt="An unknown slot"> | |
| Slot 2 holds `??` | |

## Adding a screen

1. Give it a title-case name.
2. Write its lines in the styles above into the code (`src/core/ui/menu.c`), its items in digit order
   with `8 Back to …` last, and their test data (`tests/vectors/s15/ui/screens.json`).
3. Give each item an entry in the view's table (`src/core/ui/view.c`): its icon and its section, and for
   an item a hold confirms, the sheet's question and its line of at most 50 characters.
4. Render it with `tools/ui-shots.sh` and check it by eye in a dark and a light scheme; if it does not
   fit, split the screen or reword, never shrink the font.
