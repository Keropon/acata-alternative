# acata-alternative

Tested in the PCSX2x6 emulator only (see [Testing](#testing)); not yet tested on arcade hardware.  

## Overview

This module replaces the functionality of `acata`/`acatahd` module, allowing loading of CDVD and HDD data from alternative devices.  

It exports the same `acata` library (version 1.1) as the original driver, so `accdvd` (CD/DVD) and `acatad` (HDD, under Sony's `hdd`/`pfs`) work on top of it unchanged. Instead of driving the ATA controller at `0xB6000000`, it serves the ATA/ATAPI commands those drivers send from disc and HDD images. The game's file I/O still goes through `accdvd`/`acatad`; only the sectors underneath come from somewhere else.  

Both devices answer on the primary unit: `IDENTIFY PACKET DEVICE` succeeds when the disc image is found, `IDENTIFY DEVICE` when the HDD image is found.  

## Backends

The image backend is chosen at build time with `ACATA_BACKEND`.

### `bd` (default): SD card through MX4SIO

Images are raw partitions on an SD card in an MX4SIO adapter in memory card slot 2 (SIO2 port 3; the dongle is in slot 1). Sectors are read and written through ps2sdk BDM with no file system in between (`src/image_bd.c`), so there is no file size limit; HDD images are limited only by 28-bit LBA (128 GiB).  

`bdm.irx` and `mx4sio_bd.irx` from ps2sdk are embedded in `acata.irx` and started from memory when the driver starts. The game loads `ACATA`/`ACATAHD` from a buffer sent by the EE, so no other dongle file can be loaded from the IOP at that point. `mx4sio_bd` shares SIO2 with the game's `SIO2MAN` by hooking its transfer functions (ps2sdk `iop/sio/mx4sio_bd/src/sio2man_hook.c`).  

An image is named the way BDM names devices: `sdc0p<N>` is partition N of the SD card. The driver waits up to 10 s at start for its partitions to appear.

| image | default | option | partition contents |
|---|---|---|---|
| CD/DVD | `sdc0p1` | `-i<name>` | ISO (2048-byte sectors), from the first sector |
| HDD | `sdc0p2` | `-h<name>` | raw HDD dump (512-byte sectors), from the first sector |

The image size is the partition size. `tools/mkcard.sh <card> <image>...` writes a GPT with one partition per image, in argument order (partition 1 = first image), and copies the images in. Use `chdman extractdvd` / `chdman extracthd` to get raw images from CHDs. GPT partitions are made one sector longer than the image, because BDM computes a GPT partition's size as `last_lba - first_lba`.

### `file`: image files through `ioman`

`make ACATA_BACKEND=file` reads image files through `ioman` (`src/image.c`): `host:` under PCSX2, or any `ioman` device already registered.

| image | default path | option | format |
|---|---|---|---|
| CD/DVD | `host:acata/cd.iso` | `-i<path>` | 2048-byte sectors (ISO), one file, at most 2 GiB |
| HDD | `host:acata/hdd` | `-h<prefix>` | raw 512-byte sectors, split into 1 GiB files `<prefix>.000`, `<prefix>.001`, ... |

`ioman` seeks take a signed 32-bit offset, which is why the HDD image is split. A missing HDD chunk reads as zeros (writes to it create the file), so all-zero regions of a dump can be left out. The disk size is the end of the highest-numbered chunk present, so always keep the last chunk. Images are opened on first use, and opening is retried on later requests. `tools/chd2chunks.sh <hdd.chd> <out-prefix>` (needs `chdman`) splits an HDD CHD, keeping only the chunks that are not all zeros, plus the last one.  

### Options

Dongle loaders usually start the driver without arguments, so the image names can also be set at build time: `make ACATA_CD_PATH=sdc0p3 ACATA_HD_PATH=sdc0p4` (or file paths for the `file` backend).  

Other options from the original driver: `-c<prio>` command priority, `-p<prio>` thread priority, `-d<usec>` start delay.  

### Several games on one storage device

Each game's dongle carries its own copy of the driver, so one SD card (or folder) can hold the images of several games, and the dongle that is plugged in selects which images are used. Build one driver per game with that game's partition, for example:

```sh
tools/mkcard.sh /dev/sdX dgc.iso db1.iso idm1.hdd fud1.hdd
make ACATA_CD_PATH=sdc0p2   # dongle of the game in db1.iso
make ACATA_HD_PATH=sdc0p4   # dongle of the game in fud1.hdd
```

Each HDD game has its own partition, so the games' APA partitions never share a disk.  

To keep every game's dongle on one sd2psXtd in the dongle slot and pick the game from a menu, see [gatebuster](https://github.com/Keropon/gatebuster). Its `mkmulti.sh` patches the partition names into one `bd` build per game, so a single `acata.irx` serves every game.  

## Usage

Inject the module into an IOPRP image on the dongle which the game loads (modifying `IOPBTCONF` if needed), ensuring that the module is loaded before the original `acata`/`acatahd` module.  

For games that load the driver as a separate dongle file (`ACATA` or `ACATAHD`), replacing that file is enough.  

## Building

Requires the ps2sdk toolchain (`PS2SDK` set, `iopfixup` in `PATH`):

```sh
make                          # iop/acata/acata.irx, bd backend with mx4sio_bd
make ACATA_BACKEND=file       # file backend
make ACATA_DEBUG=1            # also logs every image read/write to the IOP console
make ACATA_BD_IRX=<file.irx>  # embed another BDM block device driver
```

`tools/hostbd` builds `hostbd.irx`, a stand-in for `mx4sio_bd` under PCSX2, which does not emulate MX4SIO. It registers a BDM device named `sdc` backed by an SD card image split into 1 GiB chunks `host:acata/card.000`, `.001`, ... (missing chunks read as zeros). Embed it with `make ACATA_BD_IRX=tools/hostbd/hostbd.irx` to test the `bd` backend in the emulator.  

## Testing

PCSX2x6 v0.2.20 (imas build), `HostFs = true` in `inis/PCSX2.ini`. The `host:` root is the folder of the manifest's `elf` (the game's data subdirectory), so the images go in `<subdir>/acata/`.  

The test dongle is a copy of the game's dongle with the driver file replaced (`ps2vmc-tool <dongle> -rm /ACATA` then `-in acata.irx /ACATA`), placed in the emulator's `memcards/` folder and named in an `.acgame` manifest.  

### `file` backend

These runs predate the `bd` backend; the `file` backend has not changed since apart from an empty `image_init`.  

| game | driver file | image | result |
|---|---|---|---|
| NM00014 Dragon Chronicle (CD, System 246) | `ACATA` | `cd.iso` from the CHD (`chdman extractdvd`) | `accdvd` loads; ~2000 disc reads served; reaches the same screen as the unmodified dongle at the same time (CARD R/W SYSTEM ERROR, no card reader attached). With `cd.iso` absent, `accdvd:init_start:0: error -6` and `accdvd` fails to load. |
| NM00048 Fate/unlimited codes (HDD, Super System 246) | `ACATAHD` | 80 GB HDD CHD split with `tools/chd2chunks.sh`: `hdd.000`–`hdd.002` plus `hdd.074` (chunks 3–73 are all zeros), 3.5 GB on disk | `acatad` identifies 156301488 sectors; `hdd`/`pfs` mount the same five APA partitions as the unmodified dongle; ~2300 reads and 1 write served; the game reaches its attract mode (INSERT COIN). |

Several games sharing one image folder: `acata-images/<gameid>/` holds the images for four games, and each game's `<subdir>/acata` is a directory junction to it, because PCSX2x6 confines `host:` to the game's own folder. Each dongle has a driver built with `ACATA_CD_PATH=host:acata/<gameid>/cd.iso ACATA_HD_PATH=host:acata/<gameid>/hdd`. The games were booted one after another. Each game opened only its own images and reached the same screen as its unmodified dongle:

| game | driver file | image in `acata-images/` | result |
|---|---|---|---|
| NM00014 Dragon Chronicle (CD) | `ACATA` | `NM00014/cd.iso` | 105129 sectors, ~2000 reads, CARD R/W SYSTEM ERROR (as above) |
| NM00027 Super Dragon Ball Z (DVD) | `ACATA` | `NM00027/cd.iso` (432 MB, `chdman extractdvd`) | 211172 sectors, ~1200 reads in 85 s, attract mode (CREDIT(S) 0) |
| NM00022 The IDOLM@STER (HDD) | `ACATAHD` | `NM00022/hdd.000`–`.018` plus `.038` (41 GB HDD, 20 GB on disk) | 80293248 sectors, ~450 reads and 1 write; same screens as the unmodified Station dongle at 90 s (loading) and 180 s (CARD R/W SHUTTER ERROR/1701, no card reader attached) |
| NM00048 Fate/unlimited codes (HDD) | `ACATAHD` | `NM00048/hdd.*` | 156301488 sectors, attract mode |

### `bd` backend with `hostbd`

The same four games, with each image in its own partition of one SD card image. `tools/mkcard.sh` wrote the GPT (`MKCARD_TABLE_ONLY=1`), and the partition contents are the chunk files from the runs above, hard-linked as `acata-images/card.NNN`. Each partition starts on a 1 GiB boundary, so its chunks map one-to-one onto card chunks. The card is 118 GiB, of which 28 chunk files exist. Each dongle's `ACATA`/`ACATAHD` is a 20 KB driver with `bdm.irx` and `hostbd.irx` embedded, built with `ACATA_BD_IRX=hostbd.irx ACATA_DEBUG=1` and the game's partition:

| game | partition | result |
|---|---|---|
| NM00014 Dragon Chronicle (CD) | `sdc0p1` | 105129 sectors, ~2000 reads, CARD R/W SYSTEM ERROR (as above) |
| NM00027 Super Dragon Ball Z (DVD) | `sdc0p2` | 211172 sectors, ~1200 reads, attract mode |
| NM00022 The IDOLM@STER (HDD) | `sdc0p3` | 80293248 sectors, ~450 reads and 1 write, CARD R/W SHUTTER ERROR/1701 at 180 s (as above) |
| NM00048 Fate/unlimited codes (HDD) | `sdc0p4` | 156301488 sectors, ~1900 reads and 1 write, attract mode (title logo at 100 s) |

The IOP log shows BDM starting from the embedded copy, connecting `sdc0p0`, finding the four GPT partitions, and each driver opening only its own partition. Every partition size equals its image size, which confirms the extra GPT sector.  

`mx4sio_bd` itself, and its sharing of SIO2 with the dongle, are untested: PCSX2 does not emulate MX4SIO.  

These results are from the tree at `546c2a9` plus the image backends.

All runs used the `ACATA_DEBUG=1` build to count image accesses (PCSX2x6 does not log ATAPI traffic). The original driver's own `acata:dma start` lines are absent in the HDD runs.  

## License

This project is licensed under the AFLv2 license. Please read the `LICENSE` file for more information.  
