# dbfob

**A dirt-cheap keyfob that tells you how loud it is — and how long your ears can take it.**

Double-click the button, look at the colour. Green means you're fine. Red means leave.

dbfob is an open-hardware sound level indicator sized for a keyring. It exists because nobody pulls out a phone on a dark dance floor to run a sound level meter, but everybody can glance at an LED. It is meant to be cheap enough that a venue, a festival or a hearing-health campaign can hand them out at the door next to the free earplugs.

> **Disclaimer:** dbfob is a hobby project, not a calibrated sound level meter or a medical device. Its readings and dose estimates can be wrong, so don't rely on it to protect your hearing. Use your own judgement: if it feels loud, wear earplugs or step away. If you're worried about your hearing, see a professional.

## Status

**Rev B (B1): an AAA stick with an NFC tag. Board 1 runs the spot check, the dosimeter and the ultrasound hunter, uncalibrated; a phone tap opens the night on [fob.mui.fi](https://fob.mui.fi/). The printed case works, and a fob in it rides on a keyring from an AAA cell.**

| Part | State |
|---|---|
| [Board B1](hardware/b1/README.md) | 5 assembled boards from JLCPCB, arrived 2026-11-26: 10.5 × 78.5 mm, one AAA cell on the back, a boost converter, a CH32L103, a Knowles SPH0655 mic and an NT3H2111 NFC tag. Board 1 passes bring-up ([log](hardware/b1/README.md#bring-up)): starts from 0.57 V, Standby 19 µA at 1.5 V, the button and a phone tap wake it, and phones read the tag (with a 22–27 pF antenna trim). Open: supply ripple, boards 2–5. |
| [Firmware](firmware/README.md#rev-b-b1-port) | Spot check, continuous dosimeter with its log in the NFC tag, ultrasound hunter. The dosimeter draws 7.6 mA, about 61 mAh per 8 h night. Tested: a 5.7 h run on the bench, the button during a run, the low-battery end, and the 8 h auto-off on a keyring fob. Key rattle on a keyring was measured in two commutes: about 1 dB, less than which pocket the fob is in, so it is not filtered. Settings and the clock can be written from an Android phone over NFC (tried on board 1, [plan and results](docs/nfc-config.md)). |
| [Case](hardware/b1/case/README.md) | A round stick in three parts (front, back, cell door), printed in FDM without supports. Works, with the fob carried on a keyring. |
| [Phone page](docs/index.html) | No app: the run travels in the tag's address, drawn by a static page. Shows the dose with and without plugs, the level over the night, the cell voltage and the fob's temperature every hour, the last five kept spot checks, and a fresh spot check full screen. On Android (Chrome, Web NFC) it also sets the fob's clock, so a run shows clock times, and its settings, also during a run: logging period, auto-off, earplug allowance, A or C weighting, what the hunter finds. |

With the mic foam fitted, the fob matches the owner's reference meter closely (2026-12-18; without the foam it read about 5 dB high). Next step: the temperature reading. See [Next](#next).

## How it works

1. Double-click the button. The fob wakes from standby. A single press, such as one in a pocket, is ignored.
2. A PDM MEMS microphone samples the room for 3 seconds. Meanwhile the LED bar fills up, so you know the press registered and when the answer is coming.
3. The firmware A-weights the signal and computes the equivalent continuous level (LAeq).
4. A four-LED bar shows two verdicts for 2 seconds: a steady LED for a bare ear and a blinking LED for ear plugs. See below.
5. The reading also goes into the NFC tag: tap the fob with a phone within a minute and the page shows the level in large digits.

The LEDs are deliberately dim, since clubs are dark.

### Colour bands

The bands are **levels at the ear**, not safety guarantees. The times are the full daily allowance at that level under the NIOSH / EU occupational curve, `T = 8 h × 2^((85 − L)/3)`: 85 dBA for 8 hours, 3 dB exchange rate.

| Band | Bar LED | At the ear (dBA) | Daily allowance at that level |
|---|---|---|---|
| Green | 1, green | ≤ 83 | Below the 85 dBA / 8 h limit |
| Yellow | 2, yellow | 84–90 | About 10 h down to 2.5 h |
| Orange | 3, red | 91–96 | About 2 h down to 40 min |
| Red | 4, red | ≥ 97 | Under about 30 min |

B1's bar is green, yellow, red, red (JLC's basic parts have no orange); the position along the bar is the band.

A 3-second spot reading describes the room right now, not your night. The allowance is for a whole day starting from zero, so anything you've already heard today uses part of it. Green means this level is below the limit, not that the whole night is safe.

### Two LEDs, two questions

Every reading answers two questions at once, so there is no mode to set or forget:

- **Steady LED: what reaches a bare ear.** This is the room level itself: measured, with no assumptions.
- **Blinking LED: what would reach the ear through plugs that really give 12 dB.** This is a conditional estimate, not a measurement and not a safety verdict. The fob cannot know how well your plugs fit. Foam plugs claim 30+ dB on the box, but inserted in a hurry by someone who's had a drink, 10–15 dB is realistic. A badly seated plug can give much less. Individual fit testing is the only way to know your own attenuation, and NIOSH recommends it.

In a 100 dBA room, the top LED glows steady and the yellow one blinks: you're in the red, and well-fitted plugs could bring you to yellow. When both answers are the same, only one steady LED lights.

The obvious alternative was a mode switch, but either default misleads someone. Assume plugs, and people without them get a falsely reassuring answer. Assume no plugs, and people who do wear them always see red, so the device looks useless to the people doing the right thing. Showing both removes the default, and the gap between the two LEDs is itself the argument for plugs.

### Modes

- **Double click — spot check.** Measures the current level and shows a colour for a few seconds. This is the mode that is always trustworthy, because you are holding the device out in front of you. A single click within the minute after it keeps it (green twice): the fob keeps five, the oldest pushed out, and the phone page lists them with their time.
- **Long press (2 s) — dosimeter.**
  - **Start:** the LEDs light up and flash twice to confirm.
  - **While running:** the fob measures continuously with the LEDs off and logs each minute's level over the whole minute, so nothing loud is missed. About 7.6 mA from the AAA: 61 mAh per 8 h night, roughly 15 nights on an alkaline cell (bench, board 1).
  - **Triple click:** shows the dose so far, bare ear, as a share of the daily allowance. The whole bar blinks for 3 s, and the faster it blinks, the more of the allowance is used: once a second at 0 %, twice a second at 50 %, and steadily lit at 100 %. A single click does nothing (except right after a spot check, to keep it), so a press in a pocket doesn't light the fob.
  - **Stop:** another long press. The bar empties from top to bottom. The run is kept: with no run going, a long press acts when let go. Let go before 5 s, it carries the stopped run on, if the clock is set and the run's time limit isn't up; the stopped stretch is a gap in the log. Held 5 s, until the whole bar lights, it starts a new run. Held past 8 s (a pocket), it does nothing.
  - **Auto-off:** after 8 h from the start (or the time set from the phone) it stops by itself, or earlier if the cell runs low. A triple click still shows the final dose until the next start.
  - **Double click:** a spot check, which works as usual while the dosimeter runs.
  - **Four clicks:** settings from the phone, also during a run. The run carries on after, with the window's minute or so a gap; it keeps its period and the weighting it started with.
  - **Log:** tap the fob with a phone and it opens [fob.mui.fi](https://fob.mui.fi/) with the night drawn: the level, the dose with and without plugs, the last spot check, and every hour the cell's voltage under load and the fob's temperature, to see how cold nights drain the cell. The run travels in the address after the `#`, which the browser never sends to the server. The tag keeps it with the cell dead or removed.
- **Click, then hold (2 s) — ultrasound hunter.** The bar shows how much sound there is at 22–62 kHz, above human hearing, to find devices that are loud for a cat or a dog: chargers, power supplies, LED drivers, pest repellers. It first measures the room for 0.8 s (green lit), then lights one LED 3 dB above that and one more for every 3 dB, so start it away from the suspects. Any press ends it, or 5 minutes. During a dosimeter run it pauses the run, which carries on when the hunter ends; the hunter's time is a gap in the log. It is a comparison, not a meter: the mic is specified to 20 kHz only. The phone page can set it to audible sound instead: what the meter hears, or hiss and clicks (4 kHz up; not yet tried on a board). Background: [docs/ultrasound-hunter.md](docs/ultrasound-hunter.md).

The catch is that a keyfob lives in a pocket. A pocket reads 10–20 dB low with the high end rolled off, so a dose collected in a pocket is a comforting lie. The dosimeter doesn't yet detect this. It would need to from the spectrum, since the high-band to low-band energy ratio collapses in a pocket, and then refuse to count those minutes and flag the dose as incomplete. For now, clip it to your shoulder or a bag strap, with the mic port uncovered.

## On the phone

The fob's NFC tag holds a web address with the readings packed after the `#`. Any phone that reads NFC tags (most Androids, iPhone XS and later) opens it in the browser on a tap: no app, no pairing, no account. The page, [fob.mui.fi](https://fob.mui.fi/) ([docs/index.html](docs/index.html)), is static, black (it is read in dark rooms) and loads nothing else; the browser never sends the part after `#` to the server, so the readings stay on the phone. The tag is passive, so this works even with the cell dead or removed. Hold the phone's NFC spot (the top of the back on most phones) against the fob's tip.

<table><tr>
<td width="50%"><img src="docs/img/phone-spot.png" alt="A fresh spot check on the phone: 92 dB(A) in orange on black"></td>
<td width="50%"><img src="docs/img/phone-night.png" alt="A dosimeter night on the phone, black background: 3 % of the daily allowance, the level and the dose over 8 h, battery and temperature, the last spot check"></td>
</tr><tr>
<td><b>Right after a spot check</b> (for a minute): the level, large, in its band's colour on black, readable at arm's length in a dark club.</td>
<td><b>After a dosimeter run</b>, or during one: the share of the daily allowance with and without plugs, the average and loudest level, the level and the dose over the night, the battery voltage and the fob's temperature every hour, and the last spot check. A tap during a run shows it up to the last sample.</td>
</tr></table>

The night shown is rev A's example night re-encoded for the page; its cell and temperature lines are made up, until a full B1 night is read from a tag. `tools/tag_url.py` decodes the same address on a computer; the format is described at the top of [docs/index.html](docs/index.html).

## Hardware

No display, no app, no radio beyond a passive NFC tag that a phone reads. Full parts list and layout: [hardware/b1](hardware/b1/README.md).

| Block | Part | Why |
|---|---|---|
| Microphone | Knowles **SPH0655**, PDM | **Acoustic overload 132.5 dB SPL.** Hobby-favourite digital mics clip at about 120 dB, which a club sub stack exceeds. Digital, ±1 dB sensitivity, so a batch can be calibrated rather than each unit, and the reading doesn't drift with the cell. |
| MCU | WCH **CH32L103** | Hardware multiplier, runs from 1.8 V. Measures at 12 MHz, asleep between DMA interrupts. |
| Power | one AAA cell, TLV61220 boost to 3.0 V | Started from 0.57 V on the bench; a run ends when the cell stays under 0.85 V under load. Standby 19 µA. Unlike a coin cell, an AAA takes the dosimeter's continuous current without sagging. |
| Log | NXP **NT3H2111** NFC tag | Holds the last run as a web address; powered only while written, read by the phone's field. |
| LEDs | 4-LED bar: green, yellow, red, red | The bar position encodes the level for colour-blind users. |
| Input | 1 × tactile switch | Wakes the MCU. |
| Case | 3D-printed round stick, three parts | Mic at the tip, keyring on the case. |

Background and trade-offs: [docs/rev-b.md](docs/rev-b.md) (why the stick, checked facts, experiments), [docs/mic-mcu-options.md](docs/mic-mcu-options.md) (part comparison).

### Accuracy and calibration

Cheap MEMS parts are ±3 dB sensitivity; better ones are ±1 dB and factory-calibrated. Either is fine for four colour bands. The real uncertainty in this device is placement (held out vs. cupped in a hand vs. in a pocket) and earplug fit, not the microphone. Design effort goes into making "not trustworthy" visible, not into the last dB. B1 is not calibrated yet: a 94 dB pistonphone won't couple to a MEMS port, so the plan is substitution, next to a measurement mic with pink noise at a few levels (see [Next](#next)).

## Rev A

The first prototype (2026-10): a CR2032 coin-cell fob with a CH32V003 and an Infineon IM69D130 mic, about $1.85 a board at 1,000 units. Five boards built and measuring; Standby 8.2 µA. Its dosimeter woke once a minute to sample 1 s (about 2 mAh a 12 h night) and kept the log in flash, read through the programmer. Rev B moved to an AAA and an NFC log: the coin cell sagged under the measuring load, and reading the log needed the programmer. Details: [hardware/README.md](hardware/README.md), [firmware/README.md](firmware/README.md), [hardware/case](hardware/case/README.md), the [hardware audit](docs/hardware-audit-2026-09-27.md).

A full 12 h night from a rev A fob's flash log (`tools/dose_log.py --svg`): quiet room at its 48 dBA floor, hours of music at 55–75 dBA that barely move the dose, then ten minutes of drums at 85–89.5 dBA that take it from 0.5 % to 2.9 %, because each 3 dB doubles the rate. LAeq 68.1 dBA, 3.1 % of the daily allowance.

![dBA and running dose over a 12 h dosimeter run](docs/dose-example.svg)

A cased and a bare rev A fob side by side through a night in front of a big PA: [docs/logs/2026-10-31-case-ab.md](docs/logs/2026-10-31-case-ab.md).

## Repository layout

```
hardware/b1/     rev B board (AAA stick, CH32L103, NFC tag): KiCad project, JLC outputs, bring-up log;
                 hardware/b1/case: its case (FreeCAD script, STEP/STL)
firmware/b1/     rev B firmware: spot check, continuous dosimeter with its log in the NFC tag, ultrasound
                 hunter (src/hunter.c); ULTRA=1 captures raw mic bits (tools/ultra_spectrum.py)
firmware/b1-*/   rev B bring-up tests: b1-test (LEDs, button, supply, tag, mic), b1-standby (sleep current),
                 b1-fd (wake by a phone's field)
firmware/src/    the DSP shared by both revisions (CIC, A-weighting, LAeq), with host tests in firmware/test
docs/            rev B notes, part selection, readout ideas; docs/index.html is the page a tap opens
                 (GitHub Pages, fob.mui.fi)
hardware/, hardware/case/, firmware/   rev A: KiCad project, case, CH32V003 firmware and its flash log
```

## Next

- [x] B1 designed, built and brought up ([log](hardware/b1/README.md#bring-up)); antenna trimmed on five boards, read by a Galaxy S22 and the newest iPhone.
- [x] Firmware: spot check, continuous dosimeter with its log in the NFC tag, ultrasound hunter (22–62 kHz).
- [x] Dosimeter at 7.6 mA; cell voltage and temperature in the log; button during a run, 8 h auto-off and the low-battery end confirmed.
- [x] Case printed (FDM); a fob in it runs from an AAA on a keyring.
- [x] Key rattle: recorded, a filter built and tried, then left out: over a commute the keys add about 1 dB, the pocket up to 5, and a filter could hide real impulses ([firmware/README.md](firmware/README.md#rev-b-b1-port)).
- [x] Settings and the clock from the phone over NFC (Web NFC on Android, a four-click write window on the fob); C weighting as an option ([docs/nfc-config.md](docs/nfc-config.md)). Since 2026-12-20 also during a run, a stopped run that carries on, and five kept spot checks (tag format K); built, still to try on a board, along with a night run with the clock set.
- [ ] Check the fob's temperature reading against a thermometer; see how cold nights affect the cell.
- [ ] Supply ripple at the mic; bring up boards 2–5.
- [ ] Calibration: against a reference meter at 85–105 dBA, in the case and hand-held, written up so anyone can repeat it with a known-good meter. First check done: with the mic foam fitted, board 3 matches the owner's meter closely (2026-12-18); readings side by side at several levels are still to be written down.
- [ ] Occlusion (pocket) detection for the dosimeter: two fobs side by side read up to 5 dB apart depending on pocket and fabric layers.
- [ ] Get a batch into a venue and see if people use them.

## Non-goals

- Bluetooth, apps, logging to the cloud. The point is that nothing needs to be looked at except one LED; the NFC log is a bonus that needs no app.
- Certified measurement accuracy. This is a warning light, not a Class 1 meter.

## Why

Hearing damage is cumulative and irreversible, and the people most at risk are the ones who go out the most. Earplugs are cheap and effective, but people don't put them in unless they have a reason to. A colour that says "you are in the red" is a reason.

## License

[PolyForm Noncommercial 1.0.0](LICENSE.md), for everything in this repository: hardware, case, firmware, the phone page and documentation. "The software" in its text means all of these.

Required Notice: Copyright 2026 Markus Kovero (https://github.com/mkovero/dbfob)

- **Allowed:** building, using, changing and sharing it for any noncommercial purpose: for yourself, as a hobby, or in a school, charity, public research or government body.
- **Not allowed without a separate license:** commercial use, such as selling fobs, kits, boards or cases, or using the design or code in a commercial product. To ask for a license, open an issue.

This list is a summary; the license text decides.

Not covered, under their own terms: [ch32fun](https://github.com/cnlohr/ch32fun) (submodule, MIT), the KiCad library symbols and footprints embedded in the board files, the EasyEDA footprint data in `hardware/tools/jlc_footprints/`, and the upstream code quoted in `firmware/tools/funprog-uart-bridge.patch`.

Versions published before 2026-12-29 were offered under CERN-OHL-P (hardware), MIT (firmware) and CC BY 4.0 (documentation); copies of those versions keep those terms.

The git history starts over on 2026-12-29. Commit hashes in the notes and bring-up logs are from the earlier history, which is no longer published.
