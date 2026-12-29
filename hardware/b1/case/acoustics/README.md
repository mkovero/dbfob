# B1 case: the mic port, simulated

The case is not printed yet, so the port's response is computed, not measured. This folder has the models, their results, and what they changed in the design. **Nothing here is a measurement.** The first printed case decides; [what to measure](#to-measure-on-the-first-print) is below.

![response](response.png)

Pressure at the board's sound hole relative to the free field, from the 3D model of the real case. 0 dB is a port that changes nothing. The dotted line is the firmware's Nyquist frequency (11.7 kHz). Directions are where the wave arrives: onto the nose (the mic end), the back (the cell's side, where the port is), the front (the LEDs), the tail, and two between.

## What came out

Two ports were modelled. The case is drawn with the first, and a felt plug in it.

**1. Forward, through the round nose** (as drawn). A funnel from the sound hole to the board's end, then a straight mouth with a seat for the plug.

- It is a cavity 8 mm deep with the mic at its closed end. Open, it resonates near **12.5 kHz at about +22 dB**, and is +10 dB already at 8 kHz.
- The mouth's size matters little (7 mm wide: +29 dB; 12 mm: +22; 13.5 mm: +21). So does the closed end's shape: a wall tight on the hole or a thinner throat take 0.3 to 0.6 dB off at 8 kHz, a cavity 2 mm deeper or a fat throat add 2 dB and bring the peak down to 11 kHz.
- **A resistive plug in the mouth removes the resonance.** With about 1600 Pa·s/m (air's own impedance is 413) what is left is the body's own diffraction: +1.5 dB at 4 kHz and +3.9 dB at 8 kHz onto the nose, within ±1 dB to 12.5 kHz from the side. It stands on one piece of felt whose resistance no shop states: see below.
- Open, it is a horn for ultrasound: +15 to +20 dB from 14 to 25 kHz on the nose, 8 to 10 dB less from the side. Plug in for the meter, plug out for the [ultrasound hunter](../../../docs/ultrasound-hunter.md).

**2. Straight out of the back, through a flat tongue** (git `7085b69`). A dish 5 mm deep, the cell's bump sloping down to its rim.

- No sharp resonance: the response into the dish rises smoothly to a broad +18 dB at 16 to 20 kHz. The mic sits in the middle of a face 15 mm wide, and for sound arriving onto that face the stick is a baffle, with the slope behind the dish as a second wall: **+3 dB at 4 kHz, +9 dB at 8 kHz**. From the other side it is +1 and +3 dB.
- A tongue 2 mm thick instead of 5 takes about 1 dB off all of that.
- Dropped: no felt to get right, but the reading swings 3 dB with the way the back faces, and in a pocket the dish is a scoop for lint with the mic at its bottom.

Neither is flat without help. A mic in a body 15 mm wide is not, above 4 kHz, whatever the port.

| dB over free field | 2 k | 4 k | 6.3 k | 8 k | 10 k | 12.5 k | 16 k | 20 k | 25 k | pink, A |
|---|---|---|---|---|---|---|---|---|---|---|
| **forward, felt 1600 Pa·s/m:** onto the nose | 0.5 | 1.5 | 3.1 | 3.9 | 4.7 | 5.1 | 5.0 | 5.2 | 5.6 | +1.4 |
| onto the back | −0.2 | 0.1 | 0.9 | 0.5 | 0.4 | 0.6 | −0.9 | −0.4 | 1.3 | +0.1 |
| onto the front | −0.2 | 0.0 | 0.7 | 0.1 | −0.2 | −0.5 | −2.7 | −5.1 | −8.3 | 0.0 |
| mean of six directions | 0.1 | 0.7 | 1.6 | 2.0 | 2.3 | 2.4 | 1.7 | 1.7 | 2.3 | +0.6 |
| **forward, felt 800:** onto the nose | 0.7 | 2.5 | 5.6 | 7.7 | 9.4 | 9.6 | 8.8 | 8.9 | 10.0 | +3.1 |
| **forward, open:** onto the nose | 0.7 | 2.8 | 6.5 | 10.3 | 16.4 | 21.9 | 16.1 | 15.2 | 20.0 | +6.7 |
| mean of six | 0.4 | 1.9 | 5.1 | 8.4 | 14.0 | 19.2 | 12.8 | 11.7 | 16.2 | +4.9 |
| **down:** onto the back | 0.5 | 3.0 | 7.0 | 8.9 | 11.4 | 14.8 | 18.1 | 18.1 | 17.2 | +4.1 |
| onto the nose | 0.4 | 1.5 | 3.2 | 4.3 | 5.4 | 5.7 | 6.1 | 6.0 | 4.7 | +1.5 |
| onto the front | 0.1 | 0.8 | 1.9 | 3.0 | 4.8 | 5.1 | 6.1 | 4.4 | 0.7 | +0.9 |
| mean of six | 0.3 | 1.6 | 4.0 | 5.6 | 7.7 | 9.9 | 12.1 | 11.8 | 10.9 | +2.1 |
| **down, 2 mm tongue:** mean of six | 0.2 | 1.3 | 3.2 | 4.4 | 5.6 | 6.3 | | | | +1.5 |

"Pink, A" is what the A-weighted level of pink noise reads too high in the firmware's band (to 11.7 kHz). The six directions all lie in the stick's mirror plane, so their mean is not a true diffuse-field value. `python report.py` prints every row from `results/`.

## Above 25 kHz

The forward port, 28 to 50 kHz, for the ultrasound hunter:

| dB over free field | 28 k | 31.5 k | 35.5 k | 40 k | 45 k | 50 k |
|---|---|---|---|---|---|---|
| **open:** onto the nose | 18.4 | 13.0 | 15.6 | 15.2 | 20.1 | 10.4 |
| onto the nose/back | 17.2 | 14.3 | 18.7 | 13.8 | 15.9 | 10.2 |
| onto the back | 11.0 | 9.2 | 14.0 | 6.4 | 7.4 | 3.7 |
| onto the front | 3.4 | −11.0 | 10.6 | 5.8 | 6.4 | 3.0 |
| onto the tail | 4.8 | −1.2 | −7.6 | −23.8 | −4.5 | −4.8 |
| **felt 1600 Pa·s/m:** onto the nose | 7.2 | 7.7 | 6.5 | 4.1 | 2.3 | 1.7 |
| onto the tail | −8.6 | −11.6 | −22.7 | −26.5 | −38.3 | −29.0 |

- Open, the port keeps **+10 to +20 dB on the nose up to 50 kHz**, and the tail is 15 to 40 dB below the nose: it points. The gain is ragged, because the mouth (9 mm) is wider than the wavelength (8.6 mm at 40 kHz) and the port has modes across it.
- With the plug the gain is gone by 45 kHz: the plug comes out for the hunter.
- Trust this band less than the rest: the ball of air is three wavelengths across at 50 kHz, single frequencies stand for a ragged curve, and deep nulls move with small changes. The mic's own response up here is not in it either.

## The plug

- The mouth is 9 mm wide and 7.5 mm high, 0.8 mm wider than the funnel's end at each side and 1.4 mm deeper below (flush on top): the step is the felt's seat. The plug: felt 2 mm thick, cut to the mouth's shape (`felt_plug_mm` in the build report), pushed in to the step. No glue.
- **Which felt is not known yet.** The number wanted is its flow resistance, 1000 to 2000 Pa·s/m in all. Dense wool felt of 2 to 3 mm should be in that range, a thin craft felt well below it. The fob can measure it: the level of a steady 8 or 10 kHz tone, nose at the source, with the plug and without.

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
3. With the chosen felt: the cased-over-bare curve to 11.7 kHz, nose at the source and side on, is what the firmware's correction biquad (`firmware/tools/design_filters.py`) should take out. The model says a shelf of about +4 dB by 8 kHz for the nose at the source, nothing for sound from the side. Decide then which direction the meter is corrected for.

## Running it

```sh
uv venv sim && uv pip install -p sim/bin/python gmsh scikit-fem numpy scipy matplotlib
ACOUSTIC_AIR=/tmp/air freecadcmd ../export_all.py          # /tmp/air-35.step and -22.step
sim/bin/python horn_3d.py /tmp/air-35.step results/forward-open_a.npz 12500 35 500 1000 2000 4000 8000 12500
FELT=-1.8,0.2,1600 sim/bin/python horn_3d.py /tmp/air-35.step results/forward-f1600_a.npz 12500 35 500 1000 2000
sim/bin/python report.py
sim/bin/python run_axi.py                                   # the axisymmetric search: resistive screens, last
```

`FELT` is x from, x to (mm, the case's frame) and the layer's resistance. One frequency takes seconds to 12.5 kHz and minutes above; a run to 50 kHz wants 8 GB or more, so one at a time. `results/down*.npz` are the back port's: its geometry, and `horn_3d.py` centred on it, are in git `7085b69`.
