The boot menu is waffle-boot's own set of screens, shown instead of starting the OS. (The code calls it
**held mode**.) For the red recovery screens, opened by Power + M4, see [How to Recover](How-to-Recover).

## Opening it

- **Hold com, or press and hold the white knob (knob 4), while you switch the unit on.** Keep holding until
  `Loading boot menu...` appears under the logo, then let go: the menu follows a few seconds later. Keys
  pressed while the line shows do nothing, and a key still held when the menu opens does nothing until let
  go and pressed again.
- **Settings → Start in boot menu: On.** Every start then opens the menu instead of the OS, but the one
  start after Continue to the OS, after the developer menu's Start /os.ldr once (does not write), or
  after an OS file's Boot once.
- **By itself**, when the OS cannot be started, when the last install did not finish, or when the OS
  restarts the unit into the bootloader for an update.

While `Loading boot menu...` shows, the bootloader mounts the file volume on the eMMC read only from the
OS's checkpoint, and checks every block against it; on any doubt it scans the volume instead, which takes
longer. It never writes a checkpoint. Device Info's More page (`Files` row) says which it did and why. The first write
of a session to the volume (Install firmware, MTP on, a host's file transfer, a factory reset, a content
pack's removal) scans first, under `Checking files...`. A format and a settings change need no scan.

## Keys

This is the menu as it comes. Display has four other ways to move through it ([Navigation](#navigation)).

Each screen is a list of rows with a bar at the bottom: on the four top pages the tabs, below them the
keys. A screen below the top pages has its name over its rows. The selected row is highlighted.

| Key | What it does |
| --- | --- |
| M1 to M4 | On the four top pages, the tabs: **Boot**, **Install**, **Settings**, **System**. Below them, the keys named in the bottom bar: M1 **Back** (or **Cancel**), M2 and M3 a screen's other keys (such as **Restart**), M4 **Select** |
| Knob click (any of the four) | Chooses the selected row |
| Knob 1, 3 or 4 turned | Moves the selection; where rows that are not choices run past it (Device Info's values, a long text), scrolls them a row at a time first |
| Knob 2 turned | Turns the selected On/Off switch on (clockwise) or off; in the color scheme list it moves the selection |

Whatever removes, erases, formats or overwrites, and turning Protected writes on, asks first: press and
hold the key you choose it with, **Select** (M4) or a knob's click. Its sheet opens with its question as
the key goes down, and the bar fills while you keep holding; the action runs once when it is full, after
5 s. Letting go earlier, **M1** (Cancel), any other key or a knob turned cancels, and nothing is done. On
the top pages, where M4 is the System tab, hold a knob's click. A key already held when the screen came up
starts nothing until you let go and press it again.

<img src="../docs/ui/view-system-sheet.png" width="480" alt="The factory reset's sheet as the click goes down">

The number keys (sound keys 1 to 8) work as before: a digit chooses its item
([the current layout](Screen-Style-Guide#current-layout) lists them), **8** goes back, and an item's own
digit held for 5 s confirms its hold. Press **shift** or the **tempo** (metronome) key to show each row's
digit in place of its icon, and press either again to hide them; they stay shown on every screen until
then or until you leave the boot menu. Rows without a digit of their own (the OS files on Boot, the
color schemes) keep their icons. The keys do nothing else here, and pressed during a hold they cancel it
as any key does.

<img src="../docs/ui/view-boot-digits.png" width="480" alt="Boot with the number keys' digits shown">

## Boot

The main screen, the first tab (M1 on a top page).

<img src="../docs/ui/view-boot.png" width="480" alt="Boot, the main screen">

| Item | What it does |
| --- | --- |
| Continue to OS | At the top, under `START`. Restarts the unit into the OS from the eMMC's boot partition, also with Start in boot menu on. Nothing is written. With DSP2 not answering, the restart is the one that restarts DSP2 too, after which Start in boot menu applies |
| OS files | The last section: the OS files kept on the internal drive, one row each ([below](#os-files)) |
| Device info | Serial numbers, versions, the second processor's state, and why the OS did not start. The help key opens it too. Its **More** opens a second page: the selected slot's start log, with the starts it holds, the unfinished ones at its end and the count it is erased at, read again each time the page opens, and the boot logo: built-in or custom, and the bytes this image leaves for one. Its **Battery** shows the battery's charge, voltage, current, power and temperature, whether it is charging, and the USB input limit; on the OP-XY also the fuel gauge's remaining, full and design capacity, the health (full against design) and an estimate of the time left or to full. It reads them again each second while it shows |
| Developer menu | Shown only while developer mode is on |

Device info shows the version (`Bootloader`), the running slot (`Running`) and whether the drive is shared
over USB. With Protected writes on, every screen says `Protected writes on` at the top, in red. Above the
items, the page says when the OS could not be started, and why.

## Install

The second tab (M2 on a top page).

<img src="../docs/ui/view-install.png" width="480" alt="Install">

| Item | What it does |
| --- | --- |
| Install firmware | Offers a USB disk for a firmware package ([Updating the OS](Updating-the-OS)). Once the package is checked, the unit lists its parts: choose a part's row to switch it between `No` and `Yes`, then hold **Select** (M4) or a knob's click on **Install selected** for 5 s; **Cancel** (M1) cancels, and after a cancel **Back** goes back. Hold **shift** while choosing it to also copy system information and logs to the disk ([Getting Logs Off the Unit](Getting-Logs-Off-the-Unit)) |

## OS files

<img src="../docs/ui/view-os-files.png" width="480" alt="Boot's OS files">

The Boot page's last section lists the files in the folder `os` on the internal drive whose names end in
`.ldr`, in name order, each with its size: the first seven (a line says how many there are in all). A file
whose name is over 127 characters is counted but cannot be listed. The
folder is read once the page shows (`Reading /os...` until then) and again each time the page comes back
from a screen below it. [System](#system)'s **Save installed OS** puts the OS on the eMMC there; copy other
files with MTP (the developer menu's MTP file transfer) or the host link, which need the folder made first. Choosing a file opens its screen, on **Boot once**, whose **Back**
returns to Boot:

<img src="../docs/ui/view-os-file.png" width="480" alt="OS File">

| Item | What it does |
| --- | --- |
| Boot once | Restarts the unit, and that one start loads the OS from this file instead of the eMMC's boot partition, also with Start in boot menu on. Nothing is written. Without a usable file, or with DSP2 not answering, it does not restart and says why; a file that fails at the start opens the boot menu with the reason |
| Install | A hold: **Select** or a knob's click held 5 s. Writes the file to the eMMC's inactive boot partition, the same steps as the developer menu's Write /os.ldr to boot partition: the partition is made active only after the copy checks out, so a failed install leaves the OS that was there. After a success, **Restart** restarts into the new OS and **Back** goes back to Boot |
| Remove | A hold: **Select** or a knob's click held 5 s. Deletes the file from the drive. The OS on the eMMC is not changed |

Boot once names the file by its place in the list. The unit reads the folder again before it restarts: when
the file is no longer at that place (a computer added, renamed or removed files), nothing starts, and the
screen says `/os changed; open the file again`. DSP2 finds its own copy by the file's length and CRC.

## Settings

The third tab (M3 on a top page).

<img src="../docs/ui/view-settings.png" width="480" alt="Settings">

| Item | What it does |
| --- | --- |
| Display | The color scheme and the boot logo ([below](#display)) |
| Power | Confirm power-on and Auto-off ([below](#power)), when the PSoC keeps them |
| Start in boot menu | Every start opens this menu |
| Developer mode | Off by default. On: shows the developer menu and adds a USB serial port |
| Protected writes | Lets installs write the bootloader slots (the list of parts offers the bootloader only while it is on), and lets a computer change the unit's serial and identity. Choosing it opens its screen, which says what it allows; there, **Turn on** with **Select** or a knob's click held 5 s turns it on. While it is on, choosing it turns it off. Lasts until the next restart. No install writes the first stage, with or without it |
| Host link | On by default. On: a computer or a page may use the [host link](Developer-Host-Link) once the unit approves it (**Allow**, held 5 s); its two PSoC requests, the backplane link and the backplane reset, need that hold too, also with Host link without hold on; when the PSoC has not answered in this start its keys cannot give one, and the unit warns and counts down 15 s instead (but in a trusted session), which switching it off stops. Off: it is answered only that the link is off, and nothing over USB changes the unit. Its value says `On, no hold` (red) while the developer menu's Host link without hold is on, and `On, trusted` (red) while a computer has a [trusted session](Developer-Host-Link#a-trusted-key) |
| MTP target | macOS or Windows: which MTP interface the developer menu offers |

### Where they are kept

These, the ones under Display and the two under Power, are kept in the SPI flash, in the settings sector of the slot the unit is running
([Flash Layout](Flash-Layout-and-Write-Safety#the-areas)), and belong to that slot's image: the other slot
has its own, and a new image starts on the defaults (Developer mode off, Color scheme Mono on the OP-XY and Amber on the OP-1F, MTP target macOS, Start in
boot menu off, Host link on, Confirm power-on and Auto-off off). A change is saved at once, and only by a key pressed on the unit. A key a computer sends
(a developer request) changes Developer mode, Color scheme, the MTP target or Host link until the next start and saves
nothing, and leaves Start in boot menu as it is. A later change on the unit saves that one setting, not
what the computer changed. Nothing is written to the internal drive: a format leaves
the settings, and a settings file on the drive (`bootloader.settings`) is not read or written.

When a change cannot be saved, the screen it was made on says why. Developer mode, Color scheme and the MTP target keep their new state
until the next start; Start in boot menu shows what the next start will read.

| Message | Meaning |
| --- | --- |
| `Not saved: flash write failed` | The write failed |
| `Not saved: slot can't keep settings` | The running slot's image is over `0x76000` bytes and fills the settings sector, or this start is a trial start, or the running slot is not known |
| `Not saved: set from the computer` | The key came from a computer |

### Display

<img src="../docs/ui/view-display.png" width="480" alt="Display"> <img src="../docs/ui/view-display-picker.png" width="480" alt="The color scheme list">

| Item | What it does |
| --- | --- |
| Navigation | How the menu looks and moves: `Tabs`, `Buttons`, `Pages`, `One knob` or `Unfold` ([below](#navigation)). Choosing it opens their list; the number key 1 on this screen changes it in every style. The default is Tabs. Kept with the settings above |
| Color scheme | One of sixteen: Amber, Mono, Paper, Night, Ember, Moss, Glacier, Phosphor, Grape, Cobalt, Copper, Neon, Slate, Dune, Sakura and Mint ([the colors](Screen-Style-Guide#color-schemes)); Mono draws every screen in gray. Choosing it opens their list, the one in force marked `In use`: turning a knob shows the selected one on the whole screen, **Select** keeps it, **Back** leaves the scheme as it was. The number key 3 steps to the next. The default is Mono on the OP-XY and Amber on the OP-1F; a saved setting wins. Kept with the settings above |
| Row spacing | `Normal` or `Compact`: Compact sets the rows as tight as the type allows, so more fit on a screen (at Large, the rows of Normal), at once. Each press switches; the number key 5 does the same. The default is Compact. Kept with the settings above |
| Boot logo | Your own picture at the start in place of the built-in logo ([Boot Logo](Boot-Logo)). Its state: `Built-in`, `Custom`, `No room` when this image leaves no room for one, `Unavailable` when this start may not save one (as for the settings) |
| Text size | `Small`, `Normal` or `Large`: the boot menu's type, at once ([the sizes](Screen-Style-Guide#type)). Each press steps to the next size, round from Large to Small; the number key 7 does the same. The default is Large. Kept with the settings above |

### Navigation

The same menu in five styles. Items, settings and holds are the same in each.

| Style | How it works |
| --- | --- |
| Tabs | The menu this page describes |
| Buttons | A plain numbered list, no knobs. Press the sound key of the row's number; M1 to M4 and the knobs' clicks are 1 to 4 |
| Pages | M1 to M4 open the four pages, and the number keys choose a row. Below a page, the lit M key goes back. Boot has its own numbers: 1 Continue to OS, 2 Device info, 3 Developer menu, 4 to 7 the OS files. Knobs scroll a long screen |
| One knob | Any one knob does everything: turn to move the bar, click to choose. **< Back** at the top of a section's page leads to the sections at the left; turn to one and click |
| Unfold | Knob 1 turns the tabs, knob 2 the rows, knob 3 or 4 changes the value in the row, a click acts on it. Display, Power, Device info and the Developer menu open inside the list. A line under the list says what the row is for |

In every style a hold is the same: keep down the key or knob that chose the item for 5 s, and let go to cancel.
In Unfold a value is saved shortly after the last turn, and a new navigation style only by a click.

| <img src="../docs/ui/view-buttons-boot.png" width="480" alt="Buttons"> | <img src="../docs/ui/view-pages-boot.png" width="480" alt="Pages"> |
| --- | --- |
| Buttons | Pages |
| <img src="../docs/ui/view-knob-boot.png" width="480" alt="One knob"> | <img src="../docs/ui/view-unfold-boot.png" width="480" alt="Unfold"> |
| One knob | Unfold |

### Power

<img src="../docs/ui/view-power.png" width="480" alt="Power">

| Item | What it does |
| --- | --- |
| Confirm power-on every boot | Off by default. On (red): after the power switch, the unit starts only once piano key E5 is pressed, so a bump of the switch in a bag starts nothing. Hold the recovery menu's keys (Power + M4) only after E5 is let go. Whatever this setting is, holding E5 when turning off enables power-on confirm one time: the next switch-on, and only that one, waits for E5 |
| Auto power-off | Off, 15 min, 30 min or 1 hour, one step each time it is chosen. With a time set, the unit turns itself off after that long with no key pressed and no knob turned, in the boot menu and in the OS alike |

Both are kept with the settings above and by the PSoC, which acts on them. At each start the unit reads the
PSoC's copy and sets it again where it differs, and a change is sent at once. The item shows only once the
PSoC has answered that read: a PSoC whose firmware does not keep them gets no item. While a long job runs
(an install, a write, a format, an erase, an MTP session, a computer's file upload) Auto-off waits; an upload
with nothing sent for a minute no longer counts. A key a computer sends changes them for this start only.

## System

The fourth tab (M4 on a top page).

<img src="../docs/ui/view-system.png" width="480" alt="System">

| Item | What it does |
| --- | --- |
| Key test | Press every key and knob: each lights its box, and the picture's display counts them and gives the number of the last one pressed. **Shift + 8** leaves it |
| Reset volume calibration | A hold: **Select** or a knob's click held 5 s. Resets the volume knob's calibration, then says `Volume calibration reset.`; **Back** returns to System |
| Remove content packs | Shown when packs are installed. Hold **Select** or a knob's click on a pack for 5 s to remove it |
| Save installed OS | Saves the OS on the eMMC as a file in `/os`, where the Boot page lists it ([OS files](#os-files)). The OS is checked before it is saved and the file is read back after; the installed OS is not changed. The file is named after the version, `os-1.2.1.ldr`, with its CRC-32 added when another OS has that name. Saving the same OS again writes nothing. Not shown while the drive cannot be read |
| Format drive | Erases the whole internal drive, projects, sounds and packs with it, and the firmware has to be installed again after. On its screen, hold **Select** or a knob's click on **Format drive** for 5 s. After the format the unit opens **Install Firmware** |
| Factory reset | Removes user data ([below](#factory-reset)) |

### Factory reset

Removes your user data. A factory reset always asks for confirmation: its sheet, with the key held until the bar is full.

> **Warning.** This cannot be undone. Copy anything you want to keep first.

It removes:

- the folders `user`, `logs` and `content/dlc` (installed content packs) on the internal drive;
- the start of the OS's own FAT volume on the eMMC;
- the running slot's settings, which return to their defaults, and its trusted key;
- the running slot's boot logo, so the next start shows the built-in one.

It keeps the bootloader and the OS. It does not restart the
unit. To erase everything instead, use **Format drive**.

1. Charge the unit, or keep it on USB.
2. Open the boot menu: hold **com** or the white knob while you switch on.
3. Press **M4**: the **System** tab.
4. Turn knob 1 to select **Factory reset**.
5. Press and hold the knob. Its sheet opens, `Factory reset?`, and a bar fills; keep holding until it is
   full, 5 s; the reset starts then. Letting go earlier, **M1** (Cancel), pressing any other key or
   turning a knob cancels and nothing is removed.
6. Wait for `User data removed. Restart the OP-XY.`
7. Switch the unit off and on.

<img src="../docs/ui/view-system-held.png" width="480" alt="The factory reset's sheet, the knob held for half the time">

With the number keys, from Boot: **5** (sound key 5) opens System, and **7** (sound key 7) held for 5 s resets.

| Message | Meaning |
| --- | --- |
| `Not removed: drive unreadable` | The drive cannot be read. Nothing was removed. A format erases it |
| `Not removed: DSP2 not answering` | The second processor stopped. Switch off and on, then try again |
| `Some user data not removed` | Part of it stayed. Switch off and on, then try again |
| `Settings not cleared: flash write failed` | The settings stayed as they were. Try the reset again |

## Developer menu

<img src="../docs/ui/view-developer.png" width="480" alt="Developer">

| Item | What it does |
| --- | --- |
| MTP file transfer | Shares the internal drive with the computer, which can copy, delete, move and rename files and folders on it. **Back** turns it off |
| Start /os.ldr once (does not write) | Restarts the unit, and that one start loads the OS from the file `os.ldr` on the drive instead of the eMMC's boot partition, also with Start in boot menu on. Nothing is written to the eMMC; the start after it loads from the boot partition as before. Without a usable file, or with DSP2 not answering, it does not restart and says why; a file that fails at the start opens the boot menu with the reason |
| Host link without hold | Off at every start. On (shown in red, and on Settings' Host link row), a computer's host link session is allowed with no hold, for quick testing; an install and the backplane requests still ask for the hold. Only this item turns it; Developer mode off turns it off. See [Developer Host Link](Developer-Host-Link#host-link-without-hold) |
| Write /os.ldr to boot partition | A hold: **Select** or a knob's click held 5 s. Writes the file `os.ldr` from the drive to the eMMC's inactive boot partition. After a success, **Restart** restarts into the OS |
| Restart | Restarts the unit |
| Trusted key | `Set` or `None`. Opens the Trusted Key screen ([below](#trusted-key)) |

### Trusted key

<img src="../docs/ui/view-trusted-key.png" width="480" alt="Trusted Key, a computer's offer">

A key that a computer sends once and the unit saves lets that computer use the host link later with nobody at
the unit: no hold, and no countdown for a silent backplane ([Developer Host Link](Developer-Host-Link#a-trusted-key)).
The factory reset and Protected writes stay out of its reach.

| Screen shows | Keys |
| --- | --- |
| `No key. Send one from the computer now.` | **Back** to Developer |
| `Key set.` (and `Wrong key 5 times: refused until restart.` after five wrong answers) | **Forget key**, held 5 s: removes the key, then `Key forgotten.` and **Back** to Trusted Key; **Back** to Developer |
| `Trust this computer's key?`, the key in full, and `It replaces the key set now.` when one is set | **Trust**, held 5 s, saves it (`Key saved: this computer is trusted.`); **Cancel**. No timeout; leaving the screen cancels |

Only the unit's own keys act on this screen. Saving or forgetting a key ends a computer's trusted session.
The key is kept with the settings, a new image starts with none, and the factory reset removes it. A save
or forget that cannot be written shows `Not saved: flash write failed` or `Not saved: slot can't keep settings`.
