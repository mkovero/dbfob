# dbfob case, B1

A case for the [B1 stick](../README.md) in three printed parts: a **front shell**, a **back shell** and a **cell door**. A flat front with the LED bar and the button, a round barrel for the AAA cell on the back, and a thin blade at the tip that carries the mic and the NFC coil. One M2 screw; the cell changes without tools.

![front](preview-front.png)
![back](preview-back.png)

**Status: drawn 2026-12-01, not printed yet.** The fit is checked against the board model only; the cell contacts (MY-AAA-07) are modelled from the datasheet drawing. See [Open until the first print](#open-until-the-first-print).

Made for FDM on a Prusa MK2.5S (0.4 mm nozzle): **every part prints without supports**, and the faces that matter lie on the bed or face up.

Coordinates: x along the stick from the mic tip, y across it, z = 0 at the board's back face. Parts are on the front (z > 0), the cell on the back (z < 0).

![section](preview-section-long.png)

## Numbers

| Item | Value | Source |
|---|---|---|
| Outer size | 86.4 × 15.0 × 17.9 mm; the tip blade is 6.3 mm thick | `make_case.py` report |
| Board | 78.5 × 10.5 × 1.6 mm, 0.3 mm to the pocket wall | layout |
| Tallest part on the front | SW1, 1.5 mm; 1.9 mm of room, 1.2 mm front face | datasheets |
| Cell | AAA, 10.5 × 44.5 mm max, axis 5.65 mm behind the board (the contact's dimple), 0.35 mm of room all round | MY-AAA-07 drawing |
| Walls | 1.95 mm sides, 1.9 mm door, 1.6 mm tip back plate | |
| Plastic | 9.1 cm³ (front 3.1, back 3.7, door 2.2), about 11 g in PETG | report |

## The parts

- **Front shell** holds the board, parts down, in a pocket: 0.6 mm ribs along the board's edges carry it, cut back wherever a part comes near the edge. Its tip wall rises past the board and hooks over the back shell's toe.
- **Back shell** lies on the board's back face and holds it down: the tip's back plate with the mic port, the barrel's nose, the two rails of the cell bay, and the solid tail with the screw's thread and the keyring hole.
- **Cell door** is half a tube. Its two skirts lap over the thinned tops of the rails, and a bead along each skirt snaps 0.2 mm into a groove.

![exploded](preview-exploded.png)

## Mic port

![port](preview-section-port.png)

The mic's 0.6 mm sound hole comes out on the board's back, 4.36 mm from the tip, on the centreline. The case port is **straight, short and wide**, so the board's own hole stays the only narrow part of the path:

- A Ø1.5 throat, 0.4 mm long, directly under the board's hole, then a **45° cone** opening to Ø3.9 at the outside. No recess with parallel walls, no step, no cavity.
- **No gap between case and board.** The back plate's inner face is flat and lies on the board's back, which is bare under the coil. The plate is printed on the bed, so that face is as smooth as the print sheet. The toe at the tip and the lips 3 mm on hold the plate down next to the port. A gap here would be a side volume on the port, and a resonator.
- The Ø1.5 throat tolerates 0.45 mm of misalignment to the board's hole in any direction.
- **No membrane or mesh.** A membrane costs level above 8 kHz and far more above 20 kHz. If dust turns out to be a problem, a low-resistance acoustic mesh dot over the cone is the option to try, measured before and after.

**What the case adds, estimated.** The acoustic mass of a hole goes as length over area. The board's hole (0.6 × 1.6 mm) has 5.66 mm⁻¹. The case port has 0.49 mm⁻¹: 8.6 % more. Whatever the resonance of the mic's front volume with the board's hole is, the case lowers it by about 4 %. The straight path from the outside to the mic is 3.2 mm, a quarter wavelength at 27 kHz, so some rise towards 20–30 kHz is expected from the board's hole alone; the case barely moves it. (Rev A's case port was a Ø1.0 × 1.6 mm straight hole plus a 0.4 mm cavity.)

**What the case cannot avoid.**
- The blade is a 15 mm wide baffle with the port near its middle (7.5 mm to each side, 6.8 mm to the tip). Sound arriving face-on gains up to 6 dB at high frequencies, with ripple from the edges: the first peak is expected around 20–25 kHz (edge distance = half a wavelength). From the front of the stick the blade shadows the port above about 20 kHz.
- The barrel's nose starts 11.6 mm from the port and reflects.
- For the meter this is all calibrated in, as on rev A: **calibrate in the case.** For the [ultrasound hunter](../../../docs/ultrasound-hunter.md) it means: point the **back of the tip** at the source, and expect the reading to depend on frequency.

**To measure:** the raw capture from the hunter's first step, bare board against cased board, same source and distance. That shows the real resonance and the case's share of it.

## Other features

- **Tip joint.** A wedge-shaped toe on the back plate's tip edge (6 mm wide, 1 mm long) goes under the roof of a pocket in the front shell's tip wall. No metal near the coil.
- **Screw.** One M2 × 6 button head (ISO 7380), thread-forming, the same as rev A, from the front at the tail (x 80.8), past the end of the board. Ø2.4 clearance and a Ø4.2 × 2.4 mm counterbore in the front shell, Ø1.8 pilot 4.6 mm deep in the back shell: 3.7 mm of thread.
- **Lips.** 0.8 × 0.8 mm lips on the front shell's side walls sit in grooves in the back shell, along the tip (x 3–21) and at the tail (x 77–78.4). Between them the rails leave no room for one.
- **Cell bay.** Open onto the board 8.9 mm wide; outside that, two ledges hold the board's edges and form the cradle. The end walls stand just behind the contacts' plates (x 24.5 and 76.1) as over-travel stops, so a cell pushed in askew bends a plate into the wall and not off its pad (the pads don't take levering, see the board's bring-up notes).
- **Polarity key.** Two fins at the + end (x 71.5, 6.8 mm apart). The + button passes between them; a reversed cell's flat end stops on them 0.3–0.6 mm short of the contact. The board's silk marks + and − in the open bay too.
- **Programming in the case.** Door off, cell out: the Tag-Connect pads and holes of J1 are open in the bay, and the front shell is hollow over the clip holes for the plug's legs. So the calibration can be done in the case.
- **Keyring.** A Ø3.6 cross hole through the tail, 2.4 mm of plastic below it, with a countersink at each end so a split ring turns in it. The board's own ring hole (H1) is not used.
- **LEDs.** One block under the front face with a 1.1 × 1.6 mm window per LED, 0.65 mm webs between them; it stops 0.2 mm above the LEDs so they don't light each other's windows.
- **Button.** A tongue 5 × 10 mm cut free on three sides (0.8 mm slot), hinged towards the tail, 0.8 mm thick, with a Ø2.5 nub 0.2 mm above SW1's plunger and a Ø4 dimple outside. Hinge strain at full travel about 0.4 % (3·t·d / 2L², L = 8.6 mm, d = 0.25 mm).
- **Thumbnail scoop** in the tail, at the door's end, to lift the door.
- **NFC.** The coil sits 1.6 mm under the tip's back and 3.1 mm under its front; tap with either face.

## Printing

PETG, 0.2 mm layers, 0.4 mm nozzle, no supports, elephant's foot compensation on (0.2 mm). The STLs are already in print orientation.

| File | As printed | Watch |
|---|---|---|
| `b1-case-front.stl` | front face down | LED windows, button slot and the chamfer are on the first layer |
| `b1-case-back.stl` | board side down | the port's seal face and the cradle are on the first layer: use the smooth sheet, and a clean one |
| `b1-case-door.stl` | standing on one end, 51 mm tall | add a 5 mm brim; printed this way the snap bends along the layers, not across them |

What the printer has to bridge (from the report's `overhangs`, nothing else looks down at more than 45°):

- Front: the roof of the tip pocket (6.4 mm bridge), the counterbore's ceiling (Ø4.2), the dimple (Ø4, 2 layers).
- Back: the lip grooves (1.1 mm), the top of the keyring hole (Ø3.6) and of the screw pilot, the bead grooves (0.3 mm).
- Door: nothing.

If the port's throat prints closed or ragged, clear it with a 1.5 mm drill from the inside, by hand.

## Assembly

1. Solder the two contacts, + towards the tail. Lay the board in the front shell, parts down.
2. Hook the back shell's toe into the tip, swing it down over the contacts, and fit the screw. Don't overtighten into plastic.
3. Cell in, − end first against its spring, + towards the tail. Snap the door on.

## Open until the first print

- **The contacts.** Their plate positions are scaled from the drawing (about ±0.4 mm), and none are on hand yet. Check with real ones: the stop walls (`XB0`, `XB1`), the key fins (`KEY_X`; set `KEY = False` to drop them), and that the plates clear the door.
- **Cells.** A 44.5 mm cell with a button shorter than 1.2 mm rests on the key fins and pushes the − contact up to 0.4 mm further. Try a few brands, alkaline and L92.
- **The door's snap** (0.2 mm per side): too loose or too stiff is one number, `BEAD_R` or `RAIL_HW`.
- **The Tag-Connect plug** through the 8.9 mm bay opening, and its legs under the front shell (2.3 mm of room over the board there).
- **Board thickness.** The pocket is 1.6 mm deep. A thicker board leaves a gap at the seam, a thinner one sits loose and the port's seal is lost: measure the boards and set `t` in `board_geometry.json`.
- **The port:** the level difference with the port open and taped, as on rev A, and the bare-against-cased spectrum above.
- The button's feel, the LED windows' brightness and bleed.
- NFC trim: the case doesn't change the coil much, but the trim capacitor is chosen with cell and case in place.

## Files and regenerating

| File | What |
|---|---|
| `gen_geometry.py` | `board_geometry.json` from `../b1.kicad_pcb` (KiCad's Python) |
| `make_case.py` | The source: builds the three parts in FreeCAD, checks the fit and the overhangs |
| `export_all.py` | Headless build: prints the report, writes the STEP and STL files |
| `preview.py` | The drawings on this page |

```sh
cd hardware/b1/case
python3 gen_geometry.py                  # only after a layout change
freecadcmd export_all.py                 # report + b1-case-*.step / .stl
freecadcmd preview.py                    # preview-*.png
```

Every `overlap_*` in the report must be 0. The models it checks against: the board with its holes, each part as a box, an AAA at its largest, and the room the contacts' strips and plates need over their travel.
