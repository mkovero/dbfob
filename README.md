# dbfob

**A dirt-cheap keyfob that tells you how loud it is — and how long your ears can take it.**

Double-click the button, look at the colour. Green means you're fine. Red means leave.

dbfob is an open-hardware sound level indicator sized for a keyring. It exists because nobody pulls out a phone on a dark dance floor to run a sound level meter, but everybody can glance at an LED. It is meant to be cheap enough that a venue, a festival or a hearing-health campaign can hand them out at the door next to the free earplugs.

> **Disclaimer:** dbfob is a hobby project, not a calibrated sound level meter or a medical device. Its readings and dose estimates can be wrong, so don't rely on it to protect your hearing. Use your own judgement: if it feels loud, wear earplugs or step away. If you're worried about your hearing, see a professional.

## Status

**Rev A prototype: boards up and measuring. Calibration at loud levels is not done yet. Rev B (B1, an AAA stick with NFC) arrived 2026-11-26: the firmware port runs on it, the dose log opens on a phone with a tap, and its case is about to be printed.**

| Part | State |
|---|---|
| [Hardware](hardware/README.md) | 5 assembled boards from JLCPCB, arrived 2026-10-12. Three are running, with no assembly faults so far. Standby measures 8.2 µA ([bring-up log](hardware/README.md#bring-up-log)). |
| [Firmware](firmware/README.md) | Spot check and dosimeter both work: PDM capture, A-weighting, LAeq, dose, and a flash log of the last dosimeter run (40 % CPU, no overruns). At about 61 dBA it reads within 0.5 dB of a consumer meter. The quiet-room floor is about 48 dBA, which doesn't matter for the bands. |
| [Case](hardware/case/README.md) | Two-shell case, in SLA and FDM builds. The FDM build is printed; a fit check with a board is due this week. |
| [Rev B board B1](hardware/b1/README.md) | 5 assembled boards from JLCPCB, arrived 2026-11-26: a 10.5 × 78.5 mm stick with one AAA cell on the back, a boost converter, a CH32L103, a new mic and an NFC tag. Board 1 passes every block tested so far ([bring-up](hardware/b1/README.md#bring-up)): it runs and starts from 0.57 V, Standby is 19 µA at 1.5 V, the button wakes it, the mic hears, and a phone tap wakes it. The antenna needs a trim capacitor: with 22 or 27 pF five boards resonate at 13.3–14.0 MHz, and a Galaxy S22 and the newest iPhone read all the ones tried. Not done: the cell contacts (it has run from a bench supply only), supply ripple, the rest of boards 2–5. |
| [Rev B firmware](firmware/README.md#rev-b-b1-port) | The spot check, the dosimeter and a new ultrasound hunter mode run on board 1, uncalibrated. The dosimeter's log goes into the NFC tag as an address, so a phone tap opens [a page](https://fob.mui.fi/) that draws the night, with no app and even with the cell dead. A 12 h run ended in auto-off as it should; its log was lost to a button press, so a full night on the page is still to come. |
| [Rev B case](hardware/b1/case/README.md) | A round stick in three parts (front, back, cell door), all printing without supports. Drawn 2026-12-01, first print next. |

Next steps: print the rev B case, then in it: a full dosimeter night read from the tag, the cell contacts and the antenna with the cell in place, and the hunter mode again. Then calibrate at 85–105 dBA against a reference meter. See [Next](#next).

## How it works

1. Double-click the button. The fob wakes from standby. A single press, such as one in a pocket, is ignored.
2. A PDM MEMS microphone samples the room for 3 seconds. Meanwhile the LED bar fills up, so you know the press registered and when the answer is coming.
3. The firmware A-weights the signal and computes the equivalent continuous level (LAeq).
4. A four-LED bar shows two verdicts for 2 seconds: a steady LED for a bare ear and a blinking LED for ear plugs. See below.

The LEDs are deliberately dim, since clubs are dark, and they auto-dim using one LED as a light sensor. The light thresholds are not tuned yet. Each reading is also printed on a UART pad for calibration.

### Colour bands

The bands are **levels at the ear**, not safety guarantees. The times are the full daily allowance at that level under the NIOSH / EU occupational curve, `T = 8 h × 2^((85 − L)/3)`: 85 dBA for 8 hours, 3 dB exchange rate.

| Colour | At the ear (dBA) | Daily allowance at that level |
|---|---|---|
| Green | ≤ 83 | Below the 85 dBA / 8 h limit |
| Yellow | 84–90 | About 10 h down to 2.5 h |
| Orange | 91–96 | About 2 h down to 40 min |
| Red | ≥ 97 | Under about 30 min |

A 3-second spot reading describes the room right now, not your night. The allowance is for a whole day starting from zero, so anything you've already heard today uses part of it. Green means this level is below the limit, not that the whole night is safe.

### Two LEDs, two questions

Every reading answers two questions at once, so there is no mode to set or forget:

- **Steady LED: what reaches a bare ear.** This is the room level itself: measured, with no assumptions.
- **Blinking LED: what would reach the ear through plugs that really give 12 dB.** This is a conditional estimate, not a measurement and not a safety verdict. The fob cannot know how well your plugs fit. Foam plugs claim 30+ dB on the box, but inserted in a hurry by someone who's had a drink, 10–15 dB is realistic. A badly seated plug can give much less. Individual fit testing is the only way to know your own attenuation, and NIOSH recommends it.

In a 100 dBA room, red glows steady and yellow blinks: you're in the red, and well-fitted plugs could bring you to yellow. When both answers are the same, only one steady LED lights.

The obvious alternative was a mode switch, but either default misleads someone. Assume plugs, and people without them get a falsely reassuring answer. Assume no plugs, and people who do wear them always see red, so the device looks useless to the people doing the right thing. Showing both removes the default, and the gap between the two LEDs is itself the argument for plugs.

### Modes

- **Double click — spot check.** Measures the current level and shows a colour for a few seconds. This is the mode that is always trustworthy, because you are holding the device out in front of you.
- **Long press (2 s) — dosimeter.** *Works on the bench. A 9 h run averaged 165 µA at 3.0 V: about 2 mAh per 12 h night, or roughly 80 nights on a CR2032. The first full 12 h runs, ending in auto-off, are in progress.*
  - **Start:** the LEDs light up and flash twice to confirm.
  - **While running:** the fob wakes about every 30 s and samples for 1 s about once a minute, with the LEDs off. **Rev B measures continuously instead** (since 2026-12-13): it stays awake through the run and logs each minute's level over the whole minute, so nothing loud between samples is missed. That costs about 7.6 mA from the AAA, about 61 mAh per 8 h night, roughly 15 nights per alkaline cell (bench, board 1).
  - **Triple click:** shows the dose so far, bare ear, as a share of the daily allowance. The whole bar blinks for 3 s, and the faster it blinks, the more of the allowance is used: once a second at 0 %, twice a second at 50 %, and steadily lit at 100 %. A single click does nothing, so a press in a pocket doesn't light the fob.

  - **Stop:** another long press. The bar empties from red to green.
  - **Auto-off:** after 12 h it stops by itself (rev B: 8 h). A triple click still shows the final dose until the next start.
  - **Double click:** a spot check, which works as usual while the dosimeter runs.
  - **Log:** the latest run, with about one level per minute, stays in flash after the cell is removed. You can read it later through the programmer with `make dose-log` (see [firmware/README.md](firmware/README.md)).
  - **On rev B, the log is in the NFC tag:** tap the fob with a phone and it opens [fob.mui.fi](https://fob.mui.fi/) with the night drawn, including the dose with and without plugs, and the last spot check. Under it, every 10 minutes, the cell's voltage under load and the fob's temperature, to see how cold nights drain the cell. The run travels in the address after the `#`, which the browser never sends to the server. After a run that ended by itself, the first long press only shows the dose, so a press to check on it doesn't start a new run over the log.
- **Click, then hold (2 s) — ultrasound hunter, rev B only.** The bar shows how much sound there is at 22–62 kHz, above human hearing, to find devices that are loud for a cat or a dog: chargers, power supplies, LED drivers, pest repellers. It first measures the room for 0.8 s (green lit), then lights one LED 3 dB above that and one more for every 3 dB, so start it away from the suspects. Any press ends it, or 5 minutes. It stops a running dosimeter. It is a comparison, not a meter: the mic is specified to 20 kHz only. Background: [docs/ultrasound-hunter.md](docs/ultrasound-hunter.md).

The catch is that a keyfob lives in a pocket. A pocket reads 10–20 dB low with the high end rolled off, so a dose collected in a pocket is a comforting lie. The dosimeter doesn't yet detect this. It would need to from the spectrum, since the high-band to low-band energy ratio collapses in a pocket, and then refuse to count those samples and flag the dose as incomplete. For now, clip it to your shoulder or a bag strap, with the mic port uncovered.

#### Example night

This is the flash log from one fob over a full 12 h run that ended in auto-off. The fob took 643 samples, all valid. It read with `make dose-log`, and the graph was drawn with `tools/dose_log.py --svg`:

![dBA and running dose over a 12 h dosimeter run](docs/dose-example.svg)

- **Quiet room, 0–2.3 h:** the fob reads its own floor, about 48 dBA.
- **Music, 2.3–6.3 h:** 55–75 dBA. Hours of this barely move the dose.
- **Drums, 6.4 h:** ten minutes at 85–89.5 dBA. That alone takes the dose from about 0.5 % to 2.9 %, because each 3 dB doubles the rate.
- **Walk home, 9.8 h:** up to 80 dBA, with the fob in a pocket. Street noise would have read louder in the open, so this part of the dose is understated: the pocket problem described above.
- **Total:** LAeq 68.1 dBA over 12 h, which is 3.1 % of the daily allowance. A triple click would have shown the slowest blink, about once a second.

A cased and a bare fob side by side through a night in front of a big PA: [docs/logs/2026-10-31-case-ab.md](docs/logs/2026-10-31-case-ab.md).

## Hardware

This section describes rev A. Rev B's parts are in [hardware/b1](hardware/b1/README.md).

No radio, no display, no app. The design goal was **under €2 all-in**. The rev A parts come to about $1.85 per board at 1,000 units. A 130 dB-capable mic alone is about €1.2, so sub-€1 is out unless mic prices drop.

| Block | Part | Why |
|---|---|---|
| Microphone | Infineon **IM69D130**, PDM | **Acoustic overload ≥ 130 dB SPL.** Hobby-favourite digital mics clip at about 120 dB, which a club sub stack exceeds. It is digital, with ±1 dB sensitivity, so a batch can be calibrated rather than each unit, and the reading doesn't drift with battery voltage. |
| MCU | WCH **CH32V003F4P6** | The CH32V002/V006 are pin-compatible drop-ins, but were out of stock. The V003 has no hardware multiplier (handled in firmware) and needs at least 2.7 V. |
| LEDs | 4 × 0603 low-Vf LEDs as a bar: yellow-green, yellow, orange, red | InGaN green and blue LEDs need about 3 V and fade on a coin cell. The bar position also encodes the level for colour-blind users. D4 doubles as the light sensor. |
| Power | CR2032 in a Keystone 3034 | Standby measures 8.2 µA, so an idle fob lasts about 3 years. The mic is powered only while measuring. The dosimeter averages about 165 µA. |
| Input | 1 × tactile switch | Wakes the MCU. |
| Case | 3D-printed two-part shell, one M2 screw | Mic and LEDs at one end, keyring at the other. |

Background and trade-offs:
- The part comparison is in [docs/mic-mcu-options.md](docs/mic-mcu-options.md).
- An independent hardware audit, with the response to each finding, is in [docs/hardware-audit-2026-09-27.md](docs/hardware-audit-2026-09-27.md).

### Accuracy

Cheap MEMS parts are ±3 dB sensitivity; better ones are ±1 dB and factory-calibrated. Either is fine for four colour bands. The real uncertainty in this device is placement (held out vs. cupped in a hand vs. in a pocket) and earplug fit, not the microphone. Design effort goes into making "not trustworthy" visible, not into the last dB.

### Calibration

A 94 dB pistonphone won't couple to a MEMS port. Calibrate by substitution instead: place the fob next to a measurement mic in a room with pink noise at a few levels, note the offset, store it in flash. Also characterise the offset when hand-held vs. on a table, since that is how people will actually use it.

## Repository layout

```
hardware/        KiCad project, generated from the tables in hardware/tools/ (schematic, PCB, JLC outputs)
hardware/case/   FreeCAD case script, STEP/STL for printing, board geometry it is built from
hardware/b1/     rev B board (AAA stick, CH32L103, NFC tag): KiCad project, JLC outputs, bring-up log;
                 hardware/b1/case: its case (FreeCAD script, STEP/STL)
firmware/        CH32V003 firmware on ch32fun: PDM capture, A-weighting, LAeq, LEDs, standby, dosimeter and its
                 flash log (tools/dose_log.py decodes it); host tests
firmware/b1/     rev B firmware for the CH32L103: spot check, dosimeter with its log in the NFC tag, ultrasound
                 hunter mode (src/hunter.c); ULTRA=1 captures raw mic bits (tools/ultra_spectrum.py)
firmware/b1-*/   rev B bring-up tests for the CH32L103: b1-test (LEDs, button, supply, tag, mic),
                 b1-standby (sleep current), b1-fd (wake by a phone's field)
docs/            part selection, hardware audit, log readout ideas, rev B notes; docs/index.html is the page a
                 tap opens (GitHub Pages, fob.mui.fi)
```

## Next

- [x] First bring-up: power, programming, mic capture, CPU load.
- [x] Standby current (8.2 µA) and the dosimeter current profile.
- [ ] VDD reference trim, light-sense thresholds. See [firmware/README.md](firmware/README.md#bring-up-checklist).
- [ ] Calibrate against a reference meter at 85–105 dBA, in the case: the level offset and the hand-held offset. So far it has only been compared with a consumer meter at about 61 dBA.
- [ ] Qualify the battery: the supply voltage under load across cell charge and temperature, then set the cutoff. At 2.8 V the sample wakes read 25 % more current than at 3.0 V. Re-measure on a range with a smaller burden voltage. A low-battery lockout (2.75 V) now keeps a tired cell from hanging the V003; test it with real cells. Wakes peak at over 10 mA with the LEDs on, which is hard on a CR2032.
- [x] Print the case.
- [ ] Check the printed case: the tolerances, the button flexure and the mic seal.
- [ ] A calibration procedure anyone can repeat with a known-good meter.
- [x] Rev B board designed and ordered: [B1](hardware/b1/README.md), an AAA stick with a boost converter, a CH32L103 (hardware multiplier, runs from 1.8 V), a mic port at the tip and an NFC tag for reading the dose log without a programmer ([directions, checked facts, experiments](docs/rev-b.md); [readout ideas](docs/log-readout.md)).
- [x] Rev B first bring-up on board 1: power from 0.57 V, programming, LEDs, button, Standby (19 µA at 1.5 V), mic, tag and antenna trim, wake by a phone tap ([log](hardware/b1/README.md#bring-up)).
- [x] Rev B: antenna trim on five boards; a Galaxy S22 and the newest iPhone read the tag, the long run address included.
- [ ] Rev B: fit the cell contacts and run from a real AAA; the antenna with the cell in place; supply ripple at the mic; bring up the rest of boards 2–5.
- [x] Rev B: port the metering firmware to the CH32L103 and the new mic, and write the log to the tag as an address a phone opens. Uncalibrated.
- [ ] Rev B: a full dosimeter night read from the tag (the first 12 h run ended in auto-off, but its log was overwritten). Full-band A-weighting to 20 kHz is the goal there: rev A stops at 11.7 kHz, which reads only ~0.2–0.9 dB low on broadband noise, but high-frequency content is exactly what a listener stops noticing after a few drinks at a club ([band limit](firmware/README.md#signal-chain)).
- [ ] Rev B: a case for the stick. Drawn; first print next.
- [x] Rev B: an ultrasound hunter mode, to find devices that are loud above human hearing: works on board 1 at 22–62 kHz ([docs/ultrasound-hunter.md](docs/ultrasound-hunter.md)). 80 kHz is out of reach with this mic. Recheck in the case.
- [ ] Dosimeter: confirm the 12 h auto-off and the flash log over a full night, then occlusion (pocket) detection.
- [ ] Get a batch into a venue and see if people use them.

## Non-goals

- Bluetooth, apps, logging to the cloud. The point is that nothing needs to be looked at except one LED.
- Certified measurement accuracy. This is a warning light, not a Class 1 meter.

## Why

Hearing damage is cumulative and irreversible, and the people most at risk are the ones who go out the most. Earplugs are cheap and effective, but people don't put them in unless they have a reason to. A colour that says "you are in the red" is a reason.

## License

Hardware: CERN-OHL-P. Firmware: MIT. Documentation: CC BY 4.0.
