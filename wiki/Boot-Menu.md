The boot menu is waffle-boot's own set of screens, shown instead of starting the OS. (The code calls it
**held mode**.) For the red recovery screens, opened by Power + M4, see [How to Recover](How-to-Recover).

## Opening it

- **Hold com, or press and hold the white knob (knob 4), while you switch the unit on.** Keep holding until
  `Loading boot menu...` appears under the logo, then let go: the menu follows a few seconds later. Keys
  pressed while the line shows do nothing, and a key still held when the menu opens does nothing until let
  go and pressed again.
- **Settings → 6 Start in boot menu: On.** Every start then opens the menu instead of the OS, but the one
  start after Continue to the OS, after the developer menu's 3 Start /os.ldr once (does not write), or
  after an OS file's 2 Boot once.
- **By itself**, when the OS cannot be started, when the last install did not finish, or when the OS
  restarts the unit into the bootloader for an update.

While `Loading boot menu...` shows, the bootloader mounts the file volume on the eMMC read only from the
OS's checkpoint, and checks every block against it; on any doubt it scans the volume instead, which takes
longer. It never writes a checkpoint. Device Info 2's `Files` row says which it did and why. The first write
of a session to the volume (Install firmware, MTP on, a host's file transfer, a factory reset, a content
pack's removal) scans first, under `Checking files...`. A format and a settings change need no scan.

## Keys

Items are chosen by digit. Digits 1 to 4 are M1 to M4, the knob 1 to 4 clicks, or sound keys 1 to 4.
Digits 5 to 8 are sound keys 5 to 8 only. **8 goes back** on every screen below the main one.

Whatever erases asks first: press and hold the item's own key (`Hold to select` under the items says
so). Its row turns red, and a bar fills along the bottom row with the seconds left. Held for 5 s, it runs
once; letting go earlier, or any other key, cancels. A knob click never starts it.

## Main Menu

<img src="../docs/ui/main.png" width="480" alt="Main Menu">

| Item | What it does |
| --- | --- |
| 1 Install firmware | Offers a USB disk for a firmware package ([Updating the OS](Updating-the-OS)). Once the package is checked, the unit lists its parts: choose them with their digits and hold 1 (`Install selected (hold to select)`), or cancel with 8; after a cancel 8 goes back here. Hold **shift** while pressing 1 to also copy system information and logs to the disk ([Getting Logs Off the Unit](Getting-Logs-Off-the-Unit)) |
| 2 Settings | The settings below |
| 3 Developer menu | Shown only while developer mode is on |
| 4 Device info | Serial numbers, versions, the second processor's state, and why the OS did not start. The help key opens it too. Its `1 More` opens a second page: the selected slot's start log, with the starts it holds, the unfinished ones at its end and the count it is erased at, read again each time the page opens, and the boot logo: built-in or custom, and the bytes this image leaves for one. Its `2 Battery` shows the battery's charge, voltage, current, power and temperature, whether it is charging, and the USB input limit; on the OP-XY also the fuel gauge's remaining, full and design capacity, the health (full against design) and an estimate of the time left or to full. It reads them again each second while it shows |
| 5 System | Key test, volume calibration, content packs, format, factory reset |
| 6 OS files | The OS files kept on the internal drive, below |
| 7 Continue to OS | At the bottom, apart from the others. Restarts the unit into the OS from the eMMC's boot partition, also with Start in boot menu on. Nothing is written. With DSP2 not answering, the restart is the one that restarts DSP2 too, after which Start in boot menu applies |

The status bar shows the running slot (`SLOT1` or `SLOT2`) and `USB`, lit while a disk is offered. Under
the items, the screen says when the OS could not be started, and why.

## OS files

<img src="../docs/ui/os-files.png" width="480" alt="OS Files">

The files in the folder `os` on the internal drive whose names end in `.ldr`, in name order, each with its
size: digits 1 to 7 for the first seven (a header says how many more there are). Copy files there with MTP
(the developer menu's 2) or the host link; the folder is not made for you. A file's digit opens its screen:

<img src="../docs/ui/os-file.png" width="480" alt="OS File">

| Item | What it does |
| --- | --- |
| 1 Install | Hold 1. Writes the file to the eMMC's inactive boot partition, the same steps as the developer menu's 5 Write /os.ldr to boot partition: the partition is made active only after the copy checks out, so a failed install leaves the OS that was there. After a success, 6 restarts into the new OS and 8 goes back to the list |
| 2 Boot once | Restarts the unit, and that one start loads the OS from this file instead of the eMMC's boot partition, also with Start in boot menu on. Nothing is written. Without a usable file, or with DSP2 not answering, it does not restart and says why; a file that fails at the start opens the boot menu with the reason |
| 5 Remove | Hold 5. Deletes the file from the drive. The OS on the eMMC is not changed |
| 8 Back to OS Files | |

Boot once names the file by its place in the list, so add, rename or remove nothing in `os` between the
choice and the restart. DSP2 finds its own copy by the file's length and CRC.

## Settings

<img src="../docs/ui/settings.png" width="480" alt="Settings">

| Item | What it does |
| --- | --- |
| 1 Developer mode | Off by default. On: shows the developer menu and adds a USB serial port |
| 2 Protected writes | Lets installs write the bootloader slots (the list of parts offers the bootloader only while it is on), and lets a computer change the unit's serial and identity. 2 opens its screen, which says what it allows; hold 2 there (`Turn on (hold to select)`) to turn it on. While it is on, 2 turns it off. Lasts until the next restart. No install writes the first stage, with or without it |
| 3 Display | The color and the boot logo ([below](#display)) |
| 4 Power | Confirm power-on and Auto-off ([below](#power)), when the PSoC keeps them. M4 or sound key 4 opens it; the white knob does not |
| 5 MTP target | macOS or Windows: which MTP interface the developer menu offers |
| 6 Start in boot menu | Every start opens this menu |
| 7 Host link | On by default. On: a computer or a page may use the [host link](Developer-Host-Link) once the unit approves it (1 held on the screen it asks with); its two PSoC requests, the backplane link and the backplane reset, need no hold: the unit warns and counts down 15 s instead (but in a trusted session), and switching it off (or 8 on it) stops them. Off: it is answered only that the link is off, and nothing over USB changes the unit. Its hint says `On, no hold` (red) while Developer's 4 is on, and `On, trusted` (red) while a computer has a [trusted session](Developer-Host-Link#a-trusted-key) |

### Where they are kept

These five, and the two under Power, are kept in the SPI flash, in the settings sector of the slot the unit is running
([Flash Layout](Flash-Layout-and-Write-Safety#the-areas)), and belong to that slot's image: the other slot
has its own, and a new image starts on the defaults (Developer mode off, Color off on the OP-XY and on on the OP-1F, MTP target macOS, Start in
boot menu off, Host link on, Confirm power-on and Auto-off off). A change is saved at once, and only by a key pressed on the unit. A key a computer sends
(a developer request) changes Developer mode, Color, the MTP target or Host link until the next start and saves
nothing, and leaves Start in boot menu as it is. Nothing is written to the internal drive: a format leaves
the settings, and a settings file on the drive (`bootloader.settings`) is not read or written.

When a change cannot be saved, the screen it was made on says why. Developer mode, Color and the MTP target keep their new state
until the next start; Start in boot menu shows what the next start will read.

| Message | Meaning |
| --- | --- |
| `Not saved: flash write failed` | The write failed |
| `Not saved: slot can't keep settings` | The running slot's image is over `0x76000` bytes and fills the settings sector, or this start is a trial start, or the running slot is not known |
| `Not saved: set from the computer` | The key came from a computer |

### Display

<img src="../docs/ui/display.png" width="480" alt="Display">

| Item | What it does |
| --- | --- |
| 3 Color | Off draws every screen in gray. The default is off on the OP-XY and on on the OP-1F; a saved setting wins. Kept with the settings above |
| 6 Boot logo | Your own picture at the start in place of the built-in logo ([Boot Logo](Boot-Logo)). Its state: `Built-in`, `Custom`, `No room` when this image leaves no room for one, `Unavailable` when this start may not save one (as for the settings) |

### Power

<img src="../docs/ui/power.png" width="480" alt="Power">

| Item | What it does |
| --- | --- |
| 1 Confirm power-on every boot | Off by default. On (red): after the power switch, the unit starts only once piano key E5 is pressed, so a bump of the switch in a bag starts nothing. Hold the recovery menu's keys (Power + M4) only after E5 is let go. Whatever this setting is, holding E5 when turning off enables power-on confirm one time: the next switch-on, and only that one, waits for E5 |
| 2 Auto power-off | Off, 15 min, 30 min or 1 hour, one step per press. With a time set, the unit turns itself off after that long with no key pressed and no knob turned, in the boot menu and in the OS alike |
| 8 Back to Settings | |

Both are kept with the settings above and by the PSoC, which acts on them. At each start the unit reads the
PSoC's copy and sets it again where it differs, and a change is sent at once. The item shows only once the
PSoC has answered that read: a PSoC whose firmware does not keep them gets no item. While a long job runs
(an install, a write, a format, an erase, an MTP session, a computer's file upload) Auto-off waits. A key a
computer sends changes them for this start only.

## System

<img src="../docs/ui/system-armed.png" width="480" alt="System, factory reset held">

| Item | What it does |
| --- | --- |
| 1 Key test | Press every key and knob. **Shift + 8** leaves it |
| 2 Reset volume calibration | Resets the volume knob's calibration, then returns to the main menu |
| 3 Remove content packs | Shown when packs are installed. Hold a pack's digit to remove it |
| 5 Format drive | Erases the whole internal drive. Hold M1 or sound key 1 on its screen. After the format the unit opens **Install Firmware** |
| 7 Factory reset | Removes user data ([below](#factory-reset)) |

### Factory reset

Removes your user data. A factory reset always asks for confirmation: its key held until the bar is full.

> **Warning.** This cannot be undone. Copy anything you want to keep first.

It removes:

- the folders `user`, `logs` and `content/dlc` (installed content packs) on the internal drive;
- the start of the OS's own FAT volume on the eMMC;
- the running slot's settings, which return to their defaults, and its trusted key;
- the running slot's boot logo, so the next start shows the built-in one.

It keeps the bootloader and the OS. It does not restart the
unit. To erase everything instead, use **5 Format drive**.

1. Charge the unit, or keep it on USB.
2. Open the boot menu: hold **com** or the white knob while you switch on.
3. Press **5** (sound key 5): **System**.
4. Press and hold **7** (sound key 7). The **Factory reset** row turns red, and a bar fills along the
   bottom row.
5. Keep holding until the bar is full; the reset starts then. Letting go earlier, or pressing any other key, cancels and
   nothing is removed.
6. Wait for `User data removed. Restart the OP-XY.`
7. Switch the unit off and on.

| Message | Meaning |
| --- | --- |
| `Not removed: drive unreadable` | The drive cannot be read. Nothing was removed. A format erases it |
| `Not removed: DSP2 not answering` | The second processor stopped. Switch off and on, then try again |
| `Some user data not removed` | Part of it stayed. Switch off and on, then try again |
| `Settings not cleared: flash write failed` | The settings stayed as they were. Try the reset again |

## Developer menu

| Item | What it does |
| --- | --- |
| 2 MTP file transfer | Shares the internal drive with the computer, which can copy, delete, move and rename files and folders on it. 8 turns it off |
| 3 Start /os.ldr once (does not write) | Restarts the unit, and that one start loads the OS from the file `os.ldr` on the drive instead of the eMMC's boot partition, also with Start in boot menu on. Nothing is written to the eMMC; the start after it loads from the boot partition as before. Without a usable file, or with DSP2 not answering, it does not restart and says why; a file that fails at the start opens the boot menu with the reason |
| 4 Host link without hold | Off at every start. On (shown in red, and on Settings' Host link row), a computer's host link session is allowed with no hold on 1, for quick testing; an install still asks for the hold. Only this key turns it; Developer mode off turns it off. See [Developer Host Link](Developer-Host-Link#host-link-without-hold) |
| 5 Write /os.ldr to boot partition | Writes the file `os.ldr` from the drive to the eMMC's inactive boot partition. After a success, 6 restarts into the OS |
| 6 Restart | Restarts the unit |
| 7 Trusted key | `Set` or `None`. Opens the Trusted Key screen ([below](#trusted-key)) |

### Trusted key

<img src="../docs/ui/trusted-key.png" width="480" alt="Trusted Key">

A key that a computer sends once and the unit saves lets that computer use the host link later with nobody at
the unit: no hold, and no countdown for the backplane requests ([Developer Host Link](Developer-Host-Link#a-trusted-key)).
The factory reset and Protected writes stay out of its reach.

| Screen shows | Keys |
| --- | --- |
| `No key. Send one from the computer now.` | 8 Back to Developer |
| `Key set.` (and `Wrong key 5 times: refused until restart.` after five wrong answers) | 5 Forget key (hold to select): removes the key, then `Key forgotten.` and `8 Back to Trusted Key`; 8 Back to Developer |
| `Trust this computer's key?`, the key in full, and `It replaces the key set now.` when one is set | 1 Trust (hold to select) saves it (`Key saved: this computer is trusted.`); 8 Cancel. No timeout; leaving the screen cancels |

Only the unit's own keys act on this screen. Saving or forgetting a key ends a computer's trusted session.
The key is kept with the settings, a new image starts with none, and the factory reset removes it. A save
or forget that cannot be written shows `Not saved: flash write failed` or `Not saved: slot can't keep settings`.
