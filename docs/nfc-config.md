# Settings and the clock from the phone, over NFC

**Built; partly tried on a board** (started 2026-12-17; parked 2026-12-13 to 12-17). Set clock and Write settings work on board 1 (2026-12-18). Since then the tag format went from `G` to `K` (below), and the fob takes settings during a run, carries a stopped run on and keeps five spot checks (2026-12-20); boards 2 and 3 run that firmware (4a80fd0), not yet tried. The page (`docs/index.html`) reads `A`–`K` and shows the Fob settings panel with `?dev` or for a fob that writes `G` or later. This covers B1's firmware and the page; the hardware stays as it is.

The fob sends data out already: the tag hands a phone `https://fob.mui.fi/#…` and the page draws the run. This sketch adds the other direction, kept small. The page writes one short record to the tag. The fob reads it when the phone has gone, applies it and flashes the LEDs. The record does two things:

- **Sets the clock.** A run then carries its start time, so the page can label the chart 23:10 … 07:10 instead of 0 h … 8 h.
- **Changes settings.** The period, the auto-off time, the earplug allowance, A or C weighting, and what the hunter hunts, without the programmer. The calibration trim is also possible, but it should stay hidden.

## What the phone can do

| | Read the log | Write the record |
|---|---|---|
| Android, Chrome | yes (address) | yes, Web NFC (`NDEFReader.write`) |
| iPhone | yes (address) | no: Safari has no Web NFC; only a native app could |

Web NFC writes whole NDEF messages only. It cannot reach the NT3H2111's SRAM or pass-through mode, and it cannot send the tag's password. So the record goes into the tag's EEPROM as a second record of the message, and the tag stays open. It is open today as well: any NFC writer app can overwrite the log.

## The flow

1. A tap opens the page as now. It shows the run, plus a **Fob settings** button on Android. Since 2026-12-20 (fob f6ab6fc) the window also opens during a run: the run's tag writes wait while it is open, the run carries on when it closes, and the window's periods are a gap (code 0) in the log. During a run the fob keeps the period (the page greys it out), the run keeps the weighting it started with (a new one applies to spot checks and the hunter), and the time limit counts from the run's start, gaps included. The hunter does the same since eeb7c62: it pauses a run, which carries on when it ends, its time a gap. Before that the fob refused the window during a run and the page only warned. A log can't stay at `A` after a reset: at power-on the fob changes a running end to `F`, cut off (since 2026-12-18), and the samples up to the cut stay good.
2. The page first stores its own address, which is the whole log, in `localStorage`. Then it calls `NDEFReader.write()` with two records:
   1. the URL record, byte for byte the address the page was opened with, so a tap still opens the page and the log survives;
   2. the settings record (below).
3. The page asks the user to open the fob's **write window** (below): four clicks, after which the bar blinks yellow slowly for up to 60 s. Then the user holds the phone on the tip. The tag runs from the field (its supply from PB14 is off) and takes the write.
4. The phone's field pulls FD low; the fob, awake in its window, polls PB0. It waits for FD to go high again (the phone has gone). Then it powers the tag and reads the message (up to 864 bytes, 54 blocks over I²C).
5. With no settings record (an ordinary read tap during the window), it keeps waiting until the window ends.
6. With a settings record, the fob checks the version and the CRC and applies the record. It then **rewrites the message in its own layout**: the URL record alone, at the fixed offsets `tag_put` relies on. It flashes the result:
   - green twice: applied;
   - red twice: rejected (bad CRC, unknown version, out of range, or a run going).

   The window then closes and the fob goes back to Standby.
7. On the next tap the page sees the new period, and the start time once a run has started.

A write cut short by pulling the phone away can garble the log: Chrome rewrites the message from its start. The page holds the copy from step 2 and offers **Restore the log**, which writes the URL record back alone.

The page cannot confirm that the fob applied the record without another tap, so the LEDs are the confirmation. The fob is in the hand at that moment anyway.

## The write window: the button is the password

Chosen by the owner on 2026-12-17, over a PIN in the record or an HMAC-signed record. The NT3H2111's own password can't be used, because Web NFC cannot send it (`PWD_AUTH`).

- The fob acts on a settings record **only within 60 s of a gesture on its own button**. Outside the window, FD is not armed and a written record is never read. The next run or spot check rewrites the message without it.
- So whoever changes the settings has the fob in hand. That is about what NFC range demands anyway, and there is no secret to store, leak or forget, and no crypto in the firmware.
- **Gesture:** four clicks, confirmed by the owner on 2026-12-17. Taken already: double click (spot check), triple click (the dose), long press (run), click and then hold 2 s (hunter). The click counter (up to three now) has to count to four, so a triple click waits one more `CLICK_GAP_MS` (400 ms) before showing the dose.
- **During the window** the fob stays awake at the meter's clock: it polls FD, blinks yellow slowly, and checks the button (a click closes the window early). That is a few mA for at most a minute.
- **During a run** (changed 2026-12-20): at first four clicks during a run showed red twice, so a run's tag writes could not collide with the phone's. Now they open the window and the run's writes wait for it to close; see step 1 above. The gap adds nothing to the dose, on the fob or on the page. The fob still counts a period that was measured but invalid (an overrun, a weak supply) as time; the page can't tell that from a gap (both are code 0), so it leaves it out too, and the two differ slightly when a run has such periods.
- **This makes the FD wake from Standby unnecessary:** an ordinary read tap never wakes the fob, so reading the log costs nothing.

### Maybe also: lock the tag outside the window

Any NFC app can overwrite or wipe the log today. If the NT3H2111 lets the I²C side switch its RF write protection on and off (`AUTH0` and `NFC_PROT` in the configuration registers), the fob could keep the user memory read-only to phones except during the window. That would protect the log as well as the settings. **Not checked:** the datasheet has to confirm that I²C can change these registers at run time, and what a phone sees when a write is refused. Without that, the window alone still protects the settings.

## The settings record

NDEF external type `mui.fi:c` (TNF 4), short record, a 13-byte payload. 3 bytes of header, 8 of type and 13 of payload: 24 bytes in the message. Little-endian:

| Byte | Field | Range | Now (compiled in) |
|---|---|---|---|
| 0 | version | 1 | |
| 1 | flags: bit 0 the time is valid, bit 1 the settings are valid | | |
| 2–5 | time: seconds since 2026-01-01 00:00 UTC | u32 | |
| 6 | period, in 10 s | 1–63 | `DOSE_PERIOD_S` 60 → 6 |
| 7 | auto-off, in hours | 1–24 | `DOSE_MAX_S` 8 h |
| 8 | calibration trim, in 0.1 dB, signed | ±12.7 dB | added to `CAL_DB_Q8` |
| 9 | the earplugs' allowance, in dB | 0–30 | `PLUG_DB` 12 |
| 10 | modes: bit 0 the meter's weighting (0 A, 1 C), bit 1 what the hunter hunts (0 ultrasound, 1 the meter's weighting), bit 2 the hunter's treble band (2026-12-28; not together with bit 1) | | A, ultrasound |
| 11–12 | CRC-16/CCITT-FALSE over bytes 0–10 | | |

The time-only write (flags = 1) is the common one: **Set clock** on the page.

The message may take 864 bytes (block 0x37 holds the settings, below), so the page and the fob both limit a period and an auto-off that would not fit in it. In format `G` every 10 samples take 13 characters, and the head and the URL record leave about 830 characters: hours × 3600 / period × 1.3 ≤ about 830, about 636 samples. So 8 h needs a period of 60 s or more, and at 10 s the limit is under 2 h. While writing, the page also needs room for the 24-byte record next to the log, and refuses the write when the two do not fit. The fob clamps the auto-off rather than rejecting the record, and says so in its `printf` line.

### Weighting and the hunter

These were added to the plan on 2026-12-13, at the owner's request.

- **C weighting** is not in the DSP yet. A is four first-order high-pass sections (poles 20.6, 20.6, 107.7 and 737.9 Hz), then one correction biquad (`firmware/src/filters.h`). C keeps only the two 20.6 Hz sections and needs its own correction for the 12.2 kHz low-pass pair, so the chain gets shorter, not longer.
  - `tools/design_filters.py` would make the second table.
  - `dsp.c` picks the table at the start of a measurement.
  - Check it on the host the way A was checked.
  - **Done 2026-12-17**, behind `DSP_CWEIGHT` (B1 only; rev A's binary is unchanged): `CBQ_*` in `filters.h`, `dsp_weight_c` read at `dsp_reset`, and `test_dsp.py` checks C against IEC 61672 to 0.02 dB from 50 Hz to 8 kHz. For the weighted hunter, `dsp_take_dbfs_q8` reads the level so far and starts again with the filters still running.
- **The weighting applies to the spot check and the dosimeter alike.** The address must say which was used: format `G` gets one more digit, for the run's and the spot check's (they can differ: `A` both A, `B` both C, `C` and `D` mixed), and the page labels its levels dBA or dBC.
  - With C, the run's "dose" is not the regulation dose, which is defined in A-weighted level. The page should show C runs as level only, or mark their dose as not comparable.
  - C is the useful one for bass-heavy noise (clubs, engines), where A plays down what the ear still takes.
- **The weighted hunter** finds audible sources: the bar follows the meter's calibrated level, in the weighting set (A or C), on a fixed scale: the LEDs come on at 50, 66.7, 83.3 and 100 dB (since 2026-12-18, at the owner's request; first sketched relative to the room's baseline, as the ultrasound hunter is). The same 0.4 s smoothing. It runs at the meter's 1.5 MHz clock instead of 4.5 MHz, so it draws less. The ultrasound hunter stays the default.
  - It is useful for finding which fan or appliance hums. With C, it is also useful for low hum that A hides.
- **The treble hunter** (owner's idea, 2026-12-28; bit 2) finds hiss, leaks and clicks: the meter's capture through a 4th-order high-pass at 4 kHz, up to about 11 kHz, so voices and hum don't mask them. The bar compares with the room at the start, 3 dB a LED, as for ultrasound: a filtered hiss is often far below the weighted hunter's 50 dB. It rises at once and falls over about 0.4 s, so a click shows.
  - It finds a source by getting closer, not by pointing: in the port's model the nose hears only 0.9 dB more than the mean of six directions at 4 kHz, and 1.9 dB at 8 kHz (plug out).
  - Thuds and knocks in pipes lie mostly below 2 kHz and are filtered out; only their click is left. A knock mode would need a lower cutoff (about 1 kHz) and a peak hold.
  - Firmware older than this refuses a record with bit 2 (red twice), all its settings included. The page says so.

The calibration trim goes behind a `?dev` switch on the page. A wrong trim silently shifts every reading, and calibrating with the legged Tag-Connect clipped on works today.

### Version 2: the weighted hunter's range

Since 2026-12-18 (fob 8fba06f), at the owner's request. Version 2 is 15 bytes: bytes 0–10 as above with byte 0 = 2, then

| Byte | Field | Range | Default |
|---|---|---|---|
| 11 | the weighted hunter's first LED, in dB | 30–110 | 50 |
| 12 | its fourth LED, in dB; the middle two evenly between | first + 12 … 130 | 100 |
| 13–14 | CRC-16/CCITT-FALSE over bytes 0–12 | | |

The ranges are checked only with the settings flag. The payload length must match the version (13 or 15), or the fob ignores the record as not its own. Version 1 is still accepted, with the range at its defaults. The page writes version 2 for Write settings and version 1 for Set clock, so a fob from before version 2 still takes the clock. Test vector (60 s, 8 h, trim −0.5, plugs 12, C, hunter 40–90): `02 03 b7 b4 ce 01 06 08 fb 0c 01 28 5a 6c bb`. The fob keeps 26 bytes free for the record, so a run holds at most 613 samples.

## Where the fob keeps the settings

There is no room in the backup registers: `DATAR1`–`DATAR10` all hold the dose state. Flash would work but needs page-erase code. The tag is better: **the last user block, 0x37, outside the NDEF message** (past its `FE` terminator, where phones do not look), holds the 11 settings bytes and their CRC.

- It survives a cell change, unlike the backup registers.
- The fob reads it at every wake that measures: the tag is powered for the run anyway, and the spot check adds one 16-byte read (a few ms at the current bit-banged speed).
- It costs 8 bytes of log: the capability container says 872 bytes today and becomes 864 (`0x6C`).
- A blank or bad block means the compiled-in defaults, so a fob fresh from `make flash` behaves as now.

The compile-time `#error` checks on `DOSE_PERIOD_S` become range checks on the record. The period digit in the address already exists, so the page reads a changed period without any change to the format.

## The clock

Today the RTC runs only during a run. `rtc_start` sets its prescaler from the LSI measured against the core clock and zeroes the counter, and `rtc_stop` turns it off at the end. With the clock set:

- **The RTC counter is the wall clock:** seconds since 2026-01-01 UTC. `rtc_cfg(1)`, write `CNTH`/`CNTL`, `rtc_cfg(0)`. A counter of 2²⁴ or more (about 194 days past the epoch, so after mid-2026) means set. A counter zeroed for a run never gets that far.
- **The RTC keeps running in Standby** after the clock is set: `rtc_stop` leaves it on if the clock is set.
  - The 2026-12-05 bench run showed that the LSI and the RTC alarm work in Standby. Their current was below the resolution of the 100 mA range, so it still has to be measured on a fixed µA range (the meter's autorange resets the fob on wake).
- **A run's start** is the counter at the long press. It is kept in RAM, which is safe because a run no longer passes through Standby, and the run's time is counted from it. `rtc_start` then only re-measures the LSI and rewrites the prescaler, without touching the counter.
- **The address gets the start:** a format `G` (`E` and `F` were taken by the rattle digit and the spot's temperature), which is `F` plus, after the spot's 4 digits, one digit for the weighting: its value's bit 0 is the run's weighting (1 = C; with no run, the spot's), bit 1 is set when the spot check's weighting differs from the run's (since 2026-12-18, f12cd65), so `A` both A, `B` both C, `C` run A with a C spot, `D` run C with an A spot and 4 base64url digits of minutes since 2026-01-01 UTC, most significant first (2²⁴ minutes is 31 years). `....` means the clock was not set. The head is 12 characters; the samples and their groups of 13 are as in `F`.
- **Format `H`** (since 2026-12-18, fob c8b0835, agreed with the owner: a 114 dB calibrator read "100+" in `G`) is `G` with the mic's whole range. The spot takes 5 digits: its level in two (12 bits: 0 none, 1–4094 = n/2 dB, 4095 = the mic overloaded), then when (2) and the temperature, so the weighting digit is at 8, the start at 9–12 and the samples from 13 (a 13-character head). Samples and the groups' raw-level digit: 1–62 = 36.5 + 1.5 n dB (38 … 129.5), 63 = 130 dB or more, 0 invalid. The cell and temperature digits and the groups of 13 are unchanged. The fob writes a spot only next to an `H` run (or none); an older run is left alone until the next run. The page shows the spot to 0.1 dB, the top code as "130+", and lets the chart's scale run up to 130.
- **Format `I`** (since 2026-12-18, fob 320391f) is `H` plus one digit after the weighting: the earplugs' allowance as set, 0–30 dB, written with the run's head and again at every spot check. The start moves to 10–13 and the samples to 14 (a 14-character head); a run holds at most 612 samples. The page's dose with earplugs, its dashed line and its text follow it (12 dB for older formats), and the settings panel starts from the tag's period, weighting and earplugs. Auto-off, trim and the hunter are not in the tag: the panel shows what the phone last wrote and says so.
- **Format `J`** (since 2026-12-19, fob adf3a4c, chosen by the owner to fit a whole night) has `I`'s head (14 digits) with longer groups: 60 samples, then the cell and the temperature averaged over those 60 periods (2 digits; no raw level, since the rattle filter is off). A run holds 771 samples: 12.8 h at 60 s, 2.1 h at 10 s. The cell and the temperature come once an hour at 60 s, and a run under 60 samples has none. The page plots them at each group's middle.
- **Format `K`** (since 2026-12-20, fob 4a80fd0) keeps spot checks: a single click within the minute after a spot check keeps it (green twice), up to five, the oldest pushed out. `K` is `J` with a list after the start: 5 slots of 8 digits, newest first, each the level (2 digits, 12 bits of half dB as the spot's: 0 invalid, 4095 overload), the time (4 digits, minutes since 2026-01-01 UTC, `....` without the clock), the temperature (0 none, else n − 30 °C) and the spot's own weighting (0 A, 1 C); an empty slot is `........`. The head is 54, the groups as in `J`, and a run holds 732 samples (12.2 h at 60 s). The list survives new runs: the fob carries it into each new run's head, and can't keep a spot while the tag holds a `J`-or-older run (red twice). The page lists them newest first, to 0.1 dB with dB(A)/dB(C), the local time (or "time unknown") and the temperature, also with no run on the tag. The page puts clock times on the x axis in the phone's own time zone and keeps reading `A` to `F`.

Accuracy:

- **The set:** the phone writes its own time. The fob reads it a second or two later, when the phone has left. Within 2 s.
- **Drift:** the LSI drifts with temperature, and the HSI it is measured against is a 1–2 % oscillator. Re-measuring at each run start keeps the rate right to about the HSI's error, but the time lost while idle stays lost. At 1 %: about 15 min a day, about 5 min over an 8 h run. **The clock is good for the same evening, not for a week.** The page should show its age ("clock set 3 days ago") and offer to set it again.
  - The board has no 32 kHz crystal.

## A cheaper clock without writing, for iPhones too

During a run the newest sample is at most one period old, so a tap during a run fixes the time on its own: the page takes its own clock as the time of the last sample. Today the lengths are updated every 10 samples, so the page sees a run up to 10 min stale. Updating them at every sample makes that one period: block 1 then takes about 480 writes a night instead of about 75, about 1000 nights of the EEPROM's 500k cycles.

The catch: it only works for a tap during the run, not for a log read the next day. It is still worth doing first, because it needs no Web NFC.

## The cost

- **Firmware:** the write window (gesture, FD polling, timeout), the read-parse-rewrite of the message, block 0x37, the settings in RAM instead of `#define`s, the RTC changes, a second weighting table and the weighted hunter. My guess is 1.5–2 KB, against about 34 KB free (30,356 of 65,536).
- **The page:** Web NFC write, a settings form, the `localStorage` copy and restore, and the clock axis. This is most of the work, as it was for the camera readout.
- **Current:** a few mA for at most a minute per settings change; nothing for read taps; the LSI in Standby (to measure).

## Open, to try on board 1 in this order

Results from 2026-12-18 on board 1 with the Galaxy S22 (details in `firmware/README.md`):

1. Standby current with the LSI and the RTC running, on a fixed µA range. **Open.**
2. What Chrome actually writes: **done.** `https://` as prefix 04; the URL record in short form when its payload is under 256 bytes, else long; the TLV length in one byte under 255; the settings record short (`54 08 0D "mui.fi:c" …`). The fob parses any of these and rewrites the log in its own layout.
3. The write window: **works**, four clicks, FD polled while awake, the timeout. A fifth click closes it. The optional RF write lock: **open** (datasheet).
4. The settings record end to end: **works.** Set clock lands within seconds; Write settings applied (period, A ↔ C) and shows green. The page holds NFC with a scan around the write, or Android opens the log in a new tab when the write is done. The red path (`?dev` "Write a bad record") **works**: refused, red twice, nothing changed. Restore the log leaves the window open with no LEDs. Still to see: a night run in format `G` with the clock set, and the clock against the phone after a night.
5. The per-sample length update: built; a tap during a format `G` run dates it from the phone's clock.
6. C weighting: built and host-checked; the page shows dB(C) without a dose. The weighted hunter: **to try** on the bench. The treble hunter (2026-12-28): built and host-checked, **to try**.
7. Built 2026-12-20/21, **to try** (boards 2 and 3 on 4a80fd0; 82bfd8f, the RTC restart, is newer): four clicks and the hunter during a run (the run carries on, a gap in the log; the period greyed out on the page), a long press let go before 5 s carrying a stopped run on, keeping spot checks (format `K`, the page's list), a night in `J`/`K` (12.2 h at 60 s) with the clock set and the hourly cell and temperature.
