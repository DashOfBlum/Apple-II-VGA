# Apple II VGA card → Z80 CP/M card + ProDOS hard disk

This is my fork of the Briel Computers / Retrotink **Apple II VGA** card. The card
sits in my Apple //e, but I don't use the VGA output anymore. It has a Raspberry Pi
Pico on the Apple's bus, though, and that's too good to leave idle. So this fork
adds new firmware that turns the same card into:

1. **A Z80 CP/M card.** It emulates the PCPI **Applicard**, so you can boot
   Applicard CP/M disks and run CP/M software on the //e. This works on a
   **stock card**, with no modifications.
2. **A bootable SmartPort / ProDOS hard disk.** Up to eight 32 MB volumes are stored as
   ordinary image files on a microSD card. The //e boots from it at power-on, and a built-in disk manager
   lets you swap images from the Apple. This needs **two small hardware mods**,
   described below.

Both run at the same time from one firmware file:
[`Firmware/briel-z80-hdd.uf2`](Firmware/briel-z80-hdd.uf2). To get VGA back, flash
the original `applevgae.uf2` again.

> **Status: the firmware is complete but has not been tried on real hardware yet.**
> The hard disk code, slot ROM and disk manager pass an automated test suite that
> runs the real 6502 code in an emulator. The Z80 core comes from proven V2 Analog
> firmware. The SD card driver and the /IOSEL mod still need bench testing on a
> real card. Reports are welcome. Open an issue on this fork.

<br>

![Apple II VGA card](https://github.com/Retrotink/Apple-II-VGA/assets/121696513/fd599701-3d3c-4dcb-8c3f-f5c6ed9e4cae)

## Contents

* [USB warning: read this first](#usb-warning-read-this-first)
* [What you need](#what-you-need)
* [Hardware modifications](#hardware-modifications)
* [Flashing and first boot](#flashing-and-first-boot)
* [Preparing the microSD card](#preparing-the-microsd-card)
* [More documentation](#more-documentation)
* [Building the card from the kit](#building-the-card-from-the-kit-original-briel-instructions)
* [Credits and license](#credits-and-license)

## USB warning: read this first

On this board the Pico's VSYS pin is powered from the card's 3.3 V regulator.
**Plugging USB into the Pico while the card is in a powered Apple II pushes about
4.7 V back onto the 3.3 V rail.** That rail feeds the bus buffers, which can damage
the Pico.

* **Always flash with the card out of the Apple.**
* If you want to use the Z80 firmware's USB serial port while the card is installed,
  use a **data-only cable** or a **USB power blocker** that cuts VBUS.

## What you need

| What | For | Notes |
|---|---|---|
| Apple II VGA card (Briel / Retrotink) | everything | |
| Applicard CP/M boot disk | CP/M | PCPI **Applicard** disks (e.g. from the Asimov archive). Microsoft SoftCard disks won't work. |
| 2 × Schottky diodes: BAT85, BAT43, BAT42 or 1N5711 | Mod 1 | **Not** 1N4148/1N914; their voltage drop is too high |
| 1 × 4.7 kΩ resistor | Mod 1 | replaces R18 (10 kΩ) |
| 3.3 V microSD breakout board | Mod 2 | see the note in Mod 2 about 5 V-only modules |
| Thin insulated wire (30 AWG wire-wrap is ideal) | both mods | |
| microSD card, FAT32 or exFAT | hard disk | |
| Multimeter | both mods | for checking every joint |
| 3-position toggle switch, 4.7 kΩ resistor | mode switch (optional) | ON-ON-ON or ON-OFF-ON |

## Hardware modifications

| Feature | Needs |
|---|---|
| Z80 Applicard (CP/M) | nothing |
| Hard disk boot ROM / ProDOS driver | **Mod 1**: /IOSEL bodge |
| Hard disk storage | **Mod 2**: microSD breakout |
| Mode switch on the back of the Apple (optional) | a toggle switch in place of the VGA connector |

Do both mods with the card **out of the computer** and the USB cable **unplugged**.
This is a summary. [docs/hardware-mods.md](docs/hardware-mods.md) has the full
step-by-step version, with tips for finding each pad and testing.

### Mod 1: /IOSEL bodge (lets the card have a boot ROM)

The Apple tells a card that its ROM area at `$Cn00-$CnFF` is being read by pulling
**/IOSEL** (edge pin 1) low. This board only wires **/DEVSEL** (edge pin 41) to the
Pico, through R11 to GP8. Without /IOSEL the card can't show the Apple a boot ROM,
so ProDOS can't find the hard disk.

The fix combines both signals onto GP8 with two Schottky diodes. GP8 then goes low
for either signal, and the diodes also keep the Apple's 5 V away from the Pico pin.

```
                 3.3V (VDD)
                    |
                  [R18]  4.7K  (was 10K)
                    |
  Pico GP8 ---------+----------+
  (pin 11)          |          |
                   _|_        _|_
                   \ / D1     \ / D2      BAT85 (or BAT43 / 1N5711)
                   -+-        -+-         band = cathode = Apple side
                    |          |
  edge pin 41  -----+          +------  edge pin 1
  (/DEVSEL)                             (/IOSEL)
```

1. **Replace R11 (1 kΩ) with diode D1.** Put the **band (cathode)** on the pad that
   beeps to edge pin 41, and the other end on the pad that beeps to Pico pin 11.
2. **Replace R18 (10 kΩ) with 4.7 kΩ.**
3. **Add diode D2.** Solder its **anode** to the Pico side of D1 (the GP8 / R18 pad).
   Run a thin wire from its **cathode (band)** to **edge pin 1**.
   * Pin 1 is the component-side finger at the far end from pin 25 (+5 V, the one
     with the heavy trace to the regulator).
   * Solder the wire at the very top of the finger, away from where the slot
     contacts touch. Then glue or tape it down.
4. **Check with a meter.** Pin 1 → Pico pin 11 and pin 41 → Pico pin 11 should each
   read as a diode (about 0.2-0.3 V on diode test with the red probe on Pico pin 11)
   and read open in reverse. Pin 1 must not be shorted to pin 41, +5 V or GND.

**Test in the Apple.** Flash the firmware and put the card in slot 7 with no SD card.
Enter the monitor (`CALL -151`) and type `C700.C707`. You should see:

```
C700- A2 20 A0 00 A2 03 A2 00
```

If you see random bytes instead, /IOSEL isn't reaching the Pico.

### Mod 2: microSD card breakout (hard disk storage)

With VGA off, the VGA pins are free. The SD card uses four of them:

| SD breakout pin | Pico pin (physical) | GPIO | Was used for |
|---|---|---|---|
| **DO / MISO** | pin 34 | GP28 | HSYNC |
| **DI / MOSI** | pin 32 | GP27 | VSYNC |
| **CLK / SCK** | pin 19 | GP14 | Blue |
| **CS** | pin 22 | GP17 | Green |
| **3V3** | pin 36 | 3V3 out | (not used) |
| **GND** | pin 23 or 38 | GND | |

* Solder thin wires to the **tops of the Pico's pins**.
* Use a breakout that runs on **3.3 V**: a bare "3 V only" board, or one like the
  Adafruit 254. The common blue "Micro SD Card Module" has a 5 V regulator. If you use
  one of those, power its VCC from the Apple's +5 V (the regulator's input pin)
  instead of the Pico's 3V3.
* Mount it where you can reach the card slot with the lid off, or run a short ribbon
  cable to the back panel.
* **Leave the VGA monitor unplugged** with this firmware. Two of the SD signals also
  appear on the VGA connector.
* If you go back to the VGA firmware, remove the SD card first.

### Optional: mode switch

A 3-position toggle switch on the Apple's back panel picks the card's mode at power-on.
It replaces the VGA connector, which this firmware doesn't use:

| Position | Mode |
|---|---|
| 1 | Card disabled: the slot looks empty |
| 2 | Z80 Applicard only |
| 3 | Z80 + hard disk (also the mode with no switch fitted) |

Desolder the VGA connector, then wire the switch to two of its old pads with one 4.7 kΩ
resistor:

```
 VGA pin 1 pad ---- switch common
                      position 1 -------------- ground pad (VGA pin 5, 6, 7, 8 or 10)
                      position 2 ---[ 4.7K ]--- ground pad
                      position 3 (not connected)
```

With a common ON-OFF-ON toggle, the centre position is mode 3 and the ends are modes 1
and 2. Set it before turning the Apple on; it's only read at power-on. Details are in
[docs/hardware-mods.md](docs/hardware-mods.md#optional-mode-switch-on-the-back-of-the-apple).

## Flashing and first boot

1. With the card **out of the Apple**, hold **BOOTSEL** on the Pico and plug it into
   your PC. A drive called `RPI-RP2` appears.
2. Copy [`Firmware/briel-z80-hdd.uf2`](Firmware/briel-z80-hdd.uf2) to it. The drive
   disappears when flashing is done.
3. Unplug USB and put the card in **slot 7**. Slot 7 boots the hard disk at power-on;
   with no SD card it falls through to the floppy in slot 6. **Avoid slot 3** on a //e.
4. **CP/M:** boot an Applicard CP/M disk from the floppy drive. It should find the
   card and start CP/M on the emulated Z80. If it can't find the card in slot 7,
   try slot 4, the traditional Applicard slot.
5. **Hard disk:** with an SD card prepared as below, power on and ProDOS boots from
   `HDD1`.
6. **Disk manager:** from BASIC, type `CALL 50953` (slot 7) to pick which images are
   in drives 1-8. The numbers for other slots are in the
   [firmware guide](docs/z80-hdd-firmware.md#disk-manager-choosing-images-from-the-apple).

## Preparing the microSD card

* Format it **FAT32** (or exFAT) and make a folder named **`A2`** in the root.
* Put **ProDOS-order** hard disk images (`.PO`, `.HDV` or `.2MG`) in `A2`, up to
  32 MB each.
  * `A2/HDD1.PO` is drive 1 (boot).
  * `A2/HDD2.PO` to `A2/HDD8.PO` are drives 2-8 (optional).
  * ProDOS sees drives 1 and 2 in the card's slot. ProDOS 2.x typically adds drives
    3 and 4 under a spare slot number. Drives 5-8 are for SmartPort-aware software, or
    as a shelf to swap from with the disk manager.
  * Or give them any name and choose them with the disk manager, which saves your
    choice in `A2/CONFIG.TXT`.
* DOS 3.3 `.dsk` floppy images are not supported; this is a hard disk.
* A 32 MB ProDOS volume made with CiderPress II, with ProDOS 2.4.x and BASIC.SYSTEM
  on it, makes a good first test.

## More documentation

* [docs/hardware-mods.md](docs/hardware-mods.md): full mod instructions and the mode
  switch
* [docs/z80-hdd-firmware.md](docs/z80-hdd-firmware.md): user guide, disk manager,
  technical notes, building from source, tests
* [Firmware/src](Firmware/src): firmware source;
  [UPSTREAM.md](Firmware/src/UPSTREAM.md) lists every change from the V2 firmware

## CP/M on the hard disk (experimental)

PCPI's ProDOS hard disk driver can run Applicard CP/M from a partition inside a ProDOS
volume. There's a [guide for the CFFA3000 card](https://planemo.org/2020/06/18/bootable-cp-m-system-on-the-cffa3000-compact-flash-hd-for-the-apple-ii/),
and it should work the same way with this card in slot 7. It hasn't been tried yet.
The [firmware guide](docs/z80-hdd-firmware.md#cpm-on-the-hard-disk-experimental) has the
steps.

## Ideas for later

* File transfer over USB (with a VBUS-blocked cable)

<br>

---

# Building the card from the kit (original Briel instructions)

These are the original assembly instructions for the Apple II VGA kit. The card
assembled this way is the VGA card. The mods above are done afterward.

The stock VGA firmware is still in [Firmware](Firmware): `applevgae.uf2` for the
//e and `applevgaplus.uf2` for the II/II+. It outputs 640×480@60 VGA with text,
lo-res, hi-res with NTSC artifact color, mixed modes, and on the //e, 80-column and
double hi-res.

![installed](https://github.com/Retrotink/Apple-II-VGA/assets/121696513/b7b65cbc-0930-425f-b416-7a6d84813e2b)

### Bill Of Materials<br>
<br>
<br>

![BOM](https://github.com/Retrotink/Apple-II-VGA/assets/121696513/b5a8c6dc-fdcf-43fd-aad2-9ceee531da3c)

<br>
<br>

### Apple IIe internal Cable<br>

<br>

![IIe cable](https://github.com/Retrotink/Apple-II-VGA/assets/121696513/8a664895-5210-4637-b0e6-12749640af51)

<br>
<br>

#### AMAZON<br>

https://www.amazon.com/dp/B07W3ZTPZ6?psc=1&ref=ppx_yo2ov_dt_b_product_details
<br>



### Soldering the Apple II VGA Card
<br>

#### Step 1: The Resistors<br>
![resistor](https://github.com/Retrotink/PockeTerm-II/assets/121696513/01a7b73d-7fd2-4fa3-94ff-4ebca1492b9e)
<br>
Resistors are not polarized so they can be installed either direction. I like to start with the 100ohm resistors and work my way up to the 10K ohm resistors. The gold band is the percentage of accuracy. To read a resistor, start at the opposite side of the gold band.<br>
<br>
47 ohm resistors -- qty 2 - Colors Yellow Violet Black<br>
510 ohm resistors - qty 3 - Colors Green Brown Brown<br>
1K ohm resistors -- qty 6 - Colors Brown Black Red<br>
2K ohm resistors -- qty 3 - Colors Red Black Red<br>
10K ohm resistors - qty 4 - Colors Brown Black Orange<br>
Bend the metal wires at a 90 degree angle on each side of the resistor body.<br>
Place the resistor into the resistor location until it is flush with the PCB. <br>
Turn the board over holding the resistor in its place and bend the wires outward just slightly so the resistor can not back out of the holes. <br>
While the bottom of the board is facing up flat on your workspace, solder each of the two wires on the resistor. <br>
Make sure your solder stays only on the resistor wire and the hole. <br>
Cut the excess lead off the resistor. Repeat this procedure for all of the resistors.<br>
<br>
#### Step 2: The Voltage Regulator<br>
![vr](https://github.com/Retrotink/Apple-II-VGA/assets/121696513/2827283f-cf5f-4677-91dc-9fef570002bb)
<br>
Insert the Voltage Regulator and fold it over so it lays flat on its back.<br>
Place the small screw into the top hole and through the board.<br>
Place the nut on the screw on the back of the board and tighten down.<br>
Solder all 3 pins and cut the extra leads short with the board.<br>
<br>
#### Step 3: Install the three 20 pin sockets<br>
![socket](https://github.com/Retrotink/Apple-II-VGA/assets/121696513/fdd57e89-5894-406d-9665-edc82d9600fb)<br>
The socket has a notch on one end that matches the PCB.<br>
Place one socket into position and while holding the socket, turn the board over and lay flat on the table.<br>
Hold the board level and solder 1 pin down. Turn the board over and check that the board is flush with the PCB.<br>
If not, apply heat to the pin while pushing the socket flush to the PCB<br>
Solder the remaining pins on the socket and repeat for the other 2 sockets<br>
<br>
#### Step 4: Install the 3 .1uF capacitors<br>
![cap 1](https://github.com/Retrotink/PockeTerm-II/assets/121696513/b4f1ca5c-9019-4a8d-b8e1-dcfbb06bebc8)

Install the three .1uF caps into their locations. The caps are labeled 104 and are not polarized so they can be installed either way.<br> 
Fit as flush as possible, bend the 2 wires apart a little so the capacitor does not fall out, turn the board over and set it on your workspace. <br>
Solder the leads onto the PCB and cut away the excess lead length.<br>
<br>
#### Step 5: Install the 10uF Electrolytic Capacitor<br>
![cap10](https://github.com/Retrotink/PockeTerm-II/assets/121696513/c7e23a6e-7e4a-4e91-b1af-82b1a7c92350)

#### CAUTION: The capacitor is polarized and must be installed correctly. <br>
It is cylinder shaped and both leads protrude from the same side and are labeled 10uF. <br>
There are two ways to tell the + and - leads. <br>
First, looking at the leads, the + is longer than the – lead. <br>
Secondly, there is a large white arrow pointing to the - lead. <br>
Install flush with the PCB and fold it over so it lays between the .1uF cap and the voltage regulator.<br>
Then bend the two leads slightly apart from one another. <br>
Turn the board over and solder onto the PCB. Cut the excess lead on the capacitor.<br>
<br>
#### Step 6: Install the Raspberry Pi Pico board<br>
![pico](https://github.com/Retrotink/Apple-II-VGA/assets/121696513/698e874b-df7a-4ea0-a0c4-bccfb4054d1c)
<br>
<br>
#### CAUTION: Verify correct orientation before soldering down the Rasperry Pi Pico!<br>
Place the two 20 pin stand offs onto the board.<br>
Then place the Pico onto the stand offs and make sure everything fits flush.<br>
The Pico should be facing with the USB connector towards the VGA connector location.<br>
Solder the 40 pins onto the Pico then hold down the Pico, flip the board and solder the pins to the PCB<br>
<br>
#### Step 7: Install the VGA connector<br>
![vga](https://github.com/Retrotink/PockeTerm-II/assets/121696513/09b62c6e-56cd-4fdc-ab0c-45e3034e3894)

The VGA connector has 3 rows of pins. <br>
Insert flush with PCB, turn and solder the inside row first, followed by the outer 2 rows. <br>
Check your work, and then solder the support tabs down.<br>
<br>
#### Step 8: Install the 74LVC245 Buffer IC's into the sockets<br>
You will need to pin the pins slightly inwards to align with the sockets.<br>
#### CAUTION: Make sure all the IC's are facing towards the Voltage Regulator.<br>
Check for bent pins. Check for missing solder points<br>
<br>
#### Solderfest 202/// all Pico chips are preprogrammed for the apple //e and will work on the apple ][ plus<br>
<br>
If you wish to program or update:<br>
1. Press and hold the BOOTSEL button on the Pico while plugging into PC<br>
2. A drive will appear on the PC called RPI-RPI2. Simply drag the *.UF2 firmware file to the RPI drive. <br>
3. The RPI drive will then disappear<br>
4. Remove the USB cable place the Apple ][ VGA card in your Apple ][
<br>


## Credits and license

* **Card design:** Mark Aikens' [AppleII-VGA](https://github.com/markadev/AppleII-VGA),
  laid out as a through-hole kit by Briel Computers / Retrotink
  ([original repo](https://github.com/Retrotink/Apple-II-VGA)).
* **Z80 Applicard emulation and bus code:** David Kuder's
  [V2 Retro Computing Analog firmware](https://github.com/V2RetroComputing/analog-firmware)
  (MIT), which builds on Mark Aikens' work.
* **FAT filesystem:** [FatFs](http://elm-chan.org/fsw/ff/) by ChaN.
* **This fork:** Briel board support, the microSD ProDOS hard disk, slot ROM,
  disk manager and the hardware mods, by DashOfBlum.

This repository is GPLv3 (see [LICENSE](LICENSE)). The imported firmware keeps its
own MIT license in [Firmware/src/LICENSE](Firmware/src/LICENSE), and FatFs keeps its
license in [Firmware/src/hdd/fatfs/LICENSE.txt](Firmware/src/hdd/fatfs/LICENSE.txt).

## Build and modify at your own risk
