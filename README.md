# Waffle Boot

waffle-boot is an open-source bootloader for the Teenage Engineering OP-XY and OP-1 Field. It starts the
unit's processors and loads the OS from the eMMC. It also adds menus for installs, settings and recovery.
Support for the OP-1 Field is at an early stage.

## Why use waffle-boot?

- **Upgrade or downgrade.** Install the firmware version you choose, older or newer. You can also install a
  [package with your own OS image](https://github.com/bagofwaffles/waffle-boot/wiki/Building-Custom-OS-Updates).
- **Multiple OS images.** Load other images from
  [OS files](https://github.com/bagofwaffles/waffle-boot/wiki/Boot-Menu#os-files) in the boot menu. Boot an
  image one time, or make it permanent. This feature is basic. It is for quick changes during development.
- **Developer tools.** Use the
  [host link](https://github.com/bagofwaffles/waffle-boot/wiki/Developer-Host-Link) to script file
  transfer, screen navigation, logs and more.
- **OS boot from RAM.** Load a test image over the host link and boot it. You do not have to write the image
  to the eMMC. See
  [An OS image from RAM](https://github.com/bagofwaffles/waffle-boot/wiki/Developer-Host-Link#an-os-image-from-ram).
- **Your own boot logo.** Copy a PNG to the unit from the boot menu. The unit shows it at every start. See
  [Boot Logo](https://github.com/bagofwaffles/waffle-boot/wiki/Boot-Logo).
- **Power-on confirm.** Turn on this setting to require a second key press at power-on. It prevents an
  accidental start in your bag.
- **Recovery options.** Several
  [failsafes](https://github.com/bagofwaffles/waffle-boot/wiki/How-to-Recover) can recover a unit over USB.
  They run apart from the rest of the code.
- **Open source.** You can read, build and change the code.

waffle-boot is a clean-room implementation, not a decompilation. Its code is written from scratch. The
sources are public documentation and the project's own functional specification. The repository holds no
code or data from the device's firmware. This is an independent project. Teenage Engineering is not
affiliated with it and does not endorse it.

> [!WARNING]
> waffle-boot is under development. Use it with caution. The installer has been tested on real hardware,
> but not widely. If the bootloader breaks, it is possible that only an external flash programmer can
> recover the unit.

**Install with Waffle Iron: https://bagofwaffles.github.io/waffle-iron/**

<img src="docs/ui/tour.gif" width="480" alt="waffle-boot's screens on the OP-XY's display: the frame shown while the OS loads, the boot menu's Boot tab, Settings, the developer menu, System, Device Info, an install running, the line under the logo on the way into recovery, and the recovery menu">

## Where things are stored

A 1 MiB SPI flash holds everything the unit needs to start: the first stage, a few sectors of tables, and
the two slots for the bootloader. The first stage is fitted at manufacture and is not part of waffle-boot.
The eMMC holds the OS and everything the OS stores.

[What is written to the SPI flash](https://github.com/bagofwaffles/waffle-boot/wiki/Flash-Layout-and-Write-Safety)
lists every area. It gives the rules that prevent a write from leaving a unit that does not start. It also
lists the few writes that those rules do not cover.

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/maps/spi-flash-dark.svg">
  <img src="docs/maps/spi-flash.svg" alt="The SPI flash's map: the first stage, the metadata and its mirror, the selector, a record for each slot, Slot 1, its settings and its start log, Slot 2, its settings and its start log">
</picture>

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/maps/emmc-dark.svg">
  <img src="docs/maps/emmc.svg" alt="The eMMC's map: two boot partitions that hold the OS as an A/B pair, and the user area with the yaffs2 volume, an unused region and the OS's FAT volume">
</picture>

## Documentation

The documentation is in the [wiki](https://github.com/bagofwaffles/waffle-boot/wiki/). Start with these
pages:

- [How to Install](https://github.com/bagofwaffles/waffle-boot/wiki/How-to-Install): install waffle-boot
  with the installer and [Waffle Iron](https://bagofwaffles.github.io/waffle-iron/).
- [How to Recover](https://github.com/bagofwaffles/waffle-boot/wiki/How-to-Recover): use the recovery menu,
  and find out what to do when the unit does not start.

Use waffle-boot:

- [Boot Menu](https://github.com/bagofwaffles/waffle-boot/wiki/Boot-Menu)
- [Updating the OS](https://github.com/bagofwaffles/waffle-boot/wiki/Updating-the-OS) from the boot menu
- [Getting Logs Off the Unit](https://github.com/bagofwaffles/waffle-boot/wiki/Getting-Logs-Off-the-Unit)

Learn how it works:

- [Flash Layout and Write Safety](https://github.com/bagofwaffles/waffle-boot/wiki/Flash-Layout-and-Write-Safety)
- [The Front](https://github.com/bagofwaffles/waffle-boot/wiki/The-Front) and its failsafes
- [Boot Chain](https://github.com/bagofwaffles/waffle-boot/wiki/Boot-Chain)
- [Screen Style Guide](https://github.com/bagofwaffles/waffle-boot/wiki/Screen-Style-Guide)
- [Requirement Labels](https://github.com/bagofwaffles/waffle-boot/wiki/Specification) that the code and
  tests cite

Work on the code:

- [Building and Testing](https://github.com/bagofwaffles/waffle-boot/wiki/Building-and-Testing), with the
  source map
- [Installer Reference](https://github.com/bagofwaffles/waffle-boot/wiki/Installer-Reference)
- [Recovery Reference](https://github.com/bagofwaffles/waffle-boot/wiki/Recovery-Reference)
- [Test OS](https://github.com/bagofwaffles/waffle-boot/wiki/Test-OS)
- [Developer Host Link](https://github.com/bagofwaffles/waffle-boot/wiki/Developer-Host-Link)

This repository also has two policy files:

- [Contributing](CONTRIBUTING.md) gives the clean-room rule. The project does not accept outside code yet.
  Bug reports are welcome.
- [Security](SECURITY.md) tells you how to report a problem privately.

## Build and test

On Linux, the host build and the tests need a C compiler, Python 3, git and GNU binutils. The cross
toolchain needs more packages.
[Building and Testing](https://github.com/bagofwaffles/waffle-boot/wiki/Building-and-Testing) lists them.

```sh
make check                  # host build and unit tests
tools/conformance.sh        # the conformance tests
tools/toolchain/build.sh    # the bfin-elf cross toolchain, built once
make cross                  # the image: build/bf703/waffle-boot.ldr
```

On macOS, the toolchain and `make cross` work, but `make check` does not link. Use `tools/ci-local.sh`
instead. It runs the checks in a Linux container and needs Docker.

## License

The license is GPL-2.0-or-later ([`LICENSE`](LICENSE)). Vendored code keeps its own license.
[`src/third_party/README.md`](src/third_party/README.md) lists those licenses. OP-XY and OP-1 Field are
trademarks of Teenage Engineering.
