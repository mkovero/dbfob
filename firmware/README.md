# dbfob firmware

Firmware for the rev A board: a CH32V003F4P6 with an IM69D130 PDM mic. It is built on [ch32fun](https://github.com/cnlohr/ch32fun), included as a submodule.

**Status: builds and passes host tests, but has never run on hardware.** Every constant marked `BRINGUP` in `dbfob.c` is an estimate that must be set on the bench.

## What it does

1. The board sits in standby until the button (PC0) is pressed.
   - A **double click** starts a measurement: each click is under 500 ms, and the next starts within 400 ms of releasing the last. The measurement starts 400 ms after the second release, once no third click came, so the release click is not in it.
   - A **triple click** shows the dose while the dosimeter runs.
   - Anything else goes straight back to standby: a single press, or a long squeeze in a pocket.
2. It senses ambient light through D4 to set LED brightness.
3. It powers the mic from PC6 and clocks it at **1.5 MHz**: SPI1 SCK on PC5, 24 MHz / 16. The core runs at 24 MHz straight from the HSI, without the PLL, to keep the capture current down for a CR2032; `DIAG=1` builds keep 48 MHz (48 MHz / 32) for their extra filters.
4. It captures PDM from MISO (PC7) by DMA into a 128-byte ring. Each 64-byte half is processed in the DMA interrupt.
5. It discards 150 ms of mic start-up and filter settling, then integrates **3 s** of A-weighted energy. VDD is read under load every 50 ms throughout.
   - Meanwhile the LED bar fills G → Y → O → R as a progress bar. It confirms the press and shows when the verdict is due.
   - When the bar is full, the LEDs go dark for 200 ms before the verdict.
6. It shows two verdicts for 2 s (see the [top-level README](../README.md#colour-bands)):
   - **Steady LED:** bare ear.
   - **Blinking LED:** with plugs giving 12 dB.
   - **Alternating G/R:** invalid reading. Almost always a weak cell: VDD was fine at wake but sagged under 2.7 V (`VBAT_MIN_MV`) while measuring, so the reading was refused. It is the "replace the cell soon" warning, between a good cell and the lockout (one dim red blink, VDD under 2.75 V before measuring). Bench, 47 Ω in series: 3.1 V is right at this edge and gives G/R or a reading; 3.0 V locks out. Rarer causes: no samples, or a DMA overrun.
7. It prints one line per reading on USART1 TX (PD5, J1 pin 4 "T", 115200 8N1), then returns to standby.

**Dosimeter (long press, 2 s):**
- **Timing:** the CH32V003's auto-wakeup timer (AWU, clocked by the LSI) wakes it about every 30 s. Every second wake it takes a 1 s sample with the LEDs off. That averages about 165 µA, or about 2 mAh per 12 h night; 2 s samples measured about 300 µA.
  - The LSI is loosely trimmed, so at start the AWU period is timed against the core clock (`tick_ms`).
- **Dose:** NIOSH, 85 dBA for 8 h = 100 % with a 3 dB exchange: dose = (T / 8 h) · 10^((LAeq − 85) / 10).
  - LAeq is the energy average of the valid samples.
  - T is the elapsed AWU time.
  - With plugs, the dose is 12 dB lower, i.e. 1/16.
- **States:**
  - A triple click shows the dose: the whole bar blinks for 3 s with a period linear in the dose, 1 s at 0 % down to 0 at 100 %, so it stays lit from 100 % on. Bare ear only.
  - A long press stops it.
  - After 12 h it stops by itself. A triple click then still shows the last dose.
  - If fewer than half the samples were valid (low battery), it shows the invalid pattern instead.
- **Low-battery lockout:** at power-on and at every wake, before anything else that draws current, the firmware measures VDD on the 24 MHz HSI. Below `VBAT_LOCKOUT_MV` (2.75 V) it does nothing but sleep: a running dosimeter stops, with a low-battery end marker in the log, and a button press gets one short dim red blink. The reason: the V003 needs 2.7 V. On the bench, 2.8 V through 47 Ω (a tired cell) left the old firmware hung at power-on, drawing 3–4 mA with no LEDs, which burns the rest of the cell. The power-on LED sweep also stops early if VDD sags under it. Bench, 2026-10-20, supply through 47 Ω (a tired cell): 2.9 V locks out, sleeping at µA with a red blink per click; 3.0 V wakes but the capture load (~10 mA, ~0.45 V across 47 Ω) takes VDD under 2.7 V, so the reading is refused; 3.3 V measures. At 24 MHz without the PLL the capture draws less (at 3.3 V, VDD sags 19 mV under it instead of 62 mV), and it measures from 3.1 V; 3.0 V locks out, and the lockout reads 2709 mV there (`last_lockout_mv` in the swio button line): the wake load itself drops ~0.3 V across 47 Ω, so the lockout reading is real, not a settling error. Measure this without the programmer attached: its SWIO line back-feeds the board to about 3.3 V.
- **Output:** each sample prints a `dose_sample` line, and start / show / stop print a `dose` summary.
- **Flash log:** each run is also kept in the last 1 KB of flash (0x08003C00), so it can be read without a live UART. A start erases it. It holds a 12-byte header, then one byte per sample (0.5 dB steps, 0 = invalid; an overloaded sample gets a 0xFB byte in front, and its level is a lower bound) and an end marker (stopped / auto-off / low battery). That is about 1000 samples, about 17 h. To read it: take the cell out, connect the programmer and run `sudo make dose-log`. That runs `minichlink -r dose.bin 0x08003C00 1024`, then `tools/dose_log.py dose.bin`, which prints the run length, LAeq, the dose and a 10-minute table (`--all` for every sample; `--svg night.svg --note 6.4=drums` draws a graph). Reflashing keeps the log, as long as the firmware stays below 0x3C00 (`make check` tests this).

Example output line:

```
dbfob dBA=94.2 dBFS=-35.7 n=70313 peak=1873 pcm_peak=1510 overload=0 vdd_idle=3012 vdd_min=2941 light_us=38210 duty=112 cpu=31% overruns=0
```

## Signal chain

Everything below is in `src/dsp.c`. The same file is compiled into the firmware and into the host test.

| Stage | Rate | Implementation |
|---|---|---|
| PDM in | 1.5 Mbit/s | SPI RX-only master, CPOL 0 / CPHA 0 (SELECT = GND: DATA valid while CLK low, sampled on the rising edge) |
| CIC, order 4, R = 64 | → 23,437.5 S/s | Closed-form byte step: 4 table lookups per byte (`src/cic_tables.h`, in flash) |
| A-weighting | 23,437.5 S/s | 4 first-order high-pass sections (the A curve's real poles), then 1 biquad fitted to the rest: the 12,194 Hz pole pair, CIC droop, and matched-z error. Q13 constants. |
| Energy | per sample | Σ y², square by table (`SQ[]`), 64-bit accumulator |
| Level | once | Integer 10·log10, Q8 dB |

**No hardware multiplier.** The V003 has none, and at `-Os` GCC calls libgcc's software multiply for every constant multiply. `dsp.c` is therefore compiled at `-O2`, where constant multiplies become shifts and adds, and the one runtime multiply (the square) is a table lookup. `tools/check_hotpath.sh` fails the build check if a software multiply reappears in the capture path.

**Verified on the host** (`make test`, with UBSan on):
- The CIC matches a bit-by-bit reference exactly.
- The chain is within **0.02 dB of IEC 61672 A-weighting from 50 Hz to 8 kHz**, and 0.09 dB at 31.5 Hz and 10 kHz.
- **Band limit:** at 23.4 kHz samples nothing above 11.7 kHz is measured. A-weighting still counts the 12.5–20 kHz bands (−4 to −9 dB), so the fob reads low on sound with energy up there: about 0.2 dB on pink noise, 0.9 dB on white noise (hiss, air jets), less on music, whose spectrum falls faster. That is under the mic's ±1 dB tolerance, and the mic's own response is loose above 8 kHz anyway (datasheet +4/−2 dB at 8 kHz, +9/−2 dB at 15 kHz). Going to 20 kHz needs ~47 kHz samples: the 3 MHz mic clock (620 → 980 µA) and twice the CIC and filter work, about 130 % CPU at 24 MHz, so 48 MHz with the PLL and the higher capture current a weak cell cannot hold. Left for rev B.
- It is linear to within 0.12 dB from −60 to −6 dBFS.
- At −3 dBFS it has headroom: the peak intermediate uses 53k of the 131k that the 32-bit products allow.
- The simulated mic is a 2nd-order sigma-delta modulator.

**CPU**, from `make bench`: **11.3 M RV32EC instructions per second of audio** (about 39 per byte, about 168 per sample). The V2A core needs roughly 1.2–1.5 cycles per instruction, so this estimates **28–35 % of 48 MHz**. Measured at 48 MHz after the floor fix: 40–41 %. At 24 MHz, with no flash wait state: 65–66 %, no overruns (bench, 2026-10-20). The firmware measures the real ISR share and prints it as `cpu=`.

**Resources:** flash 10.1 KB of 16 KB, static RAM 256 B of 2 KB.

## Build

```sh
git submodule update --init         # ch32fun
make check                          # build + hot-path check + host DSP tests
make bench                          # optional: instruction count under qemu-riscv32
```

This needs `riscv64-elf-gcc` and `riscv64-elf-newlib` (Arch: `pacman -S riscv64-elf-gcc riscv64-elf-newlib`). The host tests also need `gcc`, `python3`, `numpy` and `scipy`, and `make bench` needs `qemu-riscv32-static`.

`make filters` regenerates `src/filters.h` and `src/cic_tables.h` from `tools/design_filters.py`. The script checks the quantized response against the A curve and fails if it is off by more than 1 dB.

## Flash

**Take the coin cell out first.** J1 pin 1 is wired straight to the cell's + terminal, and a programmer supplying 3.3 V would charge it (see [hardware/README.md](../hardware/README.md#programming)).

You need one programmer. minichlink detects either of these automatically.

| Programmer | J1 `+` | J1 `D` (SWIO) | J1 `G` | J1 `T` (UART TX) |
|---|---|---|---|---|
| WCH-LinkE | 3V3 | SWDIO | GND | RX |
| ESP32-S2 with [esp32s2-funprog](https://github.com/cnlohr/esp32s2-cookbook/tree/master/ch32v003programmer) | **3V3, never 5 V** (the mic's maximum is 3.6 V) | GPIO6, optional 10 kΩ pull-up to 3V3 | GND | GPIO7, through 1 kΩ. Not read by the stock firmware. The owner's build bridges it (1.5 Mbaud in) to UART0 TX at 3 Mbaud, which on a Saola-1 is the CP2102N USB-UART: [`tools/funprog-uart-bridge.patch`](tools/funprog-uart-bridge.patch). |

**B1 (CH32L103)** uses two debug wires instead of one. J1 is a Tag-Connect footprint on the back (pad map in [hardware/b1/README.md](../hardware/b1/README.md)): pad 1 VDD → 3V3, pad 2 SWDIO → GPIO6, pad 4 SWCLK → GPIO4, pad 3 GND. The same programmer firmware (5.x) tries one wire first and then two. The owner's programmer has the clock lead on **GPIO5**, so it runs a build with `SWCLK_PIN 5` in `ch32v003programmer/main/pindefs.h` (ESP-IDF 5.2.5; the stock binary will not find a 2-wire chip on it). Rev A boards work with either build.

Setting up the ESP32-S2 (once):
1. Hold BOOT while plugging it in.
2. From `esp32s2-cookbook/ch32v003programmer`, flash the prebuilt firmware:
   ```sh
   uvx esptool --chip esp32s2 -p /dev/ttyACM0 -b 460800 --before=no_reset --after=no_reset \
     write_flash --flash_mode dio --flash_freq 80m --flash_size 4MB \
     0x1000 build/bootloader/bootloader.bin 0x8000 build/partition_table/partition-table.bin 0x10000 build/usb_sandbox.bin
   ```
3. Connect the S2's **native USB**: this is where the programmer appears, not the USB-UART port. It enumerates as USB HID `303a:4004` ("CNLohr ESP32-S2 CH32V003Programmer").
   - On a board with only a USB-UART connector, such as the **ESP32-S2-Saola-1**, whose micro-USB is a CP2102N, wire a second USB cable to the header: D− → GPIO19, D+ → GPIO20, GND → GND.
   - Leave that cable's 5 V unconnected, and keep powering the board from its micro-USB.
   - Press EN after wiring.
4. Install `ch32fun/minichlink/99-minichlink.rules` into `/etc/udev/rules.d/` for access without root.

Then `make flash`. The firmware stays awake for 3 s after reset, sweeping the LEDs, so the programmer can reattach later. In standby SWIO is not answering; double-click the button or power-cycle to get a window.

### Reading the output

| Build | Output on | Read with |
|---|---|---|
| `make flash` (normal) | UART TX on J1 `T`, 115200 8N1 | Any 3.3 V USB-UART, or the WCH-LinkE's built-in one |
| `make flash PRINTF=swio` (bring-up) | The SWIO wire itself | `make monitor`, through the same programmer, ESP32-S2 included. No USB-UART needed. |

In the SWIO build, each `printf` waits up to about 200 ms when nothing is listening, so use it for bench work, not on a fob running from its cell.

### Noise-floor diagnostics (`DIAG=1`)

`make clean && make flash DIAG=1 PRINTF=swio && make monitor` builds the diagnostic version. Each double click then makes two measurements:
- a silent one with the mic at 3 MHz (`dbfob3`);
- the normal 1.5 MHz one, which also drives the LEDs (`dbfob`).

After each, a `_diag` line prints the A-weighted level below 8 kHz (`dBA_lt8k`) and below 2 kHz (`dBA_lt2k`), and the unweighted level (`dBZ`). This shows where the quiet-room floor of about 48 dBA comes from:
- If `dBA_lt8k` is far below `dBA`, the floor is hiss at the top of the band.
- If the 3 MHz `dBA` is lower, the low mic clock causes it.
- `cpu=` on the `dbfob3` line shows whether 3 MHz fits the CPU.

After the verdict data, the fob dumps 8 frames of 512 raw samples at each clock, which takes a few seconds over SWIO. Log the monitor (`sudo make monitor | tee floor.log`), then run `python3 tools/floor_spectrum.py floor.log`. It prints:
- the A-weighted and unweighted level per octave band;
- the share of the A-weighted energy in each band;
- the total rebuilt from the spectrum;
- the strongest narrow tones, which is how electrical interference shows up.

The extra filters cost CPU in both measurements. Run `make clean` before going back to a normal build.

## Bring-up checklist

Work down this list in order and record the numbers in `hardware/README.md`.

1. **Before power.** Check VBAT to GND is not a short. Check part orientation against the placement review.
2. **First power, from the programmer with no cell.** Run `make flash PRINTF=swio && make monitor`, then look for the boot banner with `vdd=`. The LEDs sweep G Y O R dimly.
3. **Mic capture.** Double-click the button in a quiet room and check:
   - `n` is about 70,300 (3 s × 23,437.5).
   - `overruns=0`.
   - `cpu=` is recorded. The estimate is 28–35 %, and anything under about 70 % is fine.
   - `pcm_peak` is well below 235,929 (the overload flag: 90 % of the 2^18 full scale).
4. **Level calibration.** Put pink noise at 85, 95 and 105 dBA from a reference meter at the same spot. Set `CAL_DB_Q8` from the mean difference, then repeat hand-held to get the hand-held offset.
5. **VDD reference.** Compare `vdd_idle` with a multimeter on VBAT and trim `VREFINT_MV`.
6. **Battery.** Feed J1 from a bench supply through about 30–50 Ω, to mimic a tired cell. Step down from 3.0 V and note where `vdd_min` crosses the V003's 2.7 V. Set `VBAT_MIN_MV` with margin and confirm the invalid pattern appears. Then repeat with real cells at different charge levels ([hardware/README.md § Power](../hardware/README.md#power-unqualified)).
7. **Light sense.** Record `light_us` in the dark, in room light and in daylight, then set `LIGHT_BRIGHT_US` and `LIGHT_DARK_US`. Check that the dark-room brightness (`DUTY_MIN`) is visible without lighting up the room.
8. **Standby current.** With the cell's path through a µA meter and the programmer disconnected, compare against the datasheet's 7.6 µA.

## Rev B (B1) port

[`b1/`](b1) is this firmware for the rev B stick ([hardware/b1](../hardware/b1/README.md)): a CH32L103F8U6 with an SPH0655LM4H-1 mic, on one AAA through a boost converter. The DSP in `src/` is shared unchanged, with the same 1.5 MHz mic clock and 23.4 kS/s.

**Status (2026-12-17): spot check, continuous dosimeter (format F tag log, 8 h auto-off, low-battery end) and hunter all work on board 1 and on the owner's fobs. Key rattle: measured in daily use, about 1 dB over a commute; the filter is left out by default.** Bring-up, 2026-11-29: First reading, quiet room, uncalibrated: `dBA=46.1 dBFS=-84.8 n=71069 pcm_peak=411 cell_min=1434 vdd_min=2993 light_us=12 duty=999 cpu=43% overruns=0`. So the capture, the DSP and the button work; the DSP takes 43 % of 24 MHz; VDD dips 27 mV during a reading. The floor is in the range of rev A's (about 48 dBA). A clap read 87.5 dBA and showed yellow steady with green blinking, as it should. `light_us=12`, the same covered and under a torch, says rev A's light sensor does not work here (see below). In so far: the spot check (double click, progress bar, two verdicts, ambient-light dimming), the low-cell lockout, Standby. Not yet: the dosimeter, its log, the tag, calibration in flash, the diagnostics build.

```sh
cd firmware/b1
make                               # compile
make flash                         # readings on USART1 TX (PA9, J1 pad 6), 115200 8N1
make flash PRINTF=debug && make monitor   # readings over the debug wires
```

To flash a sleeping board, hold its button down: it stays awake for up to 7 s. After power-on it is awake for 3 s.

The `PRINTF=debug` build never enters Standby: Standby switches the debug module off and the monitor would end at the first sleep. It polls the button instead, so it flashes at any time, draws milliamps all the time and is no use for current measurements. For readings from a board that really sleeps, use the normal build and a USB-UART adapter on J1 pad 6 (TX) and ground.

What had to change from rev A:
- **Standby ends in a reset** on this chip, where the V003 carries on after the sleep instruction. `main()` runs once per wake and ends in Standby, and nothing in RAM survives. The dosimeter will need its state kept elsewhere (backup registers or the retained 2 KB of RAM) and a wake by the RTC alarm in place of the V003's auto-wakeup timer.
- **Hunter mode (B1 only), 2026-12-10.** Click, then press and hold 2 s: the bar shows the sound at 22–62 kHz, above hearing, to find what is loud for a cat; any press or 5 min ends it, a dosimeter run is stopped first. The core runs at 72 MHz meanwhile, for a 4.5 MHz mic clock; blocks of 14.6 ms are captured and filtered ([src/hunter.c](src/hunter.c): CIC order 6 to 281 kS/s, elliptic high-pass order 8 at 22 kHz, low-pass order 4 at 62 kHz; [tools/design_hunter.py](tools/design_hunter.py), [test/test_hunter.py](test/test_hunter.py)), about 30 ms of CPU each. The bar compares with where it was started: for the first 0.8 s (green lit) it measures the room, then the first LED lights 3 dB above that and each next one 3 dB higher (3 at the owner's request, and with it the owner finds sources, 2026-12-10; 5 worked too. With a fixed floor 4 filled the bar close to a known source, 6 left only green and orange lit at a normal distance). A fixed first LED at −87 dBFS stayed lit in the owner's quiet room, which has ultrasound of its own; so start it away from the suspects, level smoothed over about 0.4 s and the bar redrawn every 0.2 s: the first captures read −88 to −90 quiet and −75 next to a source. **Runs on board 1 (2026-12-10):** with these settings the owner locates sources with it. With `PRINTF=debug` each block prints `hunt dBFS=… bar=…`. Background and measurements: [docs/ultrasound-hunter.md](../docs/ultrasound-hunter.md).
- **Settings and the clock from a phone, tag format G (2026-12-17, not yet tried on a board).** The firmware side of [docs/nfc-config.md](../docs/nfc-config.md); the page's side is in [docs/index.html](../docs/index.html).
  - **Four clicks** open a 60 s write window: yellow blinks once a second, and a press closes it. During a run, four clicks only blink red twice. A triple click now waits the 0.4 s click gap before showing the dose, to tell it from four.
  - **In the window** the fob polls FD (PB0). Half a second after the phone has gone, it powers the tag and reads the message area (blocks 1–0x36). It parses whatever a phone wrote ([src/tagmsg.c](src/tagmsg.c): any TLV and record form, prefix 04 or the scheme written out, either order). With a `mui.fi:c` record it applies the record, blinks green twice (red if the record is invalid) and closes. Either way it rewrites the message in its own layout: the part after `#` byte for byte, the settings record dropped. A read, or the page's "Restore the log", leaves the window open. A spot check also puts a phone's message back into the fob's layout, so a log restored outside the window is not mistaken for no log.
  - **Settings** (period, auto-off hours, calibration trim, earplug allowance, A/C weighting, hunter mode) live in the tag's block 0x37 as the same 13-byte record. They are read at every wake; blank or invalid means the compiled-in defaults.
    - The auto-off is clamped to a full tag: 615 samples (1.7 h at 10 s, 10.25 h at 60 s).
    - The message keeps 24 bytes of the 864 free (803 digits after the head), so the page can write the log back with its record behind it.
  - **The clock:** a record with the time sets the RTC to seconds since 2026-01-01 UTC (LSI timed against the core clock, as for a run). It then runs on in Standby; only a cell change stops it.
    - `rtc_start` no longer resets the backup domain, so setting the clock keeps a finished run's dose.
    - A run started with the clock set keeps the count, re-times the LSI, and counts from its start (`dose_t0`, in RAM; a run never passes through Standby).
  - **Format G** = F plus, after the spot, the weighting (A or B = C) and the run's start in 4 digits, minutes since 2026-01-01 UTC (`....` without the clock). `tools/tag_url.py` reads it.
  - **The lengths follow every sample** (one write of block 1 each), so a tap during a run shows it up to the last period.
  - **C weighting** (`-DDSP_CWEIGHT`, set in `b1/Makefile`; the DSP side is in [src/dsp.c](src/dsp.c)): `dsp_weight_c` comes from the settings and is taken at every `dsp_reset`. **Weighted hunter:** with the hunter setting on, click-then-hold follows the meter's level (1.5 MHz, 24 MHz, `dsp_take_dbfs_q8` every 50 ms) through the same baseline, 3 dB steps and smoothing, instead of the 22–62 kHz band.
  - **Cost:** flash 30,616 → 35,056 bytes, RAM 8,616 → 9,504 bytes (the message buffer for parsing).
  - **Host test:** [test/test_tagmsg.py](test/test_tagmsg.py), with the page's test vector.
  - **Standby with the clock running: about 0.3 µA more (board 1, 2026-12-18).** 1.5 V from the DP832A, 34461A on its fixed 10 mA range, NPLC 10, 30 s each, programmer clipped on: clock not set 20.29 µA mean (18.3–22.0), clock set by `CLOCK=1` 20.55 and 20.67 µA (18.7–22.2): inside the scatter. A `PRINTF=debug` reflash afterwards printed `clock set now=30326740`, 45 s behind the PC (the time from the build to the power-on), so the clock had run through Standby, a reflash and a button wake.
  - **To try on board 1** (`make flash CLOCK=1` sets the clock to the build's time at power-on, for the Standby current without a phone):
    - What Chrome on the Galaxy S22 writes: in the window the fob prints the tag's blocks as the phone left them (`cfg: block …`), then `cfg: message …` and `cfg: record …` (UART, or `PRINTF=debug`).
    - Four clicks by feel.
    - The clock against a phone over a night.
- **Key rattle (2026-12-14).** On a keyring the keys hit the case next to the mic. Two changes, neither tried on a board yet (the bench was off):
  - **Overload by share:** a dosimeter period is marked overloaded (logged as 100+) only if at least 1 % of its samples clipped (`DOSE_CLIP_SHARE`; the DSP now counts clipped samples, `dsp_t.clip_n`). Before, one clipped sample in the minute was enough, and one knock on the case made the whole minute 100+. Spot checks keep the old rule.
  - **Raw audio through the fob (2026-12-15, works):** `make flash PCM=1` streams the DSP's x after the A-weighting's four first-order high-pass sections (poles 20.6, 20.6, 107.7, 737.9 Hz; before its correction biquad, so not flat: the first version of this note said raw, which it is not; 3 bytes a sample, 23,437.5 S/s, 71.8 KB/s) over USART1 TX at 1.5 Mbaud by DMA, at power-on and on each double click, until a press. Through the programmer's GPIO7 bridge it arrives on the Saola's CP2102N: `tools/pcm_cap.py SECONDS out.bin` on the programmer host (DTR/RTS released, or the ESP32 stays in reset), then `tools/pcm.py out.bin -o out.wav` (float WAV, 1.0 = full scale = 131 dB SPL; lost packets, clipping, a level per second). First test on board 1, programmer-powered, case open: 4.9 s, no packets lost, a quiet room at 44 dB of that high-passed signal. For designing the key-rattle filter on recordings that include the case's coupling.
  - **Key rattle through the case has its own spectrum (2026-12-15, board 1 in its case, programmer-powered, 30 s takes in `recordings/`, not in git).** Per transient, the share of energy by band: keys knocking or shaken on the case put it at 0.3–5 kHz, peak 3–5 kHz (-4 dB of the event's energy there), the same keys jingled 30 cm away in the air above 5 kHz (-9 dB at 3–5 kHz, -4.5 dB above 8 kHz), like cutlery; claps sit at 0.7–3 kHz. So the case and board ring, and that is the signature: a linear discriminant on six band shares tells case keys from air keys 93 %/91 % of the time. Decay time and crest factor do not separate anything. Nothing clipped in any take, hard knocks included (peaks -21 dBFS), so clipping was not the mechanism here. `tools/rattle.py` runs a filter on them (per 2.7 ms frame: 12 dB over the median of the last second's non-rattle frames and the discriminant says keys → the reference's energy, plus 22 ms of ring) and scores it by LAeq on the second half of each take, trained on the first. At 3 % of real frames let through: knocks in a quiet room 82.4 → 64.4 dBA (background 40), shaking 65.6 → 58.3; knocks over music at 74 dBA +9.5 → +3.2 dB, at 84 dBA +2.5 → +0.4. The cost: real sound loses 0–0.7 dB (cutlery, glass, keys in the air), claps 3 dB, the phone's music at 104 dBA 1.1 dB. Synthetic mixes, one set of keys, one case, 30 s of each sound: a first look, not a design.
  - **Case damping test, owner's keyring fob (board 3) in its case (2026-12-15, `MARK=1 DOSE_PERIOD=10 RATTLE=0`, one click between steps, 1 min each, median of the 10 s samples):** untaped → taped with self-amalgamating rubber tape over the case, mic hole open. Quiet 44 → 44 dBA; knocking keys on the case 84 → 78 (−6 dB); shaking the keyring 80 → 81 (no change); music at a fixed spot 77 → 76 (−1, within the 2 dB spread; the owner's meter read 72 dBA slow there, and 50 at the quiet music level where the fob read 55: board 3 reads about 5 dB high, to check side by side with Leq). So damping the shell helps knocks; the shaking noise is keys hitting each other next to the fob, which neither tape nor a case filter touches. In the dose: 80 dBA is 0.07 % of the daily allowance a minute, so handling hardly counts unless it goes on for long; it shows mostly in the minute graph and the quiet-night average.
  - **Two fobs in daily life (2026-12-16 and 17, both on the normal build, 60 s, rattle filter on, format F):** board 3 on the keyring, #2 without keys, started together. Side by side first (5 min, 73–76 dBA music): within 0.7 dB a minute. Evening, both in a backpack, in separate pockets: board 3 under two layers of fabric, #2 under one, closer to the outside; 1.35 h. Together for the first 13 min within 1 dB a minute. After that #2 read 3–5 dB higher, steadily: LAeq 70.6 against 65.2 dBA. The filter took 3–4 dB off #2 (no keys) in the 10 min blocks while walking, probably the bag bumping, and nothing off board 3 after the first block (the start handling). Next morning, bus, walking, a bar, walking: board 3 on its keyring in the right trouser pocket, #2 in the left, 1.37 h. LAeq 75.8 against 75.3 dBA; most minutes within 2 dB. The filter took 0–1 dB a block off board 3, and 83 → 80 dBA in the last block, where #2 read 79; nothing off #2. So which pocket the fob is in, and how many layers cover it, moves the level more (up to 5 dB) than the keys do over a commute (about 1 dB raw, 0.5 dB filtered). The filter took about what the keys or the bag added, without visibly cutting real sound; the last block's 3 dB may as well be board 3's pocket facing the street. **Decision (owner, 2026-12-17): the filter is off by default.** Handling adds about 1 dB over a commute, less than the pocket does, and a filter that can hide real impulses (claps, snares, fireworks) is a bigger risk to a dosimeter than the keys. With it off, format E's raw digit equals the level.
  - **The rattle filter in the firmware (2026-12-15, `src/rattle.c`; off by default since 2026-12-17, see the two-fob runs above: `RATTLE=1` builds it in, `PCM=1` builds never do).** The per-frame model above needs six band filters per sample, which do not fit next to the DSP at 12 MHz (61 % CPU). So the firmware judges events instead (`tools/rattle_fw.py` is its model): the DMA interrupt only keeps the last 1024 samples and each 2.7 ms frame's A-weighted energy; the main loop, a few frames behind, tracks a reference by a median tracker (±0.1 dB a frame) and, at a frame 12 dB over it, runs the six sections once over a 512-sample window scaled to its peak and a discriminant on the band shares. A rattle event's frames, up to 16 (44 ms, then the next one is judged anew), get the reference's energy, taken off the period's energy in `dose_period()`, which prints `rattle raw_dBA=… events= rattle= lost= cpu=`. The model calls the C code for the band shares, and `test/test_rattle.py` checks the whole filter against the model on the recordings (events, verdicts, energy removed: equal). Model scores, trained on first halves, 10 % of real events let through: knocks in a quiet room 86.8 → 77.3 dBA, shaking 71.6 → 66.6; knocks over music at 75 dBA +12.8 → +5.8 dB, at 85 dBA +4.5 → +2.1; real sound alone loses 0.0–0.3 dB (claps, cutlery, glass, keys in the air, music). On board 1 (`RUN=1 DOSE_PERIOD=10 PRINTF=debug`, quiet room): no overruns, 2.7 % CPU, raw and filtered level the same (47.3 dBA). `lost` is about 94 frames a period: the period's own work (tag write, debug prints) holds up the main loop for about 0.25 s, longer than the ring, and those frames are not judged. RAM 14.0 KB of 20. Keys knocked on the bare board on the bench (same build, 10 s periods): the first version took nothing off, since a judgement takes about 20 ms of the main loop (7 frames) and its "fallen behind" test, set by the 16-frame sample ring, skipped every event. Now the 32-frame energy queue sets the limit, and only the judgement needs the window still in the ring (else `late`, counted as real). Then: raw 84.6–91.1 dBA, filtered 79.2–88.4 (−2.7 to −6.9 dB a period), 60–70 % of events called rattle, 5–12 a period `late`, no overruns. The main loop is then busy 45–66 % of the time while keys knock (2.6 % when quiet): a cost to the battery only while the keys rattle. The levels here are A-weighted as the firmware weights them: the PCM stream is x after the A-weighting's four high-pass sections, so only the correction biquad is applied on the computer (an earlier version of `rattle.py` weighted it twice).
  - **Recording for a filter:** `make flash FEAT=1 PRINTF=debug` streams 30 s of feature frames over the debug terminal at power-on and on each double click: per 2.7 ms, the A-weighted, high-frequency (first difference) and unweighted level and the clipped count. `tools/feat.py` reads the log, prints each capture's LAeq with and without a prototype rattle filter (a frame 12 dB over the last second's median with a 6 dB higher high-frequency share is replaced by the median, plus 30 ms of ring), and `--svg` draws it. Wanted: keys alone, loud music alone, music with keys, the fob on its keyring. Whether the debug terminal keeps up with 1.5 KB/s is not known yet (`drop=` in the `feat end` line).
- **The low-battery end works (board 1, 2026-12-13, `PRINTF=debug RUN=1 DOSE_PERIOD=10`, the DP832A lowered from 1.5 V to 0.80 V during a run).** The cell under load read 1152..1491 mV in the period of the drop (valid), 791..1175 (invalid: under `CELL_MIN_MV`), then 752..817: under `CELL_LOCKOUT_MV` all period, so the run ended with the low-battery mark. The tag read back `#DBD…JJJJAA`: 6 samples, the last two invalid, "low battery". The converter held VDD at 2.99 V with the cell at 0.75 V. The button during a run works (same day, same build): double click (spot check, written to the tag as fresh, the run goes on), triple click (dose show), long press (stop, then start a new run). The page showed a fresh spot from a format D tag only as a line, not large: it took only C as fresh; fixed.
- **First long continuous run, board 1 (2026-12-13, 13:20 to 19:00, cut short by powering the bench off).** 5 h 39 min at 7.66 mA mean at the 1.5 V cell, programmer attached ([docs/logs/2026-12-13-b1-continuous-current.csv](../docs/logs/2026-12-13-b1-continuous-current.csv): unix time, mean, min, max mA per second, 34461A at 20 readings/s). Steady between the periods' ends; at each one a brief peak of 10–11.8 mA (the tag write), 339 of them, one every 59.9 s by the LSI RTC. The 8 h auto-off was not reached.
- **Tag format D: cell voltage and temperature every 10 minutes; auto-off at 8 h (2026-12-13).** After every 10 samples the tag gets two more digits for those 10 periods: the cell under load (mean of the once-a-second readings, 700 + 20 n mV) and the MCU die's temperature (n − 30 °C), from the internal sensor (ADC channel 16) and its factory point at `TS_BASE` (board 1: 0x001a05bd, 1469 mV at 26 °C) with WCH's −4.3 mV/°C. The page draws them in a second chart under the night's; `tools/tag_url.py` lists them; formats B and C still decode. The spot check's "when" counts samples, not digits. Board 1, `RUN=1 DOSE_PERIOD=10`: 12 periods, tag `…JJKOn6MP` read back as 1.48 V (1470 mV measured) and 28 °C. The die read 27–28 °C on the bench, a few degrees over the room: a one-point factory calibration, so check it once against a thermometer (cold outdoors is the case of interest). The run now stops by itself after 8 h (`DOSE_MAX_S`).
- **Tag format E: the level before the rattle filter, every 10 minutes (2026-12-15).** A third digit after the cell and the temperature: the mean level of those 10 periods before the key-rattle filter (`src/rattle.c`), over the valid ones, coded as a sample (63 if any overloaded; with `RATTLE=0` it is the level itself). The page adds a line with how many dB the filter took out over the run; `tools/tag_url.py` lists raw / filtered per group. Cost: 13 digits per 10 periods instead of 12, so the tag holds about 10.9 h at one a minute (11.7 before); the 8 h auto-off is unchanged. For comparison runs: one fob on the keyring, one in another pocket. **Format F (same day):** the spot check gets a fourth digit, the MCU's temperature when it was taken (n − 30 °C), which the page shows small under the level. A tag that still holds an older run (A–E) is left alone by a spot check until the next run starts, since its spot has the other layout.
- **The dosimeter measures continuously (2026-12-13).** It replaces the sample of 1 s a minute. During a run the fob does not go to Standby: `nap()` calls `dose_listen()`, which captures at 12 MHz, asleep between DMA interrupts, LEDs off, and reads the supply once a second. At each period's end by the RTC (`DOSE_PERIOD_S`, 60 s) `dose_period()` takes the DSP's accumulators (energy, sample count, peak, overruns) with the DMA interrupt held off, without resetting its filters, and logs the period's level to the tag and the dose as before: same tag format, same page. A press pauses the capture and goes back to 24 MHz while it is handled (button timing, spot check, dose show, stop); the period then covers the rest of the minute, and a spot check in the middle loses nothing (the accumulators are moved aside at every pause). A period with overruns, no samples or a sagging supply is invalid; a period whose best cell reading is under `CELL_LOCKOUT_MV` ends the run with the low-battery mark (end D). The RTC alarm and Standby wake are no longer used during a run. `make flash RUN=1` starts a run at power-on, for the bench. Board 1, `RUN=1 DOSE_PERIOD=10`, programmer attached: every 10 s period 46.0–46.2 dBA in the quiet room, no overruns, n = 234,500 samples per period against 234,375 expected (all of it measured; the first period is shorter by the filters' settling); 7 periods in the tag, read back by `tools/tag_url.py`; 7.79 mA at the cell steady, a small bump at each tag write: about 7.6 mA without the programmer, 61 mAh per 8 h, 91 mAh for a full 12 h run. Not yet tried: a long run, the button during a run, the low-battery end.
- **Dosimeter: works on board 1, with the wake from Standby (2026-12-05; replaced by continuous measuring, above).** With `DOSE_PERIOD=10` the alarm woke it every 10.0 s, twelve times in a row; each wake lasts 1.2 s at 13.5 mA (1.5 V, at the cell), and Standby between them draws 20 µA, the same as with the LSI and the RTC off, within the 100 mA range's resolution. At one sample a minute that is about 290 µA on average, 3.5 mAh per 12 h night. A full 12 h run on board 1 (2026-12-06 to 07) ended by itself: the owner saw the wakes stop on the bench meter after 12 h. Its log was not read: a long press "to see what it did" started a new run, which wiped the tag. Since then, after a run that ended by itself, the first long press only shows the dose (as a triple click does) and the next one starts a new run; that guard is not yet tried on a board.
- **Dose log in the NFC tag, as the address a phone opens: works on board 1 (2026-12-05).** A run of about a minute at 10 s, then a tap with a Galaxy S22, opened the page with that run drawn. A full night's log is not yet read from the tag (see above). The tag hands a phone `https://fob.mui.fi/#C<period><end><spot><one character per sample>`, and [docs/index.html](../docs/index.html), served by GitHub Pages under the project's own subdomain (the account's Pages domain is set to one that does not point at GitHub, so the `github.io` address only redirects there), draws the night from it: no app, and it works with the cell dead. What follows the `#` is never sent to a server. A sample is one base64url digit in 1 dB steps (38 to 99 dBA, with codes for invalid and for 100 or more), so 12 h at a sample a minute is about 750 characters, and the tag holds 841 samples. Each sample rewrites one 16-byte block; the message's lengths are updated every 10 samples and at the end, so a tap during a run shows it up to the last update. A run under 229 samples is padded with `.`, since the tag's long length form needs 255 bytes. A low-battery stop writes no end mark yet. A tag fresh from the factory has no capability container, so a phone ignores it (board 2, the first one that never ran `b1-test`): the firmware writes it at the start of a run, and with `DEMO=1`.
- **The last spot check in the tag too (2026-12-12, not yet tried on a board).** Every spot check writes three characters into the address: its level, and how far into the run it was taken (or that it wasn't taken during this run). The page shows it above the run: the level, its colour for bare ears and with earplugs, and a ◆ on the chart if it was taken during the run. With no run in the tag yet, a spot check writes an address with only the spot. A starting run keeps the last spot, marked as taken before the run. A tag holding a run in the old format (`#A`, before this change) is left alone until the next run, so an older log isn't lost to a spot check. The page and `tools/tag_url.py` still read `#A` and `#B` addresses.
- **Continuous measuring, first bench test (2026-12-13, `make flash CONT=1`, board 1, 1.5 V from the DP832A, 34461A on its fixed 100 mA range at 20 readings/s, programmer off).** For a continuous dosimeter (every second measured, at most 8 h) instead of a 1 s sample a minute. At the cell: measuring with the CPU busy-waiting, as now, 13.66 mA; with the CPU asleep (WFI, Sleep mode) between the DMA interrupts 10.98 mA; asleep with the interrupt skipping the processing 8.87 mA; awake and idle 11.3 mA. So sleeping saves only 2.7 mA (20 %), the processing costs about 2.1 mA, and most of it is a floor of about 8.9 mA with the clock, the mic and the DMA running. At 11 mA an 8 h night is about 88 mAh, roughly 11 nights on an alkaline AAA, against 3.5 mAh for a sample a minute. Sleeping did not hang the L103 (on rev A it had). The clock stays at 24 MHz: the mic's clock is the core's / 16, and a slower one would cut the band. Not known yet: what the 8.9 mA floor is made of (the ADC left on, the LED timers, peripheral clocks, the PLL, the mic itself). Standby read 5–7 µA in this run, against 16–19 µA before: not explained yet.
- **What the continuous-measuring floor is made of (2026-12-13, `make flash CONT=1`, board 1, same bench, flashed and run by the programmer from x1gen6 with it left on the board, which adds about 0.2 mA).** The CONT build now runs a list of 8 s phases by itself at power-on and then stays awake, so the programmer can reflash it at any time; to reset a board that is in Standby, switch the supply off for 10 s (2 s is not enough, the boost's capacitors hold VDD up). Currents at the cell: measuring busy 13.85 mA; asleep (WFI) 11.13; asleep without the processing 9.07. From there: the ADC being left on costs 1.8 mA, 0.9 for ADON and 0.9 for the temperature sensor and Vref buffer (TSVREFE); reading it every 50 ms costs nothing extra. The LED timers and the other peripheral clocks cost under 0.1 mA. The mic running costs 2.0 mA (0.1 mA powered without a clock), and the SPI clock and DMA 0.6 mA. What is left, about 4.6 mA, is the core asleep at 24 MHz with the HSI, the PLL and the flash on, and the boost. A halted core (the programmer flashing) draws 4.3 mA. So the ADC is now off between readings (see below).
- **The ADC is on only during a reading (2026-12-13).** `adc_on()` / `adc_off()` around the supply and light readings. A reading 0 to 1000 µs after power-up matched one with the ADC left on, within the 7 mV noise, so the 10 µs wait (a plain loop: the lockout reading runs before SysTick is set up) is margin. Board 1, programmer attached, at the cell: awake idle 11.5 → 9.85 mA; measuring busy 13.85 → 12.14 mA; measuring asleep between DMA interrupts 11.13 → 9.5 mA. So continuous measuring is about 9.3 mA without the programmer, about 74 mAh per 8 h night. Readings unchanged: vdd 3.02 V idle and 2.98 V under load, 46.1 dBA in the quiet room either way, cpu 43 %, no overruns; light 330–350 mV on the bench.
- **A cheaper DSP on B1 (2026-12-13).** Timed on board 1 by `cont_bench()` in the CONT build: `dsp_feed` on 1024 blocks of 64 pseudo-random PDM bytes, in cycles per block (the budget at 1.5 MHz is 8192). The closed-form CIC as written for the V003: 3606. The squares by the hardware multiply instead of the V003's table: 3405. The CIC in two stages, H64(z) = H8(z) H8(z^8), with stage 1 as four table reads per byte (`DSP_CIC_2STAGE`, 2 KB of tables, set in `b1/Makefile`): 2996; with its 8-byte loop unrolled: 2480, 31 % less in all. The output is the same to the bit (test/test_dsp.py checks it against the reference CIC, with and without DSP_DIAG, and `DSP_CFLAGS=-DDSP_CIC_2STAGE python3 test/test_dsp.py` runs the whole suite on it); rev A's build does not change. Tables in RAM instead of flash were slower (3700). On the board: cpu 43 → 30 %, 46.0/46.1 dBA in the quiet room as before, no overruns; measuring asleep between DMA interrupts 9.5 → 8.83 mA at the cell with the programmer on (busy-waiting stays at 12.16 mA: the core runs anyway). So continuous measuring is now about 8.6 mA, about 69 mAh per 8 h night, against 11 mA this morning. At 12 MHz it would be 7.86 mA against 8.59 at 24 MHz (round-3 phases), and the DSP would take about 60 % of the CPU instead of 90 %.
- **Measuring at 12 MHz, asleep between DMA interrupts: now the default (2026-12-13).** `measure()` (spot check, dosimeter sample) switches HCLK to 12 MHz (AHB /2) and SPI to /8 for the measurement, so the mic stays at 1.5 MHz and the samples are the same, and sleeps (WFI) between DMA interrupts; then it goes back to 24 MHz. Hunter keeps its own 72 MHz. Board 1, CONT=1 round 4, 8 s per measurement, quiet room, programmer on: 24 MHz busy 12.0 mA, 24 MHz WFI 8.82, 12 MHz busy 8.68, **12 MHz WFI 7.85 mA**; level 45.8–46.2 dBA in every case, also with the LED bar lit dim (12 kHz PWM at 12 MHz) and at 50 % duty (the worst ripple); cpu 61 % at 12 MHz, no overruns. A measurement runs about 1.5 % longer at 12 MHz (the supply readings between the waits take longer). It saves more here than in round 3 (0.73 mA) because the LED timers and the ADC also run at half speed. Continuous measuring this way would be about 7.65 mA without the programmer, about 61 mAh per 8 h night.
- **A lower clock for continuous measuring (2026-12-13, CONT=1 round 3, same bench).** All asleep between DMA interrupts with the ADC, LED timers and unused clocks off. HCLK 12 MHz (the PLL's 24 MHz through AHB /2) with SPI /8 keeps the mic at 1.5 MHz, so the samples and the band do not change. Without processing: 24 MHz 7.21 mA, 12 MHz 6.47 mA. With processing: 24 MHz 9.25 mA (cpu 45 %), 12 MHz 8.52 mA (cpu 90 %, no overruns, the same level within 0.2 dB in a quiet room). So 12 MHz saves 0.73 mA (8 %); the processing costs the same 2.05 mA at either clock (the same work in twice the time). For the floor alone: the 8 MHz HSI without the PLL, mic at 2 MHz (SPI /4), 6.40 mA; mic at 1 MHz (SPI /8), 5.40 mA, but 1 MHz would cut the band. At 90 % CPU there is no room left for anything else in the loop (LEDs, ADC, the tag, the log), so 12 MHz is not worth it on its own; making the processing cheaper would save more, at either clock.
- **A fresh spot check comes first (2026-12-12, not yet tried on a board).** For a minute after a spot check, the page opens with its level in large type on its band's colour, bare ears and with earplugs; then the dosimeter's state if a run is going ("Dosimeter running, 2 h 30 so far", and the dose so far). After that minute the spot moves down to a line under the run's chart. The page has no clock, so the fob marks the spot old: it stays awake for that minute after a spot check, polling the button (a press still works as usual), and then sets a bit in the spot's field (format `#C`). Standby would lose the count, and the RTC runs only during a dosimeter run. The minute awake costs current (not measured yet: the core polling at 24 MHz, a few mA), roughly 0.1 mAh per spot check. A reset during the minute is caught at power-on.
  - Tried first, on board 1: the same log as raw bytes after the short URL (7 samples read back whole), and a 700-character URL written by a test build, which the phone (Galaxy S22) read.
  - `make flash DEMO=1` writes rev A's example night (643 samples, auto-off) to the tag at power-on, to show or try the phone side without a night's wait. The next dosimeter run overwrites it.
  - `make flash DEMO=2` writes only the page's bare address, as the plain short record: it tells a phone that cannot couple to the antenna from one that does not take a run's long record. A Galaxy S22 and the newest iPhone open both demos (2026-12-09), so iPhones take the long record.
  - On the bench the fob prints the address at power-on (`tagurl` line); the log is in the tag, so flashing the debug build to read it does not lose it:

    ```sh
    cd firmware/b1
    make flash PRINTF=debug && make monitor                  # copy the `tagurl` line's address
    python3 ../tools/tag_url.py 'https://...' --all          # or open the address in a browser
    ``` In the debug build: Start, a sample per minute, show and stop all work: 3 samples in 127 s, LAeq 52.2 dBA, dose −56 dB. The LSI measured 33.8 kHz. The RTC clock has to be enabled in a write of its own, after the source is selected: written together, the enable bit did not take. Its state lives in the ten backup registers and its time in the RTC, which runs from the LSI; the LSI is measured against the core clock at the start so that the RTC counts seconds. The RTC's alarm wakes Standby once per `DOSE_PERIOD_S` (60 s; `make DOSE_PERIOD=10` for the bench) through EXTI line 17, set up the way the tag's FD line was. A power-on or the reset after flashing ends a run. The dose log is not ported. To find out on board 1: whether the LSI runs on in Standby and the alarm wakes it, and what Standby draws with both on.
- **The button** is on PA0 = WKUP, to VDD: its rising edge wakes Standby without EXTI.
- **Battery checks read the cell** (PA7), not VDD, which the converter holds at 3.0 V. A reading is refused if the cell drops under 0.9 V or VDD under 2.8 V during it; under 0.85 V at a wake the fob only sleeps. All three are first guesses.
- **ADC** without the RSTCAL/CAL sequence, offset from the internal calibration channel (see the B1 bring-up log).
- **The USB-PD pull-downs are switched off** at every start (Standby draws 1.75 mA otherwise).
- **Light sense through another LED.** Rev A reverse-biases D4 through its cathode pin and times the discharge. On B1 that pin is PA10, which shares its pad with the USB-PD pin PB7, and the pad leaks about a microamp even with the pull-down off: released at 3 V it reads low after 12 µs whatever the light, and with the LED's anode side open as well (board 1; with the pull-down on it is under 1 µs, with the anode held high it stays up). Photocurrent is nanoamps. So D4's cathode is just held low, and D3 (red, on PA1 = ADC channel 1) is the sensor: discharged, left open for 10 ms, then its voltage is read. On board 1 at a lit desk it reads 352 mV under a thumb, 987 mV in room light and 1254 mV under a phone's torch. In darkness it reads 345 mV, the same as under a thumb: the pin's own leakage charges the junction during the 10 ms, so that is the floor. Thresholds: full brightness from 900 mV, minimum under 450 mV. What it reads in dim light (a club) is not known yet. Dimming to the minimum in darkness is confirmed by eye.
- **LEDs** on TIM2 CH2–4 and TIM1 CH1. At minimum brightness green gets at least 4 counts of 1000 (the others 16): at 1 it barely showed. The green one's duty is cut to about a tenth (25/256), since it was far brighter than the others in bring-up: to be matched by eye. The other three get about 0.5 mA at full duty (2.2 kΩ), so anything much under full duty is hard to see in room light.
- **ch32fun's `TIM_TypeDef` is wrong for the CH32L103** (pinned 91032ac): WCH's header overlays `CHxCVR_TIM4` and `CHxCVR` in unions, ch32fun's lists them one after the other, so `CH1CVR`…`CH4CVR` and `BDTR` sit 4 to 16 bytes too high. Found on board 1: only the write meant for the third LED did anything, and it lit the green one. The firmware addresses these registers by offset. The DMA, SPI, RTC, BKP and USB-PD blocks compare equal to WCH's header.
- **Calibration constant** 131 dB for 0 dBFS (the mic's −37 dBFS at 94 dB SPL), untrimmed.

Checked on board 1: both mic clock edges read the same in a quiet room (46.7 dBA default, 46.6 with `CPHA=1`), so the default stays; the DSP takes 45 % of 24 MHz with no overruns.

Current of the normal build on board 1, at the cell terminals, 1.5 V (2026-11-29):

| State | Current |
|---|---|
| Standby, between events | 19.7 µA |
| Awake at 24 MHz, nothing else (button window, verdict in green) | 11.3 mA |
| Measuring, LEDs at minimum | 13.6 mA |
| Measuring, bar full at full brightness | 16.5 mA |
| One spot check, 6.4 s awake | 78 to 83 mA·s (0.022 mAh) |
| Single click | 0.7 s awake |
| Long press | 2.9 s awake |

A spot check costs as much as 70 minutes of Standby. Standby is 0.47 mAh a day, so the cell's shelf life decides, not the use. The 11.3 mA with the CPU only waiting is where to save, if ever: the 1 s of button timing and the 2 s of verdict run at 24 MHz for nothing.

To check on the first run (all marked `BRINGUP` in `b1/dbfob_b1.c`): which clock edge to sample the mic on (`make flash CPHA=1` for the other), the DSP's CPU share at 24 MHz, the mic's start-up time through R8/C6, the light sense and its thresholds (`light_mv=` covered, in room light and under a torch), that a button held down for more than 7 s still lets the board reach Standby, and the current of a spot check.

## Not done yet

- **Key rattle filter (B1): off by default (2026-12-17).** Built, tested on the bench and in two commutes; the keys add about 1 dB to a commute and the pocket up to 5, so it stays out (`RATTLE=1` to try it).
- Die temperature against a thermometer (one-point factory calibration, read 27–28 °C on a bench at room temperature; 12 °C in a backpack outdoors).
- Calibration with the mic foam fitted: board 3 read about 5 dB over the owner's meter in the tape test (77 against 72 dBA slow), but the spot checks of board 3 and #2 matched it closely at the start of the two-fob runs.
- Board #2 still runs 88dcd00 (rattle filter on, `_` misread in the spot's "when"); reflash it with main. Board 3 is on main (2026-12-18).
- Storing calibration constants in flash, instead of setting them at compile time.
- Pocket (occlusion) detection.
- A clip heuristic beyond the PCM-peak flag, which is not validated as a safeguard.
- Logarithmic brightness mapping.
