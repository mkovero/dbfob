# dbfob case, B1

A case for the [B1 stick](../README.md) in three printed parts: a **front shell**, a **back shell** and a **cell door**. One round stick, the same section from end to end and the same rounded cap at both ends: a flat front with the LED bar and the button, a round back that holds the AAA cell. The mic looks **forward, out of the nose**, through a funnel with a felt plug in its mouth. Two M2 screws, one for the case and one for the cell door, so a drop can't throw the cell out.

![front](preview-front.png)
![back](preview-back.png)

**Status: drawn 2026-12-01; first printed 2026-12-11 (FDM, PETG, on a library's printer).** The board goes in, the LEDs show through their windows, the button works and both screws hold; the fob works in it, the ultrasound hunter included. The print itself was rough: the front shell's lips broke off at the first fitting, and the door's lap over the rails barely came out, so the case was taped shut at the tip and the tail. **Redrawn 2026-12-28 for rough FDM prints, not printed yet:** rigid hooks at the tip in place of the snap lips, and a stronger toe and plainer skirts on the door. Front, back and door all changed: don't mix them with parts of the first print. The fit is checked against the board model only; the cell contacts (MY-AAA-07) are modelled from the datasheet drawing. See [Open until the first print](#open-until-the-first-print). (Other drawings are in git: a thin tip blade with the port on the back and a step up to the cell, `dc8ba71`; a flat tongue with a dish for the port and a slope up to the cell, `7085b69`. The dish was dropped: in a pocket it is a scoop for lint, with the mic at its bottom, and its response is no better.)

Made for FDM on a Prusa MK2.5S (0.4 mm nozzle): **every part prints without supports**, and the faces that matter lie on the bed or face up. An **SLA build** (`*-sla.stl`) has the same shapes with tighter clearances, for a resin printer: [SLA](#sla).

Coordinates: x along the stick from the mic tip, y across it, z = 0 at the board's back face. Parts are on the front (z > 0), the cell on the back (z < 0).

![section](preview-section-long.png)

## Numbers

| Item | Value | Source |
|---|---|---|
| Outer size | 87.8 × 15.0 × 17.9 mm | `make_case.py` report |
| Board | 78.5 × 10.5 × 1.6 mm, 0.3 mm to the pocket wall (SLA 0.15) | layout |
| Tallest part on the front | SW1, 1.5 mm; 1.9 mm of room, 1.2 mm front face | datasheets |
| Cell | AAA, 10.5 × 44.5 mm max, axis 5.65 mm behind the board (the contact's dimple), 0.35 mm of room all round | MY-AAA-07 drawing |
| Walls | 1.95 mm sides, 1.9 mm door, 1.2 mm front face | |
| Plastic | 11.7 cm³ as a solid (front 2.8, back 6.3, door 2.5): about 15 g in PETG, less with infill in the nose | report |

## The parts

- **Front shell** holds the board, parts down, in a pocket: 0.6 mm ribs along the board's edges carry it, cut back wherever a part comes near the edge. Its face leaves the print bed at 45° and rounds into the side walls (a 1.8 mm shoulder), so it prints face down and still has no hard edge.
- **Back shell** lies on the board's back face and holds it down: the nose with the mic's horn, the two rails of the cell bay, and the tail with the screw's thread and the keyring hole. Below the cell's axis it is round, and each end is half an ellipsoid.
- **Cell door** is half a tube. A toe at its tail end goes under the tail, and a second M2 × 6 screw through a thick tab at its nose end holds it down. Its two skirts lap over the thinned tops of the rails and only locate it.

![exploded](preview-exploded.png)

## Mic port

![port](preview-section-port.png)

The mic's 0.6 mm sound hole comes out on the board's back, 4.36 mm from the board's tip end, on the centreline. With a full-height nose the port can't go out through the back (it would be a 13 mm well), so it goes **forward, through the nose**. Its shape comes out of a simulation: [acoustics/](acoustics/README.md) has the models, the numbers and the plot.

- **A funnel** from the sound hole to the board's end, then **a straight mouth** 9 mm wide and 7.5 mm high through the nose. In section both are a house upside down: a flat top towards the board, upright sides, a 45° V below. So the port prints without support.
- **The mouth is wider than the funnel's end:** 0.8 mm at each side and 1.4 mm deeper below, flush on top. The step is the seat of a **felt plug**, 2 mm thick, cut to the mouth's shape and pushed in. No glue.
- **Why the plug.** A forward port is a cavity 8 mm deep with the mic at its closed end. Open, the model gives it a resonance near 12.5 kHz of about +22 dB, and +10 dB already at 8 kHz: a meter that reads pink noise 7 dB high. No mouth shape changes that much; resistance across the mouth does. With a plug of about 1600 Pa·s/m the port behaves like a hole flush in the nose's tip: +1.5 dB at 4 kHz and +3.9 dB at 8 kHz with the nose at the source, within ±1 dB to 12.5 kHz from the side. Pink noise, A-weighted, then reads 0.0 to +1.4 dB high by direction; a port straight out of the back reads +0.6 to +4.1, because the stick's back is a baffle. The plug also keeps pocket lint out of the funnel.
- **Plug out for ultrasound.** Without it the port is a horn: +15 to +20 dB from 14 kHz up with the nose at the source, 8 to 10 dB less from the side. For the [ultrasound hunter](../../../docs/ultrasound-hunter.md) that is range and direction for free.
- **It crosses no seam.** The funnel is open onto the board's back for its first 2 mm, 2.5 mm wide at the sound hole (so the hole can sit 0.9 mm off). Then its top sinks under a 0.55 mm skin of the back shell, and from the board's end on the port runs in one part. The gap around the board and the joint to the front shell don't open into it.
- **No gap between case and board.** The back shell's face around the funnel is flat, lies on the board (bare there, under the coil) and is printed on the bed. The hooks at the tip hold it down.

**Not known until a case is printed:** whether the model is right, and which felt has the right resistance (shops don't state it). The fob can measure both: [acoustics/README.md](acoustics/README.md#to-measure-on-the-first-print). **Calibrate in the case, with the plug in.**

## Other features

- **Screw.** One M2 × 6 button head (ISO 7380), thread-forming, the same as rev A, from the front at the tail (x 80.8), past the end of the board. Ø2.4 clearance and a Ø4.0 × 2.4 mm counterbore in the front shell, Ø1.8 pilot 4.6 mm deep in the back shell: 3.7 mm of thread.
- **Hooks at the tip.** The front shell's side walls carry on past the seam at x 5–12.5 as two hooks, 1.8 mm thick and flush with the outside. They lean 1.6 mm forward at 45°, under the nose of the back shell. Nothing bends: the tip goes in first, the tail swings down and its screw locks it. This holds the back shell on the board around the port, with no metal near the coil. Up and down play under the nose is 0.15 mm (`HOOK_PLAY`). The gap behind each hook is the room to swing in. The first print had 0.8 mm snap lips here, two lines thick and bent across their layers: they broke at once.
- **Lips.** Low lips (0.8 mm tall, 1.0 mm thick) at x 14–21 and 77–78.4 sit in grooves in the back shell and only locate. Between them the rails leave no room for one.

![hook](preview-section-hook.png)
- **Cell bay.** Open onto the board 8.9 mm wide; outside that, two ledges hold the board's edges and form the cradle. The end walls stand just behind the contacts' plates (x 24.5 and 76.1) as over-travel stops, so a cell pushed in askew bends a plate into the wall and not off its pad (the pads don't take levering, see the board's bring-up notes).
- **Polarity key.** Two fins at the + end (x 71.5, 6.8 mm apart). The + button passes between them; a reversed cell's flat end stops on them 0.3–0.6 mm short of the contact. The board's silk marks + and − in the open bay too.
- **Programming in the case.** Door off, cell out: the Tag-Connect pads and holes of J1 are open in the bay, and the front shell is hollow over the clip holes for the plug's legs. So the calibration can be done in the case.
- **Keyring.** A Ø3.6 cross hole through the tail, 2.4 mm of plastic below it, with a countersink at each end so a split ring turns in it. The board's own ring hole (H1) is not used.
- **LEDs.** One block under the front face with a 1.1 × 1.6 mm window per LED, 0.65 mm webs between them; it stops 0.2 mm above the LEDs so they don't light each other's windows.
- **Button.** A tongue 5 × 10 mm cut free on three sides (0.8 mm slot), hinged towards the tail, 0.8 mm thick, with a Ø2.5 nub 0.3 mm above SW1's plunger (SLA 0.1) and a Ø4 dimple outside, 0.2 mm deep (SLA 0.4): on FDM the dimple is bridged, and 0.6 mm of tongue stays under the finger. Hinge strain at full travel about 0.4 % (3·t·d / 2L², L = 8.6 mm, d = 0.25 mm).
- **Door: toe and screw.** In a drop the cell is the hammer (11.5 g at some hundred g is tens of newtons on the door), so the door is held by shape and by a screw, not by a snap. The toe is half a ring leaning inwards at 45°, 1.4 mm long, under 0.8 mm and more of the tail's skin (0.5 mm on the first print, one line). The gap at the tab's end is 0.5 mm, so the door can slide forward while its toe swings in. The skirts are 0.9 mm thick (SLA 1.0) and 1.45 mm tall, without the beads they had. The tab at the other end is 3.15 mm thick (1.55 mm under the screw's head), runs 5.5 mm into the nose, and takes the screw from the back at x 21.6: Ø4.2 × 1.6 mm counterbore, head flush, Ø1.8 pilot 5.2 mm deep in the nose.
- **NFC.** The coil sits 3.1 mm under the front face: tap with the front of the tip. The back of the tip is 13 mm of plastic now.

## Wishes for a later case

- **The nose fits a calibrator (owner, 2026-12-18).** Most sound calibrators take a ½" mic: a 13.2 mm bore (IEC 61094 WS2 size, 13.2 mm with the protection grid). If the mic end of the stick were a cylinder of 13.2 mm, or a little under with an O-ring or a soft sleeve to seal, for a few mm back from the tip, the fob could go straight into one: a 94 or 114 dB check of the whole fob, port and felt plug included, with no adapter. Today the nose is 15.0 × 17.9 mm and rounded, so the owner holds it against the calibrator's opening, which does not seal. Things to work out: how deep the calibrator expects the mic (its cavity volume, and so the level, assumes a ½" capsule's front at a set depth; a different volume shifts the level, which a coupler's manual states or a reference mic measures); the port's mouth (9 × 7.5 mm now) has to fit inside the bore; and the coil under the front face must stay close enough to the front for NFC.

## Printing

PETG, 0.2 mm layers, 0.4 mm nozzle, no supports, elephant's foot compensation on (0.2 mm). The STLs are already in print orientation.

**Use `b1-case-plate.stl`: all three parts in one file, 5 mm apart, on the bed.** The single-part files all start at the origin, and a slicer that keeps file positions prints them inside each other, fused into one lump (Cura at a library, 2026-12-11). With the single files, check that the slicer spread them out. `b1-case-shells.stl` is the same without the door, for a quick fit print: the door's 58 mm of small layers take most of the time, and it can only be tried with the cell contacts fitted.

Any slicer will do. In Ultimaker Cura: Generate Support off, Initial Layer Horizontal Expansion −0.2 mm (its elephant's foot compensation), Print Thin Walls on (keeps the thin skin around the funnel), a 5 mm brim for the door; PETG on a glass plate wants glue stick as a release layer. Estimate, not sliced: about 11.6 cm³ (15 g PETG) for all three, roughly 1.5–2.5 h on one plate; the 58 mm door's small layers set the pace once the shells are done.

| File | As printed | Watch |
|---|---|---|
| `b1-case-front.stl` | front face down | LED windows, button slot and the 45° start of the shoulder are on the first layers |
| `b1-case-back.stl` | board side down | the port's seal face and the cradle are on the first layer: use the smooth sheet, and a clean one |
| `b1-case-door.stl` | standing on its tab end, 58 mm tall | add a 5 mm brim; the toe is on top, and the layers lie across the screw's pull as rings |

What the printer has to bridge (from the report's `overhangs`, nothing else looks down at more than 45°):

- Front: the counterbore's ceiling (Ø4.0), the dimple (Ø4, 1 layer deep).
- Back: the lip grooves (1.3 mm wide), the hooks' slots (9.5 × 2 mm, open to the outside), the top of the keyring hole (Ø3.6) and of the screw pilot.
- Door: the top of the screw hole and of its counterbore (Ø2.4, Ø4.2), which lie sideways.

The port's walls are upright or at 45°. Its closed end and the skin over it thin out to nothing where the funnel's top sinks under the board's face; the slicer drops what is thinner than a line, which only makes the opening onto the board a little longer.

The felt plug: 9.0 mm wide, 3.0 mm of upright sides, then a 45° point, 7.5 mm high in all (`felt_plug_mm` in the report). Cut it with a blade around a paper template.

### SLA

The first FDM print (PETG, a library's printer, 2026-12-11) came out rough. The `*-sla` files are for a resin printer, made with an Elegoo Mars 5 Ultra in mind (153 × 78 × 165 mm build volume: each part fits in any orientation). Same shapes, with the FDM allowances taken off:

| | FDM | SLA |
|---|---|---|
| Board to pocket wall (`CL`) | 0.3 | 0.15 |
| Lip groove clearance (`LIP_CL`) | 0.15 | 0.1 |
| Hook clearance / play (`HOOK_CL`, `HOOK_PLAY`) | 0.2 / 0.15 | 0.12 / 0.1 |
| Door: skirt / tail end / toe | 0.2 / 0.15 / 0.15 | 0.08 / 0.1 / 0.1 |
| Screw clearance / pilot | Ø2.4 / Ø1.8 | Ø2.3 / Ø1.7 |
| Button slot / nub above SW1 / dimple | 0.8 / 0.3 / 0.2 | 0.6 / 0.1 / 0.4 |

- **Resin: tough or ABS-like, not standard.** Standard resin is brittle: the button's hinge (about 0.4 % strain) and the thread-forming screws would crack it. Same as rev A.
- **Layers 0.05 mm.** Let the slicer (Chitubox, Lychee or Elegoo's own) place and support each part; the files are in the FDM print orientation, which is only a starting point.
- **Tilt each part 30–45°**, so no layer is a big flat area and no cup seals against the film: the front shell is a long open tray.
- **Supports only on the outside, the cosmetic faces:** the front's face and shoulder, the back shell's round barrel, the door's round outside. Keep them off everything that fits: the board pocket and its ribs, the back shell's flat face around the port (it seals on the board), the hooks, the lips and their grooves, the door's skirts, toe and tab. Light tips (0.3–0.4 mm), sand the marks.
- **Wash, then cure fully before trying the fit.** Resin shrinks about 0.5–1 % in curing. If the board won't drop in, scale X and Y by +0.5 % in the slicer rather than changing the model, and tell the model which way it went.
- **Screws:** drive them in slowly the first time, and don't overtighten into resin. Heat-set inserts don't work in it.

## Assembly

1. Solder the two contacts, + towards the tail. Lay the board in the front shell, parts down.
2. Hold the back shell with its tail up about 10°, hook the tip in first (push it 1 mm forward), then swing the tail down over the contacts and fit the screw. Don't press the tip straight on: the hooks don't snap. Don't overtighten into plastic. To open: screw out, lift the tail, then unhook the tip.
3. Cell in, − end first against its spring, + towards the tail. Door: toe into the tail first, swing the tab end down, fit its screw.

## Open until the first print

- **The contacts.** Their plate positions are scaled from the drawing (about ±0.4 mm), and none are on hand yet. Check with real ones: the stop walls (`XB0`, `XB1`), the key fins (`KEY_X`; set `KEY = False` to drop them), and that the plates clear the door.
- **Cells.** A 44.5 mm cell with a button shorter than 1.2 mm rests on the key fins and pushes the − contact up to 0.4 mm further. Try a few brands, alkaline and L92.
- **The door:** whether the toe goes in at an angle (`TOE_R0`, `TOE_CL`, `TAB_CL`). A sliced model of the swing says yes, with up to about 0.1 mm of rubbing.
- **The Tag-Connect plug** through the 8.9 mm bay opening, and its legs under the front shell (2.3 mm of room over the board there).
- **Board thickness.** The pocket is 1.6 mm deep. A thicker board leaves a gap at the seam, a thinner one sits loose and the port's seal is lost: measure the boards and set `t` in `board_geometry.json`.
- **The hooks:** whether they swing in on a rough print (file the 45° face, or raise `HOOK_PLAY` and `HOOK_CL`), and whether the tip closes without a gap. In the model they swing in with the contact's plate no further out than x 74.9, which is scaled from its drawing.
- **The port and its felt:** everything in [acoustics/](acoustics/README.md#to-measure-on-the-first-print). Also the level with the mouth open and taped, as on rev A: it tells whether the seal on the board holds.
- The button's feel, the LED windows' brightness and bleed.
- NFC trim: the case doesn't change the coil much, but the trim capacitor is chosen with cell and case in place.

## Files and regenerating

| File | What |
|---|---|
| `gen_geometry.py` | `board_geometry.json` from `../b1.kicad_pcb` (KiCad's Python) |
| `make_case.py` | The source: builds the three parts in FreeCAD, checks the fit and the overhangs |
| `export_all.py` | Headless build: prints the report, writes the STEP and STL files |
| `preview.py` | The drawings on this page |
| `acoustics/` | The port's 3D acoustic model and its results |

```sh
cd hardware/b1/case
python3 gen_geometry.py                  # only after a layout change
freecadcmd export_all.py                 # report + b1-case-*.step / .stl, FDM and SLA (PROCS=fdm for one)
freecadcmd preview.py                    # preview-*.png
```

Every `overlap_*` in the report must be 0. The models it checks against: the board with its holes, each part as a box, an AAA at its largest, and the room the contacts' strips and plates need over their travel.
