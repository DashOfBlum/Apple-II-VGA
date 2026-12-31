# Z80 Applicard + ProDOS hard disk firmware

`Firmware/briel-z80-hdd.uf2` turns the Apple II VGA card into:

1. **A Z80 CP/M card.** It emulates the PCPI **Applicard**, a Z80 coprocessor
   card with its own 64K of RAM. The Z80 runs on the Pico, and CP/M talks to
   the Apple through the card's I/O registers, just like the real card. This
   works on an **unmodified** card.
2. **A SmartPort / ProDOS hard disk.** Up to eight 32 MB volumes stored as
   image files on a microSD card, bootable from the Apple. This needs the
   [two hardware mods](hardware-mods.md).

An optional toggle switch, wired where the VGA connector was, selects
disabled, Z80 only, or Z80 + hard disk at power-on; see
[hardware-mods.md](hardware-mods.md#optional-mode-switch-on-the-back-of-the-apple).
Without it, both are on.

VGA output is **off** in this firmware. To get VGA back, flash
`Firmware/applevgae.uf2` (//e) or `applevgaplus.uf2` (II/II+) again.

The Z80 emulation and Apple II bus code come from the
[V2 Retro Computing "Analog" firmware](https://github.com/V2RetroComputing/analog-firmware)
by David Kuder, which builds on Mark Aikens'
[AppleII-VGA](https://github.com/markadev/AppleII-VGA). This board has the
same Pico pinout as the V2 Analog LC. The hard disk and the Briel board
support are additions in this repository.

> Note: this is **not** a Microsoft SoftCard. The SoftCard takes over the
> Apple's bus with /DMA, which this board isn't wired for. The Applicard
> design talks to the Apple only through I/O registers, which is why it can
> be emulated here. You need **Applicard** CP/M disks; SoftCard CP/M disks
> won't work.

## Flashing

1. Take the card **out** of the Apple. Never plug USB into the card while it
   is in a powered Apple; see the warning at the top of [hardware-mods.md](hardware-mods.md).
2. Hold **BOOTSEL** on the Pico and plug it into your PC. A drive called
   `RPI-RP2` appears.
3. Copy `briel-z80-hdd.uf2` to it. The drive disappears when it's done.

## Which slot?

* **Slot 7** (recommended with the hard disk): the //e boots from the hard
  disk at power-on. With no SD card fitted, it falls through to your floppy
  in slot 6.
* **Slot 4** is the traditional Applicard slot. If your CP/M boot disk can't
  find the card in slot 7, try slot 4 and boot the hard disk with `PR#4`.
* **Avoid slot 3** on a //e, because the built-in 80-column firmware owns
  it.

## Using CP/M (Applicard)

1. Get a **PCPI Applicard CP/M** boot disk (for example from the Asimov
   archive) onto a floppy, Floppy Emu, or similar.
2. Boot it. The Applicard software should find the card and start CP/M on
   the emulated Z80.
3. Ctrl-Reset on the Apple also resets the Z80.

The Z80 build also emulates a 6551 serial port at `$C0n8-$C0nB`, which is
connected to the Pico's USB port as a USB serial device. Mind the USB power
warning above.

## Using the hard disk

Prepare a microSD card as described in
[hardware-mods.md](hardware-mods.md#preparing-the-card), insert it, and power
on. The card is a SmartPort controller with up to **8 drives**:

* **Drives 1 and 2** appear in the card's slot (`S7,D1` and `S7,D2`) under
  any version of ProDOS. Drive 1 is the boot drive.
* **Drives 3 and up** need software that understands SmartPort. ProDOS 8
  version 2.x typically adds drives 3 and 4 by giving them the drive numbers
  of an unused slot. ProDOS 1.x and DOS-era software only see drives 1 and 2.
  GS/OS and SmartPort-aware utilities can see all of them.
* The card reports as many drives as the highest one with an image in it
  (at least 2). ProDOS counts them at boot, so reboot after adding a drive.

* If no card was present at power-on, a card inserted later is picked up
  within about 2 seconds. Press Ctrl-Reset or reboot so ProDOS rescans.
* Don't swap SD cards while the Apple is on. A card that was mounted at
  power-on isn't re-detected.
* Writes go straight to the SD card. File metadata is flushed about 1 second
  after the last write. Wait a moment after writing before switching off.

### Disk manager: choosing images from the Apple

The card has a built-in disk manager, so you don't have to pull the SD card
to change disks. From the BASIC prompt (Applesoft or ProDOS BASIC), type
`CALL` and the address for your slot:

| Slot | 1 | 2 | 4 | 5 | 6 | **7** |
|---|---|---|---|---|---|---|
| `CALL` | 49417 | 49673 | 50185 | 50441 | 50697 | **50953** |

(From the monitor: `C709G` for slot 7.) It lists the `.PO`, `.HDV` and
`.2MG` images in the SD card's `A2` folder:

```
BRIEL CARD DISK MANAGER         SLOT 7
1: HDD1.PO                       140K
2: -
3: GAMES COLLECTION.HDV          800K
4: -
5: -
6: -
7: -
8: -
---------------------------------------
 A 1 HDD1.PO                     140K
 B 3 GAMES COLLECTION.HDV        800K
 C   LOCKED.2MG                  50K
 D   BIG VOLUME.PO               32767K
```

* **A-J:** choose an image, then press **1** to **8** for the drive. An
  image can only be in one drive at a time, so choosing it for another
  drive moves it.
* **X:** eject a drive (then press its number).
* **R:** re-read the SD card. Use this after swapping cards; save your work
  first.
* **SPACE:** next page, if you have more than 10 images.
* **RETURN / ESC:** leave and boot drive 1. If it's empty, the Apple
  carries on to the next slot (usually your floppy).

Choices are saved in `A2/CONFIG.TXT`, so they survive power cycles. The
manager is a small 6502 program stored in the firmware: it runs even with no
SD card or floppy, and it doesn't touch your disks. Starting it ends the
current program, like a reboot.

You can use CP/M and the hard disk in the same session. For example, boot
ProDOS from the hard disk, then boot the Applicard CP/M floppy with `PR#6`.

### CP/M on the hard disk (experimental)

Stock Applicard CP/M only uses floppies, but PCPI's ProDOS hard disk driver
(`PDOSHD`) can put CP/M drives inside a ProDOS volume. ECNeilson wrote this up
for the CFFA3000 card:
[Bootable CP/M System on the CFFA3000](https://planemo.org/2020/06/18/bootable-cp-m-system-on-the-cffa3000-compact-flash-hd-for-the-apple-ii/),
with a
[part 2 adding NZ-COM and ZSDOS](https://planemo.org/2020/07/09/add-nz-com-zsdos-and-clock-card-support-to-pcpi-applicard/).
The same method should work on this card, because it acts as a standard
ProDOS block device in slot 7. **This hasn't been tried yet.** Please report
how it goes.

1. Put the card in **slot 7**. The guide's partitioning tool (ProPart)
   defaults to slot 7, drive 1.
2. Download the guide's kit (`PCPI_ProDos_CPM_CFFA3000_Kit.zip`) or its
   prebuilt 32 MB images (`CFFA_Prebuilt_Z_Systems.zip`) from the article in
   a web browser. The site rejects command-line downloads.
3. Copy the `.po` image to the SD card's `A2` folder and put it in **drive 1**
   with the disk manager. This replaces the guide's CFFA3000 steps ("hold M
   during boot", "SmartPort Assignment menu").
4. Follow the guide from there: boot ProDOS from the image and run its CP/M
   boot program (`PCPIBOOT`).

If you build your own image, the guide says to make it **65534 blocks, not
65535**, or ProPart miscalculates the free space. The card supports both.

## Technical notes

Slot I/O register map (`n` = slot + 8):

| Address | Use |
|---|---|
| `$C0n0-$C0n7` | PCPI Applicard registers (unchanged from V2) |
| `$C0n8-$C0nB` | 6551 serial port A → USB CDC (unchanged from V2) |
| `$C0nC` | HDD: read status (bit 7 busy, else 0 or error code) / write command |
| `$C0nD` | HDD: write parameter bytes. Read: pages for the ROM to copy after a command (while parameters are being sent: echo of parameter byte 2) |
| `$C0nE` | HDD: 512-byte data port (auto-increment) |
| `$C0nF` | HDD: write to begin a transaction. Read: extra bytes for the ROM to copy (while parameters are being sent: echo of parameter byte 3) |

HDD commands:

| Code | Command | Parameters |
|---|---|---|
| `$00`-`$03` | ProDOS STATUS / READ / WRITE / FORMAT | ProDOS unit byte, block lo, block hi. Unit byte bit 0: serve the disk manager as drive 1 from now on. Bit 1: boot read (fails unless block 0 is a boot block) |
| `$80`-`$85` | SmartPort STATUS / READBLOCK / WRITEBLOCK / FORMAT / CONTROL / INIT | The first 8 bytes of the SmartPort parameter list |
| `$40` | ARM | Serve the disk manager as drive 1 until DISARM or Apple reset |
| `$41` | DISARM | |
| `$42` | LIST | 0, index lo, index hi (into `A2/`). Returns an info record |
| `$43` | INFO | Drive 0-7. Info record for the image in that drive |
| `$44` | MOUNT | Drive 0-7, index lo, index hi (`$FFFF` = eject). Saves `CONFIG.TXT` |
| `$45` | RESCAN | Re-initialise the SD card and remount |

The ROM sends 512 data bytes before any WRITE. After a successful command it
copies the number of bytes given by `$C0nD`/`$C0nF` into the caller's
buffer.

The info record is: the drive the image is in (1-8, or 0), flags (bit 7 =
read-only), block count (2 bytes), then the zero-terminated file name.

SmartPort details:

* STATUS supports codes 0 (device status: 4 bytes) and 3 (device
  information block, named `BRIEL HDD n`, type `$02` hard disk). Unit 0
  returns the device count.
* CONTROL accepts code 0 (reset) and returns `$21` for other codes. INIT
  succeeds. Extended (`$40+`) and character-device commands return `$01`.
* Errors follow the SmartPort codes:
  * `$04` bad parameter count.
  * `$11` unit 0 used for a block command.
  * `$28` no such unit.
  * `$2F` no image in the drive.
  * `$2D` block number past the end.
  * `$2B` read-only image.
  * `$27` SD card I/O error.

* If a block read or write fails, the firmware resets the SD card, reopens
  the image and retries once before reporting I/O error `$27`.

* The 6502 boot ROM and ProDOS/SmartPort driver are in
  [`Firmware/src/hdd/rom/hddrom.s`](../Firmware/src/hdd/rom/hddrom.s).
  * It is assembled once per slot, so it can use absolute addresses, and it
    fills the whole 256-byte page.
  * The ProDOS entry is at `$CnFF`'s offset and the SmartPort entry is 3
    bytes later. `$Cn07` = `$00` marks it as SmartPort.
  * The SmartPort entry saves and restores the zero page bytes it borrows
    (`$44`/`$45`).
* The disk manager is in
  [`hddutil.s`](../Firmware/src/hdd/rom/hddutil.s). `$Cn09` is its entry:
  the byte at `$Cn08` is a `BIT abs` opcode that hides the entry's `LDY` from
  the normal boot path.
* The second 6551 port of the V2 firmware was dropped to make room for the
  hard disk registers.
* The V2 configuration window at `$CnEC-$CnFB` is turned off in this build,
  because the SmartPort ROM needs the whole page.
* The mode switch is read in
  [`hdd/modeswitch.c`](../Firmware/src/hdd/modeswitch.c) before the bus
  interface starts.
  * In Z80-only mode the slot ROM pages stay `$FF`, which isn't a boot
    signature, and the hard disk registers and SD card are ignored.
  * In disabled mode the Pico never starts the bus state machines. It holds
    the data buffer's direction pin low and all three buffer enables high,
    then sleeps.

## Building from source

See [`Firmware/src/UPSTREAM.md`](../Firmware/src/UPSTREAM.md) for
provenance. To build:

```sh
# Toolchain: Arm GNU toolchain + pico-sdk 1.5.1 (with tinyusb)
git clone -b 1.5.1 https://github.com/raspberrypi/pico-sdk.git
(cd pico-sdk && git submodule update --init lib/tinyusb)
# Debian/Ubuntu: sudo apt install gcc-arm-none-eabi libnewlib-arm-none-eabi cmake

cd Firmware/src
PICO_SDK_PATH=/path/to/pico-sdk ./build-briel.sh   # -> Firmware/briel-z80-hdd.uf2
```

The 6502 code is pre-assembled into `hdd/hddrom.h` and `hdd/hddutil.h`.
Rebuilding it needs cc65: `CC65_HOME=/path/to/cc65 hdd/rom/build-rom.sh`.

### Tests

`Firmware/src/hdd/test` has an end-to-end test that runs on a PC:

* It compiles the real `hdd.c`, `diskio.c` and FatFs natively, with a FAT32
  image file standing in for the SD card.
* It runs the real slot ROM and disk manager in the py65 6502 emulator, with
  a minimal emulation of the monitor ROM and the text screen.
* It checks booting, the ProDOS block driver, every SmartPort command and
  error code, error handling and recovery, 2MG images, and the disk
  manager's screen and key handling.
* It checks the mode switch against an electrical model of the VGA red
  channel, at both ends of the RP2040's pull-up range. Any reading between
  the logic thresholds counts as a failure.
* It also checks `CONFIG.TXT` persistence and SD card removal and insertion.

```sh
cd Firmware/src/hdd/test
pip install py65        # needs gcc and mkfs.fat as well
make && python3 test_hdd.py
```
