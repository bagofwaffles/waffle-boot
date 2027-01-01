Updating the OS from the boot menu: install a TE firmware package (content and OS) on a unit that runs
waffle-boot. To install waffle-boot itself, see [How to Install](How-to-Install).

## What can be installed

| Task | Status |
| --- | --- |
| Install a TE firmware package (content and OS) from the boot menu | Tested on one unit |
| Install waffle-boot | [How to Install](How-to-Install) |
| Replace waffle-boot in one slot with another waffle-boot build | [How to Recover](How-to-Recover#write-a-slot-from-a-computer) |
| Update the Bluetooth (BLE) chip, its bootloader, or the backplane (PSoC) | **Not tested on a unit.** Choose them on the list as any part; the backplane step is the same on the OP-1F |
| Return to the factory bootloader | **Not supported yet** |
| Build a package with your own OS image | Developers: [Building Custom OS Updates (.tfw)](Building-Custom-OS-Updates) |
| Write an OS image file directly | Developers: Boot menu → Developer menu → Write /os.ldr to boot partition ([Test OS](Test-OS#loading-it)) |

## Steps

You need a USB cable, a computer, and the firmware package file (its name contains `tfw`). For the BLE and
backplane parts charge the unit first: with a low battery those steps are refused, and the backplane's needs
USB power too, at least 500 mA, so keep the cable in.

1. Open the [Boot Menu](Boot-Menu), press **M2** (the **Install** tab) and click a knob on **Install firmware**.
2. A disk appears on the computer. Copy the package file to the disk's top folder.
3. Eject the disk. After a short wait the unit checks and unpacks the package, then lists its parts. If the
   package's signature does not match, a warning comes first ([Signatures](#signatures)).
4. Choose the parts to install: turn knob 1 to a part's row, and click the knob (or press **M4**,
   Select) to switch it between `No` and `Yes`. Every part starts at `No`. Then select **Install
   selected** at the top, and press and hold **M4** (Select) or the knob: its sheet opens, and the bar
   fills; keep holding for 5 s, until it is full. Letting go earlier cancels the hold; **Cancel** (M1),
   or 60 s with no key, cancels the install: nothing is installed. Then **Back** (M1) goes back to the boot menu and
   **Restart** restarts; you can also copy the package to the disk again.
5. Do not switch off while it runs. Steps show as `Installed`, `Not included` or `Skipped`.
6. At `Done!`, choose **Restart** to restart into the OS, or switch off and on.

<img src="../docs/ui/view-upgrade-wait.png" width="480" alt="Waiting for a package">

<img src="../docs/ui/view-upgrade-select.png" width="480" alt="The parts of a package, all at No">

<img src="../docs/ui/view-upgrade-held.png" width="480" alt="Install selected, M4 held: its sheet">

| Part | Number key |
| --- | --- |
| Main DSP (the OS) | 2 |
| Content | 3 |
| BLE | 4 |
| BLE bootloader | 5 |
| Backplane | 6 |
| Bootloader | 7 |

A part the package does not carry has no row; the others keep their number keys. A row shows the installed
version and the package's (`1.1.4 > 1.1.5`), or the package's alone. A dim row cannot be chosen, and says
why: `Protected writes off`, `Up to date` (the BLE, BLE bootloader or backplane version on the unit is the package's), or
`Not in this version` (a build that switches a step off). A part left at `No` shows `Skipped: not selected`
and is not touched. The unit asks again at every install; nothing is remembered. If the unit cannot read its
keys, it shows no list and installs every part it can but the bootloader, the BLE and backplane parts
included; a package whose signature does not match then installs nothing, since nobody can confirm it.

With **Protected writes** off (the default), the bootloader cannot be chosen: an install writes content and
the OS only, and never touches the bootloader or the first stage.

> **Warning.** With Protected writes on, choosing **Bootloader** writes the package's bootloader into a
> slot; the list says which slot. Any package offers it, whatever its signature. When that bootloader is
> not a waffle-boot build (its image has no valid waffle-boot descriptor), it replaces waffle-boot; for a
> package with a valid signature the list says `Replaces waffle-boot: back to stock` instead. A
> waffle-boot build there is an ordinary update. A package's first stage is never looked at or written.

## Signatures

waffle-boot checks a package's signature against the public key in the unit's one-time-programmable memory,
on every device, but never refuses a package for it: it installs what you choose from any package that
passes its format and integrity checks ([the reasons](Building-Custom-OS-Updates#refusal-reasons)). The
check has one of three results:

| Signature | What happens |
| --- | --- |
| Valid | The list says `Signed by TE`, and so does the run. A bootloader that is not a waffle-boot build is called a return to stock |
| Does not match (or the unit's key cannot be read) | A warning comes before the list: hold **Select** (M4) or a knob's click on **Install anyway** for 5 s to go on to it, or press **Cancel** (M1) to cancel (60 s with no key cancel too). Then every part installs as usual. An install a computer runs through an approved [host link](Developer-Host-Link) session has no warning: the computer is told instead |
| None (the package carries none, or a blank one) | No warning. Every part installs as usual |

The signature changes only these words and the warning: every part can be chosen from any package, the
bootloader too with Protected writes on.

## Several OS versions on the drive

An OS image (`.ldr`) copied into the folder `os` on the internal drive, with MTP or the host link, shows
under Boot's **OS files**. From there one can be tried for a single start (**Boot once**,
nothing written) or installed (**Install**, held 5 s): the install writes the inactive boot partition and
makes it active only once the copy checks out, so the OS that was there stays if it fails. The files
stay on the drive until removed (**Remove**, held 5 s). See [the boot menu](Boot-Menu#os-files).

## If it does not work

| Message | Meaning |
| --- | --- |
| `No valid package` | No file with `tfw` in its name in the disk's top folder, or the package was refused. The reason line says why ([the reasons](Building-Custom-OS-Updates#refusal-reasons)) |
| `Nothing installed.` after the list | The list, or the signature warning before it, was canceled or ran out of time. Copy the package to the disk again, press **Back** (M1) to go back, or choose **Restart** |
| `Signature does not match.` | The package's signature does not verify, or the unit's key cannot be read ([Signatures](#signatures)). Hold **Install anyway** to install its other parts anyway |
| `Upgrade failed.` or `Installation failed.` | A step failed; its row says which. Switch off and on, then install again |
| `battery low: charge first` | The BLE, BLE bootloader or backplane step was refused, with nothing sent to the chip. Charge the unit, then install again |
| `connect USB power first` | The backplane step was refused: no USB power, or less than 500 mA. Connect the unit to a computer or a charger, then install again |
| `The keys do not answer.` | The backplane update did not finish, and the keys and the power switch wait for it. Keep power connected and copy the package to the disk again: it installs without asking |
| `Last install did not finish.` | The unit stopped mid-install. Install the same package again |
| `Bootloader  Skipped: written, runs on restart` | The same package was installed again before a restart: its bootloader is already in the other slot and starts after the next restart |
| `OS needs reinstalling: install a TE firmware update` | The OS on the eMMC is stored encrypted, and waffle-boot could not open it: the unit's key does not read or is not this image's, or the image is damaged or of a form it does not know. An install of the OS writes it unencrypted |
