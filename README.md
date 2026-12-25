# Aprecio: AprecID, RS232 tester, scope, logger and DMM for the DST-210

Aprecio is not just alternative firmware for the DST-210. It is a tool for identifying and
diagnosing buses and electrical signals, built on the hardware of a handheld oscilloscope.

I wrote it for the FNIRSI DST-210 (oscilloscope, multimeter and signal generator in one). Touch a
wire and **AprecID** tells what it is; the **RS232 Tester** reads the line bit by bit; the
**scope**, the **Logger** and the **DMM** measure it. It also plays a game. The same sources build
for the FNIRSI DSO-510 (see *The DSO-510*).

> **Use at your own risk.** Aprecio is an alternative firmware, a hobby project not affiliated
> with or endorsed by FNIRSI. It comes with no warranty of any kind, and I accept no liability for
> any damage to your unit, to what you connect it to, or for anything that follows from its
> readings.

Touch a wire with the probe and **AprecID** tells what it is: GND, a supply rail, an RS232 or TTL
serial line with its speed and frame, Modbus RTU, RS485, CAN, I2C, LIN, PWM. A serial line is read
**directly through the oscilloscope input**, without a USART or a MAX3232. The **RS232 Tester**
then shows the waveform with the characters under the bits they were read from, the line's
electrical health, and the data in hex and ASCII. The **scope** triggers and captures; the
**Logger** draws the multimeter and the probe side by side for a minute; the **DMM** shows the
multimeter as a bench meter does.

APRE-210 runs **next to the FNIRSI firmware**, which stays as it is. Held at power-on, RUN starts
APRE-210. Without it, the unit starts the FNIRSI firmware as before.

![APRE-210 v0.88 on the DMM theme: the menu and the mascot, AprecID on an RS232 sensor line, the tester, the Logger, Settings with the generator turned on, AprecID and the scope on it, the DMM on VDC, VAC, Hz and temperature, Wave Raid](docs/demo.gif)

The same as a video: [`docs/demo.mp4`](docs/demo.mp4). All the screens on one page:

![The screens of APRE-210 v0.88](docs/poster.png)

> **Note:** this is [APRE-210](https://github.com/zeromem0/apre-210) and
> [APRE-510](https://github.com/zeromem0/apre-510) in one source, from version 0.50 on: what is
> made for one unit goes to the other at once. Its beginnings go back to David's
> [dso152-breakout](https://github.com/davidgiven/dso152-breakout).

## Is it safe?

- **The official firmware stays.** APRE-210 is added next to it; the unit starts the FNIRSI
  firmware as before, and APRE-210 only when RUN is held at power-on.
- **The FNIRSI bootloader is never touched**, neither by the update file nor by APRE-210, and the
  update itself is FNIRSI's own (MODE held as it starts). So the unit can always be put back: the
  same steps with the original FNIRSI file.
- **The calibration is never touched**: neither the scope's settings page nor the multimeter
  chip's. APRE-210 only reads the scope's calibration, and sends the multimeter only what the
  FNIRSI firmware sends for the knob and for AC/DC, never the command that puts the chip in
  calibration.
- **What it has been tried on:** FNIRSI applications V0.1.0 (up to v1.06) and V0.2.0 (v1.07), on a
  unit with board `DST_210_V1.1` and 1 MB of flash, updated with new versions many times over. The
  ready-made file also updates the FNIRSI application to V0.2.0. If yours is newer than V0.2.0, do
  not put this file on it. Keep the original FNIRSI `.zip`: it is the way back.
- **It is not a calibrated instrument.** AprecID, the scope, the Logger and the DMM are for
  finding your way, not for measurements that matter: check those with a calibrated meter. The
  input limits of the DST-210 stay as FNIRSI gives them, and the multimeter's CAT ratings are the
  hardware's: Aprecio adds no protection.

## What it does

- **AprecID** (first in the menu): what is on the probe.
  - Steady levels: GND, 3.3V, 5V, 12V, 24V, RS232 at rest.
  - Serial lines: RS232 or TTL, at the standard speeds from 1200 to 115200 baud (9600 tried
    first), the frame (7 or 8 data bits, parity, stop bits), how many frames fitted, and the text
    read. MODE shows the last five characters in boxes (CR and LF in green), the waveform, or the
    last messages a line each, with the time between them.
  - An RS232 line at rest is waited on for up to a minute, so a device that sends a message only
    now and then is still read.
  - Modbus RTU, RS485 (A and B wires), CAN (H and L), I2C (SCL), LIN, PWM, each with details on
    AUTO.
  - **One wire at a time.** The DST-210 and the DSO-510 are single-channel scopes, so a bus that
    needs two or more wires together is only recognised wire by wire: a CAN wire is told as CAN_H
    or CAN_L by its levels against ground, with its bit rate and a check for bit stuffing, but H
    and L are not seen together and frames (ID, data, CRC) are not decoded; on I2C, SCL is found
    with its clock, not the traffic. AprecID measures edges at 2 MS/s: 8 samples a bit for CAN at
    250 kbit/s, 4 at 500 kbit/s, only 2 at 1 Mbit/s, too few to trust. CAN was checked on recorded
    captures (125 kbit/s), not yet on a live bus. AprecID tells which wire is in the hand and roughly how
    fast it runs; it does not replace a bus adapter or a logic analyser.
  - **Hands-off** (Settings): the line is watched and recognised again when it changes, with a
    beep at each result.
- **RS232 Tester** (and **9600 8N1**, the tester held at that speed and frame):
  - RS232 or TTL levels; 9600 or 19200, or speed and frame worked out from the line up to 115200
    baud, and then locked if wanted (`L`).
  - Views: protocol (the waveform with the decoded characters under it), single character (one
    frame bit by bit), bus health (levels, bit rate, rise and fall, jitter against the EIA-232
    limits), large, hex, characters (a line for each message, with the time since the one before).
  - **SNAP** waits for the first start bit and keeps the message.
- **Logger:** two channels over 60 seconds.
  - The **multimeter**, as its own display shows it: the knob on V (4 decimals, mV included), on
    mA or on A (the chip ranges by itself between µA, mA and A).
  - The **scope input as a DC voltmeter**: DC coupling, the mean of 20 ms blocks (one period of
    50 Hz mains, so the hum averages out), five readings a second, the range picked by itself from
    ±2.5 V to ±50 V.
  - Two views (AUTO): a **60 s recording** started with RUN, and **live**, the last 60 s sliding
    to the left with the newest reading at the right edge, scaled to what it shows.
  - Four layouts (▼ ▲): the two graphs one over the other, both traces in one graph (the scope's
    scale on the right), the multimeter alone, the scope alone. Each with its big value, min, max
    and mean.
  - The multimeter is isolated, so it can sit in series with a load while the probe measures the
    voltage across it.
- **Scope** (*Oscilloscope* in the menu, or MODE from the Logger): the waveform from 1 µs to 100 ms a
  division, 12 mV to 12.5 V a division, AC or DC coupling.
  - A hardware trigger, on the rising or the falling edge, its level following the signal.
  - **Autoset** finds the range, the level and the time base for two to five periods; with nothing on
    the input it says so (*Auto*, no frequency) instead of enlarging the noise. On the DSO-510, whose
    input is noisier, it leaves out signals under about 11 mV peak to peak.
  - On the screen: zero volts marked, the trigger's level in volts, the frequency, and one line with
    peak to peak, maximum, minimum and mean.
  - OK takes a **single capture** of up to 64 000 samples, 10 % of them before the trigger, which can
    then be scrolled and zoomed on the unit. On the [apre page](https://zeromem0.github.io/apre/) the
    running captures show in the Waveform view, and a single capture is fetched whole (64 000 samples
    in about 0.4 s), to be zoomed, measured and saved as CSV.
  - It is an 8-bit scope: on a 3 V battery it read within 2 % of the unit's own multimeter on the
    range autoset picks. For an exact DC voltage there is the DMM.
- **DMM** (in the menu, or MODE from the scope): the multimeter as a bench meter shows it.
  - The reading large, with its 19 999 counts and its unit as a meter writes it: VDC, mVAC, ADC,
    µA, Ω, kΩ, nF, µF, Hz, kHz, °C, for every position of the knob, as the FNIRSI firmware picks it.
  - AC or DC on V, mA and A (OK, as on the FNIRSI firmware); on AC the frequency under the
    reading.
  - A bar over the range, from the middle on DC; a bolt from 30 V AC or 60 V DC.
  - Max, average and min since the knob or AC/DC last changed, each with when it came; RUN holds
    the display.
  - The chip's true-RMS bandwidth is limited: a 1 kHz sine or triangle reads right, a 1 kHz square
    about 6 % low (1.41 V AC for 1.50 V). Its frequency input counts a signal that swings around zero
    (mains hum reads 50.0 Hz), not a small one-sided square.
- **Wave Raid**, a game: a ship flies over a land that is a signal going by (DC, sine, pulse
  trains, UART frames, noise, triangle, ringing, PWM), named on the top bar as a scope would name
  it. Bomb the chips and aerials on the signal, shoot the glitches that fly, or let the autopilot
  fly.
- **Generator** (a row in Settings): a fixed wave on the generator output, about 0 to 2.7 V: a sine, a
  square or a triangle at 1 kHz, or a sine at 50 Hz. It stays on in the other apps, so the probe can
  look at it in the scope. *Off* holds the output at 0 V. The FNIRSI generator, with its other waves
  and settings, is in the FNIRSI firmware as before.
- **Wi-Fi** (DST-210): in the works, through an ESP32-C3 added inside; without it the Wi-Fi row in
  Settings does nothing.
- **Settings**, kept in flash: colour theme (thirteen, among them *DMM*: pale blue-grey,
  anthracite, burgundy, and *Vintage*: an old panel meter's cream, sage green and red), auto off (off, 10 or 30 minutes), hands-off, what it starts on (AprecID,
  the menu, a demo on made-up lines, the Logger, the game or the DMM), the generator, and erasing the
  tester's buffer.
- **USB:** the instrument's own USB socket is a serial port (USB CDC). The results go to the
  [apre page](https://zeromem0.github.io/apre/) in a browser, or to the apre Android app. Over the
  same port a PC can take a picture of the screen (`screen`), press the buttons (`key`), open an
  app (`app`) and change the theme (`theme`).

Zero volts on each range comes from the unit's own FNIRSI calibration. APRE-210 reads it from flash
and never writes there, except its own settings page at the very end of the flash.

## Connecting

- **Probe tip** on the line (TX or RX), **probe ground** on its signal ground. Probe switch on
  ×1.
- AprecID, the Logger and the scope's autoset choose the range themselves. In the tester, R8 (5 V
  a division) suits RS232 levels and R5–R6 suit TTL; ◄ ► change it.
- For the Logger and the DMM, the multimeter's leads as for the FNIRSI firmware: across for V, in
  series for mA and A.

## Buttons

OK is ENTER on the case.

| Button | Press | What it does |
|---|---|---|
| RUN + POWER | at power-on | Starts APRE-210. POWER alone starts the FNIRSI firmware. |
| POWER | held 2 s | Switches the unit off, from anywhere in APRE-210 |
| OK | held | Back to the menu, from AprecID, the tester, the Logger, the scope and the DMM |
| ▲ ▼, OK or RUN | short | Menu: AprecID, RS232 Tester, 9600 8N1, Oscilloscope, Logger, DMM, Wave Raid, Settings |
| AUTO | held | Menu: About |

In **AprecID**: RUN looks again; MODE goes through the characters in boxes, the waveform and the
messages a line each; AUTO shows the details, where there are any; ▼ opens bus health; OK opens
the tester, on the line just found.

In the **RS232 Tester**:

| Button | Press | What it does |
|---|---|---|
| RUN | short | `RUN` → `HOLD` → capture (`WAIT`, then `SNAP`, then `WAIT` again by itself); in `WAIT`, back to `RUN` |
| MODE | short | View: protocol → single character → bus health → large → hex → characters; opened from AprecID, after the last view back to AprecID |
| MODE | held | In `WAIT` only: a simulated message, received as if from the line |
| ◄ ► | short | Range down / up |
| ▲ ▼ | short | Sample rate up / down: 100 k, 250 k, 500 k, 1.25 M, 2 M samples/s |
| AUTO | short | Speed: 9600 → 19200 → worked out from the line (`A` in the bar) → locked on what `A` found (`L`) |
| OK | short | RS232 ↔ TTL |
| POWER | short | Learn the speed and the frame again |

In the **Logger**: RUN starts a recording (live: holds the graph); AUTO changes between the
recording and live; ▼ ▲ change the layout; MODE goes to the scope.

In the **scope**:

| Button | Running | Stopped (a capture on the screen) |
|---|---|---|
| ◄ ► | Time per division, 1 µs … 100 ms | Scroll by one division |
| ▲ ▼ | Volts per division | Zoom in / out |
| RUN | Stop | Run |
| OK short | Single capture on the next trigger | New single capture |
| AUTO | Autoset (range, level, time base); held: rising / falling edge | — |
| POWER short | AC / DC coupling | — |
| MODE | The DMM | The DMM |

The top bar, left to right: the state (*Trig* on an edge, *Auto* without one, *WAIT* for a single,
*STOP*), the time and the volts of a division, the coupling, the edge and the level of the trigger,
the frequency. The unbroken line marked *0V* is zero volts; the arrow on the right is the level.
Along the bottom: peak to peak, maximum, minimum and mean; `>` before one means the signal goes off the
range.

In the **DMM**: OK switches AC and DC (V, mA, A); RUN holds the display; AUTO starts max, average
and min again; MODE goes to the Logger.

In **Wave Raid**: the arrows fly; RUN fires (held, again and again); OK drops a bomb; AUTO turns
the autopilot on and off (an arrow takes over), held pauses; MODE back to the menu.

In **Settings**, ▲ ▼ choose the row and ◄ ► change the value; OK, RUN or MODE save and return to
the menu. The Generator row works at once, before it is saved. On the Buffer row, AUTO held erases
the buffer.

## Installing through the FNIRSI update

The ready-made update file is
[`bin/DST210_V0.2.0_APRE-210_v1.07.bin`](bin/DST210_V0.2.0_APRE-210_v1.07.bin): the FNIRSI
application **V0.2.0** as FNIRSI publishes it (`APP_DST-210_V0.2.0_261104.bin`, in the firmware
`.zip` from FNIRSI), with APRE-210 after it and one word of it changed (see *Making the update
file*). This is the file that ran on the unit above.

1. Switch the unit off, with the USB cable **not** connected.
2. **Hold MODE and plug in the USB cable** (a **data** cable, from a Windows 10/11 PC). The unit
   goes straight to *Firmware Upgrade*, and a USB drive named *DST-210* appears. POWER is not
   needed. With the cable already connected and the unit running: hold MODE, hold POWER until the
   unit switches off, then release POWER.
3. Copy the update file into its `Upgrade file` folder (as Explorer copies it: drag and drop).
   The unit writes it and switches off.
4. **Hold RUN and switch it on:** APRE-210. Switched on normally, the unit starts the FNIRSI
   firmware.

**Going back:** the same steps with the FNIRSI file as it came. The FNIRSI bootloader and its
settings page with the calibration are never written by APRE-210 or by the update file.

## Making the update file

The FNIRSI firmware is FNIRSI's: the ready-made file above holds V0.2.0 as FNIRSI publishes it.
`tools/210/make_update.py` puts an FNIRSI application together with the tester into one file for
the FNIRSI USB update. It needs Python 3; nothing else.

After a build of your own (see *Building*):

```
python tools/210/make_update.py DST-210_Firmware_V0.2.0.zip
```

The same build goes after V0.1.0: give the script that `.zip` instead.

The result is in `update/`, under the same name as the FNIRSI file. Of the FNIRSI application only
one word changes: the address through which its start-up code jumps to its main program now
points to the tester. The tester checks RUN, then goes on to the FNIRSI program, or starts itself.
It is placed after the FNIRSI application, from `0x08075000`, and checks its own CRC at start
("ok" in its menu). It reaches past `0x08080000`, into the second bank of the 1 MB flash the
DST-210 has; the FNIRSI bootloader writes that bank too.

The script finds that jump in any version, checks the file, and tells whether the version is one
the tester has been tried with. If an FNIRSI application reaches past `0x08075000`, it stops and
gives the new address: set it in `platformio.ini` (`flash_offset` and `offset_address` under
`[b210]`), build again, and run the script again. A version that has not been tried is at your own
risk.

## The DSO-510

The same sources build APRE-510 for the FNIRSI DSO-510 (`pio run -e flash_510`; the board's
differences are under `BOARD_510`): the same menu without the DMM (the DSO-510 has no
multimeter), with the battery under the connector and a calibration output in Settings, besides the
generator. v1.07 runs on a DSO-510 next to FNIRSI V2.2.1. **Next to the FNIRSI firmware**, its update file is made from
the FNIRSI application (FNIRSI publishes V2.0.5 on its website) and a build of your own
(`pio run -e flash_510`):

```
python tools/510/make_update.py APP_DSO-510_V2.0.5_250114.bin
```

**On its own**, in the place of the FNIRSI application:
[`bin/APRE-510_v1.07s_solo.bin`](bin/APRE-510_v1.07s_solo.bin), ready to put on, no FNIRSI file needed;
this is the file that ran on a DSO-510. The unit then starts APRE-510 with the power key alone. **The
FNIRSI oscilloscope and its signal generator are gone** until an FNIRSI file goes back on (V2.0.5 from the FNIRSI website, with or without
APRE-510 next to it). Both go on as on the DST-210 (*Installing through the FNIRSI update*), the
drive being named *DSO-510*; neither touches the FNIRSI bootloader or the calibration page. More in
[apre-510](https://github.com/zeromem0/apre-510).

## Building

You need [PlatformIO](https://platformio.org/): the VS Code extension, or the command line
(`pip install platformio`). The platform (`ststm32@19.0.0`) and the library (Adafruit GFX 1.12.6)
are pinned in `platformio.ini` and are downloaded on the first build.

```
git clone https://github.com/zeromem0/aprecio.git
cd aprecio
pio run -e flash_210
```

The result is `.pio/build/flash_210/firmware.bin`, the tester alone, linked at `0x08075000`;
`tools/210/make_update.py` uses it by default. It cannot be uploaded with a debugger: the unit's
flash is read-protected, and the only way in is the FNIRSI update.

## Notes on the hardware

- **Processor:** an Artery AT32F403A (1 MB flash, Cortex-M4), treated by the build as an
  STM32F103VE. The clock (240 MHz from the 8 MHz crystal) and the USB clock (from the internal
  48 MHz oscillator, as in the FNIRSI firmware) are set by register in `src/hw/Probe.cpp`. The
  power is held on PA3.
- **Screen:** an ST7789V on the external memory bus (`src/hw/Lcd.cpp`).
- **Converter:** a 3PEAK 3PA1030, 8 bits read from PB0–PB7 by DMA, clocked by TMR4
  (`src/app/Acquire.cpp`).
- **Front end:** a relay (PC4), a 74HC4051 (PE4–PE6), DC coupling on PC5 and a PWM offset on PA7,
  switched as the FNIRSI firmware does (`src/app/Frontend.cpp`).
- **Trigger:** a comparator on PA0 (EXTI0), its threshold set by DAC2 on PA5; the frequency
  counted by TMR2 on PA0 and measured on the capture's own periods (`src/app/Scope.cpp`).
- **Generator:** DAC1 on PA4, fed by DMA2 channel 3 from a table of 100 values, timed by TMR5
  (`src/app/Gen.cpp`).
- **Multimeter:** an SDIC SD7501 on an isolated side powered through PB12, on USART1 at 9600 8N1;
  the knob is read by the processor (`src/app/Meter.cpp`; the DMM's model and view in
  `src/app/Dmm.cpp` and `src/app/MeterView.cpp`).
- **Keys:** MODE PB14, RUN PB15, AUTO PD12, ENTER PD13, ▲ PC6, ◄ PC7, ► PC8, ▼ PC9, POWER PA6
  (`src/app/Keys.h`).

Real RS232 lines have been recognised at 1200 through 115200 baud, 8N1, 8E1, 8O1 and 8N2, and
Modbus RTU at 9600 8E1, with the verdict over USB in about 3 to 4 seconds; checked again with v0.88 on
both units, and in part with v1.06 and v1.07.

## Licence

The sources are under the [MIT licence](LICENSE). It does not cover what is not mine: the FNIRSI
application inside `bin/DST210_V0.2.0_APRE-210_v1.07.bin`, the libraries the build downloads, and
the fonts the large digits and letters are drawn from (Alte DIN 1451 Mittelschrift, and the ohm sign
from Source Han Sans, SIL OFL), which keep their own terms.
