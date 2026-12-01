# B1 case: the mic port, simulated

The case is not printed yet, so the port's response is computed, not measured. This folder has the models, their results, and what they changed in the design. **Nothing here is a measurement.** The first printed case decides; [what to measure](#to-measure-on-the-first-print) is below.

![response](response.png)

Pressure at the board's sound hole relative to the free field, from the 3D model of the real nose. 0 dB is a port that changes nothing. The dotted line is the firmware's Nyquist frequency (11.7 kHz).

## What came out

1. **A forward port resonates in the audio band, whatever its shape.** The sound hole is 4.4 mm behind the board's end and the nose needs 3.2 mm in front of that, so the port is a cavity about 8 mm deep with the mic at its closed end. Open, it peaks near **12.5 kHz at about +22 dB**, and is already +2.8 dB at 4 kHz and +10 dB at 8 kHz. The A-weighted level of pink noise would read about 7 dB high with the nose at the source.
2. **The mouth's size matters little, the depth matters.** In 3D: mouth 7 mm wide, peak +29 dB; 12 mm, +22 dB; 13.5 mm or cut open downwards, +20 to +21 dB; all at 12.5 kHz. A nose 2 mm shorter moves the peak to 15.5 kHz and takes 2 dB off at 8 kHz, but then the front shell has no wall left at the board's corners.
3. **Resistance at the mouth removes the resonance.** A layer with about 1600 Pa·s/m across the mouth (air's own impedance is 413) leaves +1.5 dB at 4 kHz and +3.9 dB at 8 kHz on the nose, and within ±1 dB to 12.5 kHz from the side. That is what a hole flush in the nose's tip would give (+1.3 and +3.6 dB in the axisymmetric model): the body's own diffraction, which no port on a 15 mm stick avoids. Pink noise then reads +1.4 dB high on the nose, 0.0 from the side.
4. **Without the layer the port is a horn for ultrasound:** +15 to +20 dB from 14 to 25 kHz on the nose, 8 to 10 dB less from the side. Above 25 kHz this geometry is not computed yet; an earlier funnel of the same depth held +16 to +18 dB on the nose to 40 kHz.

So the port got a **seat for a felt plug**: plug in for the meter, plug out for the [ultrasound hunter](../../../docs/ultrasound-hunter.md).

| | 1 k | 2 k | 4 k | 6.3 k | 8 k | 10 k | 12.5 k | 16 k | 20 k | 25 k | pink, A |
|---|---|---|---|---|---|---|---|---|---|---|---|
| no plug, nose at the source | 0.2 | 0.7 | 2.8 | 6.5 | 10.3 | 16.4 | 21.9 | 16.1 | 15.2 | 20.0 | +6.7 |
| no plug, side on | 0.0 | 0.1 | 1.3 | 4.3 | 6.7 | 11.8 | 16.9 | 9.4 | 7.7 | 11.7 | +3.6 |
| felt 400 Pa·s/m, nose | 0.2 | 0.8 | 2.8 | 6.4 | 9.5 | 12.8 | 13.3 | 11.5 | 11.5 | 13.6 | +4.4 |
| felt 800, nose | 0.2 | 0.7 | 2.5 | 5.6 | 7.7 | 9.4 | 9.6 | 8.8 | 8.9 | 10.0 | +3.1 |
| felt 800, side on | 0.0 | 0.1 | 1.1 | 3.3 | 4.1 | 4.8 | 4.6 | 2.1 | 1.6 | 2.8 | +1.2 |
| felt 1600, nose | 0.1 | 0.5 | 1.5 | 3.1 | 3.9 | 4.7 | 5.1 | 5.0 | 5.2 | 5.6 | +1.4 |
| felt 1600, side on | −0.1 | −0.2 | 0.0 | 0.8 | 0.3 | 0.1 | 0.1 | −1.7 | −2.1 | −1.2 | 0.0 |

dB over free field. "Side on" is the mean of the wave arriving on the back and on the front face. "Pink, A" is what the A-weighted level of pink noise reads too high in the firmware's band (to 11.7 kHz). `python report.py` prints this table from `results/`.

## The port as drawn

- A funnel from the sound hole to the board's end (1.9 mm² to 31 mm² over 4.8 mm), then a straight mouth 9 mm wide and 7.5 mm high through the nose, 0.8 mm wider than the funnel's end at each side and 1.4 mm deeper below (flush on top): the step is the felt's seat.
- The plug: felt 2 mm thick, cut to the mouth's shape (`felt_plug_mm` in the build report), pushed in to the step. No glue.
- **Which felt is not known yet.** The number wanted is its flow resistance, 1000 to 2000 Pa·s/m in all; shops don't state it. Dense wool felt of 2 to 3 mm should be in that range, a thin craft felt well below it. The fob can measure it: the level of a steady 8 or 10 kHz tone, nose at the source, with the plug and without.

| Plug's resistance, Pa·s/m | Level drops by, at 8 kHz | at 10 kHz |
|---|---|---|
| 400 | 0.8 dB | 3.6 dB |
| 800 | 2.6 dB | 7.0 dB |
| 1600 | 6.4 dB | 11.7 dB |

## The models

- `horn_3d.py`: Helmholtz equation, finite elements (P2 tetrahedra), on the air around the real nose: `acoustic_air()` in `../make_case.py` exports half a ball of air less the case's outer form with the port. Rigid walls, a plane wave arriving in the stick's mirror plane from six directions, a first-order absorbing boundary on the ball (35 mm radius to 12.5 kHz, 22 mm above). It gives the pressure at the sound hole with the hole blocked, and the impedance the hole sees.
- `horn_axi.py`, `run_axi.py`: the same for a body of revolution with a conical horn on its axis. Seconds per shape; this is what the shapes were searched with. It agrees with the 3D model on the peak's frequency and within about 2 dB on its height for a mouth of equal area.
- `mic.py`: the board's 0.6 × 1.6 mm hole and the mic behind it as lossy tubes and a cavity. The mic's insides are not published and the values are guesses, so the results above leave the mic out. Loading the port with it changes them by less than 0.5 dB up to 20 kHz, and by up to 3 dB just above the mic's own assumed resonance (21 kHz).
- The felt is air with a flow resistance and nothing else (density ρ(1 − iσ/ωρ)). Real felt also has a frame and its own high-frequency loss.

**How far to trust it:** the side-on curves step by about 2 dB between 12.5 and 14 kHz, where the ball of air changes from 35 to 22 mm. That step is the absorbing boundary, not the port, and it is the size of the model's own error above 12.5 kHz from the side. On the nose the two meshes meet within 1 dB.

**What the models leave out:** losses at the walls (they would lower the open peak by 1 to 2 dB), the roughness of a printed wall, the stick's tail beyond the ball, a hand holding it, and waves arriving from the sides of the mirror plane.

## To measure on the first print

1. Raw capture, bare board against cased board without the plug, nose at the source, same distance: the peak near 12.5 kHz should show (its alias, in the 23.4 kS/s capture; the hunter's faster capture shows it directly).
2. The same with the plug, and the table above: that gives the felt's resistance. Try two felts.
3. With the chosen felt: the cased-over-bare curve to 11.7 kHz is what the firmware's correction biquad (`firmware/tools/design_filters.py`) should take out. The model says a shelf of about +4 dB by 8 kHz for the nose at the source, nothing for sound from the side. Decide then which direction the meter is corrected for.

## Running it

```sh
uv venv sim && uv pip install -p sim/bin/python gmsh scikit-fem numpy scipy matplotlib
ACOUSTIC_AIR=/tmp/air freecadcmd ../export_all.py          # /tmp/air-35.step and -22.step
sim/bin/python horn_3d.py /tmp/air-35.step results/open_a.npz 12500 35 500 1000 2000 4000 8000 12500
FELT=-1.8,0.2,1600 sim/bin/python horn_3d.py /tmp/air-35.step results/f1600_a.npz 12500 35 500 1000 2000
sim/bin/python report.py
sim/bin/python run_axi.py                                   # the axisymmetric shape search
```

`FELT` is x from, x to (mm, the case's frame) and the layer's resistance. One frequency takes seconds to 12.5 kHz and minutes at 50 kHz.
