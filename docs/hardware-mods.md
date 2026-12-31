# Hardware mods for the Z80 + hard disk firmware

The `briel-z80-hdd.uf2` firmware runs on an unmodified card, but you only get
the **Z80 Applicard** that way. The **ProDOS hard disk** needs two small mods:

| Feature | Needs |
|---|---|
| Z80 Applicard (CP/M) | nothing, works on a stock card |
| Hard disk: boot ROM / ProDOS driver | Mod 1: /IOSEL bodge |
| Hard disk: storage | Mod 2: microSD breakout |
| Choosing the mode with a switch (optional) | a toggle switch in place of the VGA connector |

Do both mods with the card **out of the computer** and the USB cable
**unplugged**. Check every joint with a meter before powering up.

---

## ⚠️ First: never connect USB while the card is in a powered Apple II

On this board the Pico's VSYS pin is fed from the 3.3 V LM3940 regulator.
Plugging a normal USB cable into the Pico while the Apple is on pushes about
4.7 V from the USB port back onto the 3.3 V rail. That rail feeds the
74LVC245 buffers, which then drive Pico GPIOs above their rating.

* Flash firmware with the card **removed** from the Apple (as before).
* If you want to use USB while the card is installed (the Z80 firmware
  exposes a USB serial port), use a **data-only cable** or an inline
  **USB power blocker** that cuts VBUS.

---

## Mod 1: /IOSEL bodge (slot ROM)

### Why
The Apple II tells a card "someone is reading your ROM at $Cn00-$CnFF" with
the **/IOSEL** signal on edge-connector pin 1. This board only wires
**/DEVSEL** (pin 41, the 16 I/O registers at $C0n0-$C0nF) to the Pico (GP8).
Without /IOSEL the card can't present a boot ROM, so ProDOS can't find the
hard disk.

The fix is to combine the two signals with two Schottky diodes ("wired-AND",
active low). GP8 then goes low for either one, which is what the V2 Analog's
PAL does. The diodes also stop the 5 V Apple signals from reaching the Pico
pin.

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

### Parts
* 2 × small-signal **Schottky** diodes: BAT85, BAT43, BAT42 or 1N5711.
  **Do not use 1N4148/1N914.** Their ~0.7 V drop leaves the low level too
  close to the Pico's 0.8 V threshold.
* 1 × **4.7 kΩ** resistor (replaces R18). The 10 K original makes the
  signal rise too slowly once the diodes add capacitance.
* A short piece of thin insulated wire (30 AWG wire-wrap is ideal).

### Steps
1. **Identify R11's pads.** R11 is the 1 K resistor between /DEVSEL and the
   Pico. With a meter, find which R11 pad beeps to **edge pin 41**. The
   other pad beeps to **Pico pin 11** (GP8) and to one end of R18.
2. **Remove R11.** Fit **D1** in its holes with the **band (cathode) on the
   pin-41 pad** and the anode on the Pico/R18 pad.
3. **Replace R18** (10 K) with **4.7 K**.
4. **Find edge pin 1.** Pins 1-25 are on the component side and 26-50 on
   the solder side.
   * Pin 25 (+5 V) is the component-side finger with the heavy trace to the
     LM3940's input pin. Confirm this with the meter.
   * **Pin 1 is the finger at the opposite end of the component side.** It
     has no trace on this board.
5. **Fit D2.** Solder D2's **anode** to the Pico side of D1 (the
   R18/GP8 pad). Run the wire from D2's **cathode** (band) to pin 1.
   * Solder the wire to the very top of the pin-1 finger, right where it
     meets the board, away from the area that touches the slot contacts.
     Keep the joint flat.
   * Alternatively, use any via or trace that already reaches pin 1 if your
     board revision has one.
   * Glue or tape the wire down so it can't snag in the slot.
6. **Check with a meter** (card out of the Apple):
   * Pin 1 → Pico pin 11 and pin 41 → Pico pin 11 should each read as a
     diode (around 0.2-0.3 V on diode test with the red probe on Pico pin
     11). They should read open in reverse.
   * Pin 1 must **not** be shorted to pin 41, to +5 V or to GND.

### Verify in the Apple
With `briel-z80-hdd.uf2` flashed, the card in **slot 7**, and no SD card
fitted yet, enter the monitor (`CALL -151`) and type `C700.C707`. You should
see:

```
C700- A2 20 A0 00 A2 03 A2 00
```

That's the boot ROM. Without the bodge you get floating-bus garbage instead.
With no SD card the //e will skip the card and boot the next slot down.

---

## Mod 2: microSD card breakout (storage)

In the Z80/HDD firmware the VGA output pins are free, so the SD card goes on
four of them (SPI1):

| SD breakout pin | Pico pin (physical) | GPIO | VGA use on this board |
|---|---|---|---|
| **DO / MISO** | pin 34 | GP28 | HSYNC |
| **DI / MOSI** | pin 32 | GP27 | VSYNC |
| **CLK / SCK** | pin 19 | GP14 | Blue (2 K resistor) |
| **CS** | pin 22 | GP17 | Green (2 K resistor) |
| **3V3** | pin 36 | 3V3 out | not connected on this board |
| **GND** | pin 23 (or 38) | GND | |

* Solder thin wires to the **tops of the Pico's pins**. Don't use the far
  side of the VGA resistors.
* Use a **3.3 V microSD breakout**, for example a bare "3V only" breakout,
  or one whose regulator and level shifter work from 3.3 V such as
  Adafruit 254.
  * The common blue "Micro SD Card Module" boards have an AMS1117 regulator
    that needs **5 V** on VCC. Fed 3.3 V, they give the card only about
    2.2 V. If you use one of those, power its VCC from the Apple's +5 V
    (the LM3940's input pin) instead of the Pico's 3V3.
* Mount the breakout so the card slot is reachable when the computer's lid
  is off, or run a short ribbon to the back panel.
* **Leave the VGA monitor unplugged** in this mode. Two of the SD signals
  also appear on the VGA connector.
* If you go back to the VGA firmware (`applevgae.uf2`), unplug the SD card
  first. The VGA signals would toggle its pins.

### Preparing the card
* Format it **FAT32** (or exFAT).
* Create a folder named `A2` in the root.
* Put **ProDOS-order** images in it:
  * `A2/HDD1.PO`: drive 1, the boot volume. `.HDV` and ProDOS-order
    `.2MG` also work (`A2/HDD1.HDV`, `A2/HDD1.2MG`).
  * `A2/HDD2.PO` ... `A2/HDD8.PO`: drives 2-8 (optional). Drives 3-8
    are SmartPort-only; see [z80-hdd-firmware.md](z80-hdd-firmware.md#using-the-hard-disk).
  * Each image can be up to 32 MB, which is ProDOS's limit (65,535 blocks).
* The easiest way to pick images is the built-in **disk manager**
  (`CALL 50953` for slot 7, see [z80-hdd-firmware.md](z80-hdd-firmware.md)).
  It writes `A2/CONFIG.TXT` for you. You can also create that file by hand:
  ```
  HDD1=/A2/Total Replay.hdv
  HDD2=/A2/Work.po
  HDD3=
  ```
  A line like `HDD3=` with nothing after it leaves that drive empty. If
  there's no line for a drive, the default `A2/HDDn.PO`/`.HDV`/`.2MG` name
  is used. The disk manager writes a line for each of the 8 drives.
* To protect an image from writes, set its read-only attribute on the PC.
* DOS 3.3-order `.dsk` floppy images are **not** supported. This is a
  block device, like a real hard disk.

A blank ProDOS volume can be created with CiderPress II. A good first test is
a 32 MB ProDOS image with ProDOS 2.4.x and BASIC.SYSTEM on it.

---

## Optional: mode switch on the back of the Apple

A 3-position toggle switch on the Apple's back panel picks what the card
does. It replaces the VGA connector, which this firmware doesn't use: the
switch goes on the connector's old pin 1 pad, the VGA red line.

| Position | Mode | What the Apple sees |
|---|---|---|
| **1** | Disabled | An empty slot. No Applicard, no boot ROM, no hard disk |
| **2** | Z80 only | The Applicard and its USB serial port. No boot ROM; the SD card is left alone |
| **3** | Z80 + hard disk | Everything. This is also the mode with **no switch** fitted |

* The switch is read **once, at power-on**. To change modes, set the switch
  and then turn the Apple on, or off and on again. Ctrl-Reset doesn't
  re-read it.

### Parts
* A **3-position toggle switch**:
  * **ON-ON-ON** (SP3T): the three positions are modes 1, 2 and 3 in order.
  * **ON-OFF-ON** (the common kind): the centre (off) position is mode 3,
    and the two ends are modes 1 and 2. For example: up = disabled,
    centre = normal, down = Z80 only.
* One **4.7 kΩ** resistor. Anything from about 2.2 kΩ to 10 kΩ works.
* Two thin wires, long enough to reach the back panel. Twist them together.

### Removing the VGA connector
Desolder the DB15 connector: 15 pins plus its two mounting tabs. Desoldering
braid or a solder sucker works; heat the tabs well, since they're thick.
That leaves the pads free:

* **Pin 1 pad:** the red line, where R3 (510 Ω), R6 (1 kΩ) and R13 (2 kΩ)
  meet. On the connector footprint pins 1-5 are the first row; pin 1 is at
  the end of that row.
* **Ground:** the pads for pins **5, 6, 7, 8 and 10** are all ground. Use any
  of them.

Confirm both with a meter before soldering:
* The pin 1 pad should read about 510 Ω to Pico pin 29, 1 kΩ to pin 27 and
  2 kΩ to pin 26.
* The ground pad should beep to a Pico GND pin (e.g. pin 38).

Removing the connector also takes the SD card's signals (which share the
HSYNC, VSYNC, green and blue lines) off the back panel.

### Wiring

```
 pin 1 pad (red) ----- switch common
                          |
            position 1 ---+--------------------- ground pad
            position 2 ---+---[ 4.7K ]---------- ground pad
            position 3 ---+  (not connected)
```

With an ON-OFF-ON toggle, wire one end terminal straight to ground and the
other end through the 4.7 kΩ resistor; the centre position is then
"not connected". Put the resistor at the switch end, and insulate it with
heat-shrink.

Check the switch with a meter **before** soldering its two wires to the
card. Between the wire for pin 1 and the ground wire you should read:

| Position | Reading |
|---|---|
| 1 | 0 Ω |
| 2 | 4.7 kΩ |
| 3 | open |

Once it's on the card, readings in position 3 also go through the card's
resistors into the unpowered Pico, so they aren't meaningful.

**If you keep the VGA connector**, the same circuit works as a plug-in box:
a VGA (HD15) male plug with the switch between its pin 1 and pin 5. A VGA
monitor plugged in reads as position 1.

### Things to know
* Don't use the original VGA firmware with the switch fitted. There, pin 1
  is the red video output, and position 1 would short it. The card's 510 Ω
  resistor limits the current, but it's still a fault condition.

How it works: VGA pin 1 joins three Pico pins through the card's video
resistors: GP22 (510 Ω), GP21 (1 kΩ) and GP20 (2 kΩ). At power-on the
firmware tries GP22 with a weak internal pull-up, then with GP21 driving
high. Open, 4.7 kΩ and a short each give a different pair of readings. In
the disabled mode it never starts the bus interface, and it holds all three
bus buffers switched off.
