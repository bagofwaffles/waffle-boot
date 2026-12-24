What to do when a unit on waffle-boot will not start, and how to use the recovery menu.

The recovery menu chooses which bootloader slot the unit starts, and takes a new waffle-boot image into a
slot from a computer. It lives in the front, the small first part of every image, so it runs even when the
rest is damaged. Opening it changes nothing.

## Open the recovery menu (Power + M4)

1. Switch the unit off.
2. Hold **M4 (4 under the display)**, and no other key. Switch the unit on.
3. Keep holding until the screen headed **RECOVERY** in red shows (`Loading recovery menu...` under the logo comes
   first), then let go of every key. Nothing acts until all
   keys are up.

On an OP-1 Field, hold the recovery key the installer's key check asks for in place of M4. That key is
provisional there.

<img src="../docs/ui/recovery.png" width="480" alt="Recovery">

It also opens by itself:

| The screen says | Why |
| --- | --- |
| `This image failed its check.` | The rest of the running image is damaged |
| `3 starts in a row did not finish.` | Three starts in a row ended before the boot menu or the OS came up. Quickly switching off three times during start-up does it too |

The top two lines show each slot: which bootloader it holds (`WB` and the version for waffle-boot, `TE`
for a TE bootloader, with its version when it is a known build, or `??`), its state (`checked`,
`check failed`, `tried` or `tried, started`), and which one is `running` and which is the `boot slot`. The bar at the bottom names what **M1 to M4** do, each over its key; an empty cell does
nothing. **Sound key 8** is `Back` or `Cancel` wherever M1 is. Knobs and other keys do nothing.

To leave, switch off and on with no key held: the unit starts normally.

## The unit does not start

1. Connect USB power and wait a few minutes. Switch the unit off, then on, with no key held.
2. Still nothing? Switch off and on three more times. Three starts in a row that do not finish open the
   recovery menu by itself.
3. Find what you see below, and do what it says.

| What you see | What to do |
| --- | --- |
| Dark screen, on USB, switch off | The unit is only charging. Switch it on |
| The logo, then nothing, every time | Open the recovery menu and try the other slot ([below](#start-the-other-slot-once-and-keep-it)) |
| **RECOVERY** in red, `This image failed its check.` | The running slot's image is damaged. Try the other slot, or [write a slot from a computer](#write-a-slot-from-a-computer) |
| **RECOVERY** in red, `3 starts in a row did not finish.` | The slot starts but never comes up. Same as above. Switching off and on with no key gives it one more go |
| Boot menu: `The OS could not be started.` and a reason | Switch off and on once. If it stays, open Device info (on the Boot tab) for the failed step, and see [Getting Logs Off the Unit](Getting-Logs-Off-the-Unit) |
| Boot menu: `Can't start the OS: DSP2 is not answering` | The second processor stopped. Switch off and on |
| Boot menu: `OS needs reinstalling: install a TE firmware update` | The OS on the eMMC is stored in a form waffle-boot cannot load. See [Updating the OS](Updating-the-OS) |
| Boot menu: `Last install did not finish.` | Install the firmware again: [Updating the OS](Updating-the-OS) |
| Boot menu every time, no message | Settings → **Start in boot menu** may be on. Turn it off, then switch off and on. Check that no key is stuck |
| Recovery keys do nothing | Use a computer: [write a slot from a computer](#write-a-slot-from-a-computer). It can do everything the keys do |
| Recovery: `Keep the power on until a write has finished.` | Do not switch off. Write again from the computer until it ends well |

### When nothing appears at all

Some failures leave nothing on the unit that can start, so neither menu appears. Only an **external SPI
flash programmer**, connected to the flash chip, brings such a unit back:

- a power cut during an in-place write of the only checked slot;
- a boot slot whose front fails before it reads the keys (the screen stays dark, or shows only the
  logo, and Power + M4 does nothing);
- a damaged factory first stage.

If neither the boot menu nor the recovery menu ever appears, this is likely the case. Ask for help with the
output of `python3 tools/wbrecover.py info` if you can get it, a photo of the screen, and the steps that led
here ([Getting Logs Off the Unit](Getting-Logs-Off-the-Unit)).

## Start the other slot once and keep it

Start the other slot once (a trial). If it does not come up, the next start runs the old slot.

1. Open the recovery menu.
2. Press **M4** (`Boot slot`). Each action has a row that says what it does and what can go wrong.
3. Hold **M2** (`Try once`) for 5 s, until the bar is full. Letting go early, or pressing any other key, cancels.
4. The screen says `Done: Slot N starts once, as a trial.` Switch off and on, with no key held. A
   waffle-boot image shows its boot menu for a moment, then restarts: that start runs the old slot. Hold
   com at power-on to keep its boot menu open.
5. If slot N does not start, switch off and on again: the old slot starts.

To keep slot N after it started in its trial:

1. Open the recovery menu again.
2. Press **M4** (`Boot slot`).
3. Hold the key under `Keep` for 5 s: **M3**, or **M2** in the trial start itself.

Or hold M4 (4 under the display) during the trial start itself: the screen says
`Trial start of Slot N: to keep it, M4 then M2.`

### Other choices (`Boot slot`, M4, first)

| Bar | Row | What it does |
| --- | --- | --- |
| `Set boot slot` | `Make Slot N the boot slot` | Slot N starts from now on, with no trial. Not shown after a trial that came up: use `Keep` |
| `Put back` | `Put Slot N's record back` | Undoes a try that was not kept: Slot N reads `checked` again, nothing else changes |

Hold the action's own key for 5 s. **M1** goes back.

> **Warning.** Read the line under `Make Slot N the boot slot` before you hold its key. A red one, such as
> `Maybe no way back without a flash programmer.`, means the unit may never start again from that slot. Try it
> once first.

## Write a slot from a computer

A write goes into the slot the unit is not running from. The running slot is not touched, so the unit still
starts if the write is interrupted.

> **Note.** Don't write the file the running slot already holds: with the same build in both slots, every
> start takes about 2.7 s longer. A normal and a timing build of one version count as different.

### In a browser

You need Chrome or Edge on a computer, a USB cable, and a waffle-boot image, `waffle-boot.ldr`.

1. Open [the page](https://bagofwaffles.github.io/waffle-boot/) and choose **Upgrade / Recover**.
2. Open the recovery menu on the unit, and connect it with the USB cable.
3. Press **Connect to my OP-XY**, and pick **OP-XY Recovery** (**OP-1 Recovery** on an OP-1 Field). The page
   shows what the unit reports.
4. Choose the image. The page checks it before anything is sent.
5. Tick `Replace Slot N with this image`, and press **Write the image**.
6. The unit counts down 15 s. **M1** (`Cancel`) on the unit, or switching it off, stops the write in that
   time with nothing written.

   <img src="../docs/ui/recovery-countdown.png" width="480" alt="The countdown before a write">
7. The image arrives (`Receiving`), then is written (`Writing Slot N`) and read back (`Checking Slot N`), each
   with its bar. The slot reads `being written` meanwhile. Keep the power on.

   | | |
   | --- | --- |
   | <img src="../docs/ui/recovery-receiving.png" width="480" alt="Receiving 144 of 360 KiB for Slot 2"> | <img src="../docs/ui/recovery-writing.png" width="480" alt="Writing Slot 2, keep the power on, Slot 2 being written"> |
8. When the write is verified, press **Restart the unit**. If it does not come up, switch off and on: it
   starts the slot it ran before.

The **Advanced** tab, chosen under **Upgrade / Recover**, has every command of the host tool.

### With the host tool

You need macOS or Linux, Python 3 (no other packages), a USB cable, and a git clone of this repository: the
tool checks images against the repository's own files and history. For a write, use an image built from
that clone, `build/bf703/waffle-boot.ldr` ([Building and Testing](Building-and-Testing)).

1. Open the recovery menu, and connect USB. The screen says
   `Connected: the computer writes Slot N.`
2. From the repository's root, see what the unit reports and what each command would do:

       python3 tools/wbrecover.py info

3. Check the file, then write it:

       python3 tools/wbrecover.py check build/bf703/waffle-boot.ldr
       python3 tools/wbrecover.py write build/bf703/waffle-boot.ldr

4. Read what the tool says it will do, and type `yes`.
5. The unit shows what it is about to write and `Starts in 15 s`. **M1** (`Cancel`), switching off or
   unplugging USB in that time stops it with nothing written. Stopping the tool does not.
6. Wait for `Verified: Slot N holds this file`. Then restart, with no key held:

       python3 tools/wbrecover.py restart

Every command is in [Recovery Reference](Recovery-Reference#the-host-tool).

## If it does not work

- **The normal start happens instead of recovery.** M4 (4 under the display) must be the only key held. Try again.
- **`Slot N holds nothing that starts.`** Write an image to it first, from a computer.
- **`No write: running slot unknown.`** Recovery can neither write nor choose: the
  image in memory matches neither slot whole, or the flash could not be read. Restart and try again.
- **`no serial port named "OP-XY Recovery" found` (or `OP-1 Recovery`), or no such port on the page.** Is the recovery
  screen up, and USB connected? Try another cable or port; a cable may carry power only. With the tool, or
  more than one unit, give `--port PORT`.
- **`the selector is not settled`**, or the screen says `No write yet: restart once first.`
  Switch off and on with no key held, then open recovery again.
- **The screen says `Restart before another write.`** One write per visit: restart, then open recovery
  again.
- **`the port went away`, or the connection dropped.** Nothing was written mid-transfer. Reconnect and run
  the command again.
- **`Refused` or `Stopped`.** Nothing was written. The message says why.
- **`FAILED`.** Run `info`: it says what holds now and what to do. Keep the power on if the screen says so.
- **The unit does not start after a restart.** Switch it off and on with no key held. If it still does not
  start, open the recovery menu again: recovery is in every image.

The rules recovery keeps, every refusal and the protocol: [Recovery Reference](Recovery-Reference).
