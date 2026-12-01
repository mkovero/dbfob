# Parked idea: ultrasound hunter mode

**Status: parked (2026-12-01). Nothing built or measured.** To pick up after the dosimeter runs on B1.

## The idea

A mode that shows on the LED bar how much sound there is above human hearing, so that one can walk around the house and find devices that are loud to a cat but silent to people: switching supplies, LED drivers, chargers, pest repellers, some motion sensors. More LEDs means stronger, so the level rises as the fob nears the source. It is a relative indicator, not a meter: no calibration and no number.

## How it would work on B1

- A gesture switches it on. It runs continuously, updates the bar about five times a second, and ends with a click or a timeout.
- Mic clock at 3 MHz (SPI prescaler 8; the SPH0655LM4H-1 allows up to 4.8 MHz) and less decimation, to about 190 kS/s. That covers up to about 90 kHz.
- A high-pass at 18 to 20 kHz. At 15 kHz ordinary hiss, cymbals, keys and "s" sounds would light it.
- The level above the mic's own floor in that band goes to 0 to 4 LEDs, about 10 dB each.
- No A-weighting, so the filter chain can be simpler than the meter's.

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
