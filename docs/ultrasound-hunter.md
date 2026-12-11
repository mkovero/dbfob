# Parked idea: ultrasound hunter mode

**Status: step 1 done (2026-12-10): 20–65 kHz usable at a 4.5 MHz mic clock (core at 72 MHz); 80 kHz is not, with this mic.** **Hunter mode works on board 1 (2026-12-10):** the owner finds sources with it. Settled settings: a baseline measured for 0.8 s at start, first LED 3 dB above it, 3 dB per LED, smoothed over 0.4 s. Next to an ultrasonic cleaner it fills the bar, as it should, and recovers once the cleaner is off. **In the field (2026-12-11):** around the house it led straight to two loud sources, a desktop PC (most likely its power supply) and a laptop's USB-C charger, and pinpointed each by moving the fob around them. To be checked again in the case (its opening changes what reaches the mic, more so for ultrasound); see [firmware/README.md](../firmware/README.md#rev-b-b1-port). Parked 2026-12-01; picked up while the overnight runs wait for the case. `make flash ULTRA=1 PRINTF=debug` in `firmware/b1` captures the mic's raw bits at 3 and 1.5 MHz, and `firmware/tools/ultra_spectrum.py` turns them into band levels and a spectrum (checked on a synthetic sigma-delta stream: a −40 dBFS tone at 40 kHz reads −40 dBFS).

## The idea

A mode that shows on the LED bar how much sound there is above human hearing, so that one can walk around the house and find devices that are loud to a cat but silent to people: switching supplies, LED drivers, chargers, pest repellers, some motion sensors. More LEDs means stronger, so the level rises as the fob nears the source. It is a relative indicator, not a meter: no calibration and no number.

## How it would work on B1

- A gesture switches it on. It runs continuously, updates the bar about five times a second, and ends with a click or a timeout.
- Mic clock at 3 MHz (SPI prescaler 8; the SPH0655LM4H-1 allows up to 4.8 MHz) and less decimation, to about 190 kS/s. That covers up to about 90 kHz.
- A high-pass at 18 to 20 kHz. At 15 kHz ordinary hiss, cymbals, keys and "s" sounds would light it.
- The level above the mic's own floor in that band goes to 0 to 4 LEDs, about 10 dB each.
- No A-weighting, so the filter chain can be simpler than the meter's.

## First capture (2026-12-10)

One B1 board (`ULTRA=1`), set 1 in the owner's lap in a quiet room, set 2 close to a source (type not recorded). 2 kHz bands, mean of two 3 MHz captures, dBFS (about +131 for dB SPL; above 20 kHz uncalibrated):

| Band | Quiet | Source | Difference |
|---|---|---|---|
| 14–18 kHz | −108 | −97 | +11 |
| 20–24 kHz | −100 | −83 | +16 |
| 24–30 kHz | −97 | −80 | +16 |
| 30–40 kHz | −107 | −89 | +20 |
| 40–46 kHz | −103 | −99 | +5 |
| 46–60 kHz | −92 → −76 | the same | 0 |

![spectrum, quiet and source](ultrasound-first.svg)

- **The mic hears 20–40 kHz well enough.** The source stands 15–21 dB above the quiet floor there.
- **Above about 45 kHz the floor rises steeply** (the mic's modulator noise at a 3 MHz clock) and swamps the source. 80 kHz is out of reach with this mic and clock.
- **At 1.5 MHz (the meter's clock) the floor is already −62 dBFS at 25–35 kHz:** hunter mode needs the 3 MHz clock.
- **The LEDs do not show.** With all four at half duty the band levels are the same as with them off, and no 24 kHz line stands out. The PWM can stay as it is.
- **The quiet room's level is real sound, not the mic's noise** (2026-12-10): in hunter mode, green (−87 dBFS) stayed lit in the owner's quiet room and went off with the mic port blocked. So the mic's own floor lies below that, and the room has some ultrasound of its own.
- The quiet floor has a broad bump at 22–28 kHz (about 10 dB over 32–40 kHz). Room sound, a mic or port resonance, or the board: not yet known.

## Second capture: 4.5 MHz (2026-12-10)

Core at 72 MHz during each capture only (72 / 16 = 4.5 MHz; the mic allows 4.8), the normal firmware stays at 24 MHz. Same board, set 1 quiet, set 2 the same source as before. 4 kHz bands, mean of two captures, dBFS:

| Band | Quiet, 3 MHz | Quiet, 4.5 MHz | Source, 4.5 MHz | Source over quiet |
|---|---|---|---|---|
| 20–40 kHz | −92 to −107 | −93 to −107 | −78 to −88 | +13 to +23 |
| 40–56 kHz | −81 (45–55) | −100 to −107 | −92 to −96 | +8 to +12 |
| 56–64 kHz | −67 (55–65) | −99 | −86 to −90 | +9 to +13 |
| 64–68 kHz | −51 (65–80) | −100 | −93 | +6 |
| 68–80 kHz | | −95 to −85 | the same | 0 |
| 80–100 kHz | −32 | −82 to −68 | the same | 0 |

![spectrum at 4.5 MHz, quiet and source](ultrasound-4m5.svg)

- **4.5 MHz moves the noise rise from about 45 to about 68 kHz.** The source, invisible above 45 kHz at 3 MHz, shows 8 to 13 dB over the quiet floor up to 64 kHz.
- **80 kHz is out of reach with this mic.** Above 68 kHz the floor climbs again: at 76–80 kHz it is 22 dB above the 32–44 kHz floor, at 4.5 MHz. 4.8 MHz, the mic's limit, would gain only 7 % (and needs a core clock the PLL cannot make with a /16 divider). A source would have to be very loud up there to show. For 80 kHz a mic specified for it is the answer (see the end).
- **The LEDs still do not show,** now with their PWM at 72 kHz.
- **The clock switch works:** core to 72 MHz and back around each capture, printing and the rest unaffected.

So hunter mode runs at 72 MHz with a 4.5 MHz mic clock, and its band is about 20 to 65 kHz.

## Proposed use (owner, 2026-12-09) and its catches

Owner's proposal: a gesture turns hunter mode on, any press returns to normal mode, and the bar shows the ultrasound level against a zero point. Catches:

- **Gesture.** A long press acts at 2 s while still held (starts or stops the dosimeter), so a double long press would start a run on its first half. Click then hold (one click, then press and hold 2 s) is free and cannot be mistaken for it.
- **Zero point.** One taken when the mode starts becomes wrong if it starts next to the source: that source then reads zero. Better a fixed floor, the mic's own noise in the band (from step 1), with the bar in steps above it. If boards differ, the floor can be the lowest level seen since the mode started instead, which only ever falls.
- **The fob's own ultrasound.** The LED PWM runs at 24 kHz, in the band, and the boost converter switches too. The capture's third shot (all LEDs at half duty) shows whether the bar would read itself. If it does: PWM above 100 kHz (at 24 MHz that leaves 240 steps, too coarse for the dark-room minimum), or blank the LEDs during each short measurement.
- **During a dosimeter run.** Starting hunter mode stops the run, as a long press would (owner, 2026-12-09): the log gets its end mark and the result stays readable from the tag.
- **Timeout.** About 15 mA while on: end by itself after a few minutes.
- **Direction.** The mic hears through a port in the board, so the side with the port faces the source.

## What is not known

1. **The mic's noise floor above 20 kHz.** A PDM mic's noise rises steeply above the audio band. This decides how faint a source the mode can find. The datasheet specifies the mic to 20 kHz only.
2. **The response above 20 kHz.** The mic and its 0.6 mm port through the 1.6 mm board each have a resonance somewhere in the tens of kHz. A source at one frequency may show two LEDs more than an equally loud one at another. That is fine for finding one device, wrong for comparing two. A case will change it again.
3. **80 kHz.** Needs the 4.8 MHz clock, and the sensitivity there is unknown.
4. **CPU.** The meter's filter takes 45 % of 24 MHz at 1.5 MHz. Twice the bit rate needs a cheaper filter or 48 MHz.

Known and acceptable: about 15 mA while on; ultrasound is directional and reflects off hard walls, so the fob has to be pointed and swept; a hand over the port blocks it; keys, a running tap and crumpled foil light it, rightly.

## First step

Port rev A's raw capture (`raw_dump` in `firmware/dbfob.c`, read by `tools/floor_spectrum.py`) to B1 at 3 MHz and look at the spectrum on the PC, in a quiet room and next to a known source such as a phone charger. That answers points 1 and 2 with data. If the floor is usable, the LED mode is about 100 lines.

## If the question is only "is my house loud for the cat"

A mic made for it answers that better: the Knowles SPH0641LU4H-1 is specified to 80 kHz, and a USB ultrasonic mic or a bat detector gives a real spectrum. A phone cannot (it cuts off at about 20 kHz).
