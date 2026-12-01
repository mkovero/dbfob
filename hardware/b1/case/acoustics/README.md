# B1 case: the mic port, simulated

The case is not printed yet, so the port's response is computed, not measured. This folder has the models, their results, and what they changed in the design. **Nothing here is a measurement.** The first printed case decides; [what to measure](#to-measure-on-the-first-print) is below.

![response](response.png)

Pressure at the board's sound hole relative to the free field, from the 3D model of the real case. 0 dB is a port that changes nothing. The dotted line is the firmware's Nyquist frequency (11.7 kHz). Directions are where the wave arrives: onto the nose (the mic end), the back (the cell's side, where the port is), the front (the LEDs), the tail, and two between.

## What came out

Two ports were modelled. The case is drawn with the second.

**1. Forward, through a round nose** (git `b1c9b00`). A funnel from the sound hole to the nose's tip.

- It is a cavity 8 mm deep with the mic at its closed end. Open, it resonates near **12.5 kHz at about +22 dB**, and is +10 dB already at 8 kHz.
- The mouth's size matters little (7 mm wide: +29 dB; 12 mm: +22; 13.5 mm: +21). So does the closed end's shape: a wall tight on the hole or a thinner throat take 0.3 to 0.6 dB off at 8 kHz, a cavity 2 mm deeper or a fat throat add 2 dB and bring the peak down to 11 kHz.
- A resistive plug in the mouth (felt, about 1600 Pa·s/m; air's own impedance is 413) removes the resonance. What is left is the best of everything here, but it stands on one piece of felt whose resistance no shop states.
- Open, it is a horn for ultrasound: +15 to +20 dB from 14 to 25 kHz on the nose.

**2. Straight out of the back, through a flat tongue** (as drawn). A dish 5 mm deep.

- No sharp resonance: the response into the dish rises smoothly to a broad +18 dB at 16 to 20 kHz. The reason is not the port's depth. The mic sits in the middle of a face 15 mm wide, and for sound arriving onto that face the stick is a baffle, with the slope behind the dish as a second wall: **+3 dB at 4 kHz, +9 dB at 8 kHz**. From the other side it is +1 and +3 dB.
- For ultrasound that is +17 to +18 dB from 16 to 25 kHz with the back facing the source, and 12 to 17 dB less from the front: it points, with the back.
- A tongue 2 mm thick instead of 5 takes about 1 dB off all of that. It would need another way to hold the tip shut than the snap lips, whose grooves are 3.75 mm deep.

Neither is flat. A mic in a body 15 mm wide is not, above 4 kHz, whatever the port.

| dB over free field | 2 k | 4 k | 6.3 k | 8 k | 10 k | 12.5 k | pink, A |
|---|---|---|---|---|---|---|---|
| **down, as drawn:** onto the back | 0.5 | 3.0 | 7.0 | 8.9 | 11.4 | 14.8 | +4.1 |
| onto the nose | 0.4 | 1.5 | 3.2 | 4.3 | 5.4 | 5.7 | +1.5 |
| onto the front | 0.1 | 0.8 | 1.9 | 3.0 | 4.8 | 5.1 | +0.9 |
| onto the tail | 0.0 | 0.2 | 1.1 | 2.3 | 4.3 | 7.0 | +0.6 |
| mean of six directions | 0.3 | 1.6 | 4.0 | 5.6 | 7.7 | 9.9 | +2.1 |
| **down, 2 mm tongue:** onto the back | 0.3 | 2.2 | 5.8 | 7.5 | 9.1 | 10.8 | +3.0 |
| mean of six | 0.2 | 1.3 | 3.2 | 4.4 | 5.6 | 6.3 | +1.5 |
| **forward, open:** onto the nose | 0.7 | 2.8 | 6.5 | 10.3 | 16.4 | 21.9 | +6.7 |
| mean of six | 0.4 | 1.9 | 5.1 | 8.4 | 14.0 | 19.2 | +4.9 |
| **forward, felt 1600 Pa·s/m:** onto the nose | 0.5 | 1.5 | 3.1 | 3.9 | 4.7 | 5.1 | +1.4 |
| mean of six | 0.1 | 0.7 | 1.6 | 2.0 | 2.3 | 2.4 | +0.6 |

"Pink, A" is what the A-weighted level of pink noise reads too high in the firmware's band (to 11.7 kHz). The six directions all lie in the stick's mirror plane, so their mean is not a true diffuse-field value. `python report.py` prints every row from `results/`.

## The models

- `horn_3d.py`: Helmholtz equation, finite elements (P2 tetrahedra), on the air around the real nose: `acoustic_air()` in `../make_case.py` exports half a ball of air less the case's outer form with the port. Rigid walls, a plane wave arriving in the stick's mirror plane from six directions, a first-order absorbing boundary on the ball (35 mm radius to 12.5 kHz, 22 mm above). It gives the pressure at the sound hole with the hole blocked, and the impedance the hole sees.
- `horn_axi.py`, `run_axi.py`: the same for a body of revolution with a conical horn on its axis. Seconds per shape; this is what the shapes were searched with. It agrees with the 3D model on the peak's frequency and within about 2 dB on its height for a mouth of equal area.
- `mic.py`: the board's 0.6 × 1.6 mm hole and the mic behind it as lossy tubes and a cavity. The mic's insides are not published and the values are guesses, so the results above leave the mic out. Loading the port with it changes them by less than 0.5 dB up to 20 kHz, and by up to 3 dB just above the mic's own assumed resonance (21 kHz).
- The felt (forward port only) is air with a flow resistance and nothing else (density ρ(1 − iσ/ωρ)). Real felt also has a frame and its own high-frequency loss.

**How far to trust it:** the side-on curves step by about 2 dB between 12.5 and 14 kHz, where the ball of air changes from 35 to 22 mm. That step is the absorbing boundary, not the port, and it is the size of the model's own error above 12.5 kHz from the side. On the nose the two meshes meet within 1 dB.

**What the models leave out:** losses at the walls (they would lower the open peak by 1 to 2 dB), the roughness of a printed wall, the stick's tail beyond the ball, a hand holding it, and waves arriving from the sides of the mirror plane.

## To measure on the first print

1. Raw capture, bare board against cased board, a steady broadband source at the same distance, three times: the back facing the source, the nose facing it, the front facing it. The cased-over-bare curves should look like the table: most from the back.
2. The firmware's correction biquad (`firmware/tools/design_filters.py`) can take one curve out. The mean of the directions is the honest choice for a meter in a pocket or a hand: about −2 dB at 4 kHz, −5 dB at 8 kHz by the model. Take the measured mean, not the model's.
3. The same with the dish taped shut: what still comes through is the leak past the seal on the board.

## Running it

```sh
uv venv sim && uv pip install -p sim/bin/python gmsh scikit-fem numpy scipy matplotlib
ACOUSTIC_AIR=/tmp/air freecadcmd ../export_all.py          # /tmp/air-35.step and -22.step
sim/bin/python horn_3d.py /tmp/air-35.step results/down_a.npz 12500 35 500 1000 2000 4000 8000 12500
sim/bin/python horn_3d.py /tmp/air-22.step results/down_b.npz 25000 22 14000 16000 20000 25000
sim/bin/python report.py
```

One frequency takes seconds to 12.5 kHz and minutes above; a run to 50 kHz wants 8 GB or more, so one at a time. `results/forward-*.npz` are the forward port's (its geometry and the felt layer, `FELT=x0,x1,rayl`, are in git `b1c9b00`); `run_axi.py` still holds the last axisymmetric search, the screens.
