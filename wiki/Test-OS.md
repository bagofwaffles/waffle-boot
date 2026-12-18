The test OS is waffle-boot's boot menu (held mode) built as an OS image, so a bootloader already on the
unit loads it in place of the OS (S-05). It runs waffle-boot's drivers, menus, bridge, USB and display on
both processors with nothing written to the SPI flash: it never hands over to an OS, and refuses flash
erase, flash program and OS writes. The installer ([Installer Reference](Installer-Reference)) is built on
it.

> **Warning.** This can leave a unit unable to start. Try nothing here on a unit you are not prepared to
> lose. Loading a test OS replaces the unit's OS; keep TE's firmware file at hand to write it back.

## Variants

| Build | Output in `build/bf703-testos/` | What it is |
| --- | --- | --- |
| `make test-os` | `waffle-test-smc.ldr`, `waffle-test-gpio.ldr` | The test OS, with the normal or a hand-driven panel driver (`TESTOS_PANEL=smc` or `gpio` builds one) |
| `make test-os-mon` | `waffle-test-mon.ldr` | The `smc` image with the USB monitor, for `tools/testos_mon.py` |
| `make installer` | `waffle-test-installer.ldr`, copied to `build/waffle-install.ldr` | The hardware checks, then this build's `waffle-boot.ldr` written to the unit ([How to Install](How-to-Install)); no monitor. One image for the OP-XY and the OP-1F, laid out like the OP-1F's OS ([Installer Reference](Installer-Reference#the-images-layout)) |
| `make installer-survey` | `waffle-test-installer-survey.ldr`, copied to `build/waffle-install-survey.ldr` | The installer that writes nothing to the SPI flash |

Every build fails unless the stream passes the boot-stream checks and `tools/testos_layout.py`, which caps
it at `0x800000` bytes, the most a unit loads. The test OS's code is in `src/testos/` and behind
`OPXY_TEST_OS` (`src/include/waffle/testos.h`); the normal image is untouched.

## Loading it

The bootloader on the unit must offer a write of `os.ldr` from its yaffs2 volume (the internal drive) to the
inactive boot partition, as waffle-boot's developer menu does (**Write /os.ldr to boot partition**;
S-15.092 to S-15.094; S-15.170 says how to reach it).

1. Turn MTP on in that menu (developer menu, MTP file transfer), quit any other MTP client, and copy the stream as
   `os.ldr` (needs libusb):

       python3 tools/mtpcp.py put build/bf703-testos/waffle-test-gpio.ldr
       python3 tools/mtpcp.py verify build/bf703-testos/waffle-test-gpio.ldr

   Go on only on status 0 and `identical`; on `FAILED`, stop.
2. Run the menu's OS write, then switch off and on. Judge it by what starts: the test OS's first log line
   names its variant.
3. The OS write removes the unit's OS from the other partition. To go back, write TE's firmware file the
   same way. The same holds after the installer.

## What it reports

- Log lines tagged `testos`, also written to `testos.txt` on the USB disk when it is first formatted.
- `flash.bin` beside it: a copy of the whole SPI flash, the unit's metadata included. Never share it.
- Register fields that differ from S-13a's values at OS entry.
- `te` and `frames on te` lines: the panel's TE period and four frame timings (15.05 ms expected;
  S-13c.018, HW-FRAME).

### The color trail

The panel changes color at each start-up milestone, so a unit that shows nothing else shows how far it got.
The monitor and the installer leave the trail out and paint only a fatal stop (magenta). Once the early logo
shows, they name each stage that starts in a gray line under it (`Starting: second processor`, `Starting: the
eMMC`, ...), until the first screen. A unit that stops before the logo, in the PSoC's start-up, keeps what was on the
panel.

## The USB monitor

`tools/testos_mon.py` (Python 3, standard library) drives `waffle-test-mon.ldr`; with no command it lists
them all.

| Command | What it does |
| --- | --- |
| `ping`, `report` | Is it there; `testos.txt` so far |
| `rd ADDR [WORDS]`, `wr ADDR VALUE` | The master's registers |
| `srd ADDR [WORDS]`, `swr ADDR VALUE` | The slave's, over the bridge |
| `init`, `echo [ARG]`, `pull [LEN]`, `req CMD ARG0 ARG1`, `send` | One raw bridge request; what the slave's last reply send saw |
| `table`, `emmc`, `beacon [US]` | The slave's bring-up table, its eMMC bring-up, its attention line |
| `load ADDR FILE`, `call ADDR [ARG]` | Upload a routine to `0x89F00000` and run it, `uint32_t f(uint32_t)` |
| `run ADDR [ARG] [MS]`, `last [clear]`, `stall [MS]` | Run under the watchdog (default 2000 ms), how the last one ended, a watchdog test |
| `sload ADDR FILE`, `srun ADDR [ARG] [MS]` | The same on the slave, a word at a time over the bridge; `srun` waits up to MS (default 2000) for the reply |
| `q11 WHICH [N] [--elf PATH] [--json FILE]` | S-13b's Q-11 measurements, `1a` to `1h` or `all`; needs `mon` on both processors |
| `encode OP HEX` | A frame's wire bytes |

The load region is `0x89F00000`-`0x8A000000` on both processors; a routine starts at an even address below
`0x89FFFF00`. On the slave it runs from the bridge server's loop at IVG15, no other level active, with the
caches as the test OS sets them: the instruction cache on (L1 instruction `0x11A0C000`-`0x11A0FFFF` is cache)
and the data cache on the upper halves of data blocks A and B. The test OS's slave takes no SEC interrupt and
uses no memory DMA (MDMA1, DMA18/19, is free), so a routine may mask interrupts for a while; one that changes
IMASK, an event vector or a DMA channel puts it back. The slave has no watchdog: a routine that does not return
there needs a power cycle.

> The monitor refuses the OTP and flash-controller writes, but an uploaded routine is not limited: run only
> code you have read. Do not reset the master by hand while the slave is up (S-04.032); restart through the
> PSoC's request (S-04.065).

## Timing a boot

    make installer test-os-mon BOOT_TIMING=1 BUILD=build/timing

Install the timing build with its installer, then write `waffle-test-mon.ldr` as the OS from waffle-boot's
developer menu. The bootloader stamps the cycle counter at each milestone
(`src/include/waffle/boot/timing.h`), at 400 MHz from INIT (earlier counts raw), in a record at `0x8FFFF800`.

- After a hand-over to the monitor's test OS, `testos_mon.py report` prints a `time` line per milestone,
  then the PSoC greeting, battery and charge waits, the OS copy's rate and the slave stream's pacing. The
  record is cleared once read.
- After a charge wait (on USB with the switch off), lines also show `since on`, from the
  `panel light sent` line.
- The slave stream's own steps sit among the milestones, numbered 30 to 34: `stream ready wait` and
  `stream ready` (S-09.003's wait), `stream opened`, `stream first header`, `stream last byte`.
- `stream split` (two lines) divides the stream's time from that wait to its end: the wait, the byte
  transfers, the ready line's windows (with `BOOT_LINK_FC`, the sends), the ready samples, the waits on a
  high line (or the sends' time beyond the wire), the chip select, and the rest, the loop's own.
  `stream blocks` counts blocks, fill or header-only blocks, sessions and bytes; `stream bytes` gives a
  transfer's average, shortest and longest, less a counter read, and the bytes' time on the wire alone
  (`stream sends` with `BOOT_LINK_FC`); `stream longest waits` lists the eight longest, each with the
  bytes sent before it and its block; `stream measuring` gives the counter reads the split adds and their
  cost.
- The start into the OS has its own milestones, numbered 35 to 43, from `hand-over begun` to
  `kernel call`. `os load split` and `os start split` give its spans: the pre-load's PMIC step, logo and report (marked when
  the early logo was kept and no hand-over frame sent) and drain,
  the copy's reads, its CRC, the return to the user area, the image check, the log's tidy, the release
  (the slave's own staging, CRC and check), the slave's server stop and OS start on PA6, the teardown,
  and the kernel's load to the test OS's entry. `os copy` adds the link's rung, ceiling and fall-backs, and how its sector data went: in quad I/O (sessions
  and bytes, and a drop to single I/O with its reason) or in single I/O, and a read again after a CRC failure;
  milestones 45 to 48 are the slave's own steps after its server stop, from short low pulses on its
  attention line that the master reads while it waits for PA6 (its teardown begun, its kernel call, the
  kernel's return and its jump), and `os start split` gives `slave os` in those parts; milestone 44, `copy link up`, ends the quad reply test and the link's raise before the copy, and `os load
  split` gives that span as `link up`, the quad reply test's own time in it;
  `power at start` the PSoC's power state and battery report, which tell a USB start from a battery one.
- In the boot menu, `testos_mon.py log` prints the same report. A trial start has no serial port.
- To time the start with the real OS, from the boot menu with developer mode on:
  `testos_mon.py dev-handover 0x10000`, then `testos_mon.py log 15`. It runs the whole start but
  stays in held mode after the slave's OS has started; PA6 is polled there, and the teardown and the
  kernel's load are not timed.

## The slave's ready line after a byte

Each byte of the slave's boot stream waits for PA6 low (S-13b.022), after a settle time
`BOOT_LINK_SETTLE_US` (default 2 µs, 0 for none; each µs costs about 0.4 s of a start). To measure PA6 over
a window after each byte:

    make installer test-os-mon BOOT_TIMING=1 BOOT_TIMING_WINDOW_US=5 BUILD=build/timing

The report adds when PA6 rose after each byte, in eight steps of the window. Rises only in the first step,
or none, mean the settle time can go. It also counts the slot reads at 50 MHz that were retried; one that
then read good means 50 MHz is marginal on that unit.

## The slave's stream by the controller's flow control

The default build sends the slave's boot stream by DMA4 feeding SPI0, paced by the controller's flow control
on PA6, so the core is off the stream (`BOOT_LINK_FC=2`, S-09.009, S-13b.023). `BOOT_LINK_FC=0` builds the
byte-by-byte send, PA6 sampled before each byte (S-13b.022), and `BOOT_LINK_FC=1` a send under flow control
fed by the core. Try a build that changes the send only as a trial, so that the next start is the old
bootloader's:

    make installer test-os-mon BOOT_TIMING=1 BUILD=build/linkdma
    make installer test-os-mon BOOT_LINK_FC=0 BOOT_TIMING=1 BUILD=build/bytes

- Each session goes in parts, a block's header alone and then its payload, each part once PA6 reads low
  and at least `BOOT_LINK_GUARD_US` (default 200 µs) after the last part ended. Before a session, a piece of
  up to 1,024 bytes or a new block, that time passes with the chip select high.
- A part the controller gives up with PA6 low (a DMA error, a stall, no end of the transmit) sends the rest
  of the stream byte by byte, as `BOOT_LINK_FC=0` sends it, from the first byte not sent, in the same start, once. A part
  the slave holds for T_STREAM ends the stream, as a held byte does.
- The slave checks its L1 code before it answers the bridge or touches the eMMC (S-09.019): a damaged stream
  ends with the slave not answering, not running. `BOOT_L1_CHECK=0` leaves it out, and `BOOT_L1_CHECK=1` adds
  it to a `BOOT_LINK_FC=0` build.
- The master cannot restart the slave, so a stream it sent whole but the slave did not take whole still ends
  with the slave absent for that start; the next start tries again.

The boot log has a line with the way, the sessions, bytes and time, any fall-back and whether the bridge
linked; `testos_mon.py dev-stream` prints the same at any time in that start
([Developer Host Link](Developer-Host-Link#the-slaves-boot-stream)). With `BOOT_TIMING=1`, `stream by DMA`
gives the parts, the guards' time, the parts that began with PA6 high and how often `SPI0_STAT.FCS` read set
while the parts ran (the slave holding the controller), and `stream fall-back` whether and where it fell back.
