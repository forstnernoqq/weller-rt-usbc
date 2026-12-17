# WRT_v2 housing (OpenSCAD)

**Status 2026-12-17: v5 is modelled and checked, not printed yet.** The source is now `wrt_housing.scad`; Onshape is no longer used.

v5 follows your feedback on the printed v4 (buttons better, but they barely fit the holes; case boxy, fine for now):

- **Bump on every button**, 2.2 × 1.6 and 0.6 high (3 layers).
- **Button holes 0.1 larger per side** (clearance 0.25, was 0.15), plus a 0.3 lead-in chamfer on the inside.
- **Optional softer outer shape** (`SHAPE = "soft"`): corner radius 5 instead of 4, rounded shoulder instead of the R 1 edge, 0.5 chamfer at the back.
  Same outer size and same inside, so keypad and lid fit both. Default stays `"box"`.

| File | Content |
|---|---|
| `wrt_housing.scad` | the model; `PART` selects what to build, all dimensions are at the top |
| `stl/wrt_v5_tray.stl`, `wrt_v5_keypad.stl`, `wrt_v5_lid.stl` | ready to print, already turned the right way |
| `stl/wrt_v5_tray_soft.stl` | the tray in the softer shape |
| `img/housing_v5.png` | both shapes, keypad, section |
| `keypad_layout_v4.png`, `lid_layout.png` | dimensioned drawings; clip, arms and lid are still valid, button holes and bumps are not |
| `wrt_housing_v4.fs`, `draw_keypad_v4.py`, `front_layout.png` | old Onshape source and drawings, for reference |

**What to print for v5:** tray (box or soft) and keypad. The lid is unchanged since v3, keep a printed one; a v1/v2 lid (1.6 thick) does not fit.

Export from the command line: `openscad -o tray.stl -D 'PART="tray"' wrt_housing.scad` (add `-D 'SHAPE="soft"'` for the soft tray).

History: v1 snap too loose. v2 fit good, lid too easy to remove. v3 new tongues and hooks. v4 one-piece keypad, OLED funnel for 1 mm VHB,
only the outer capacitor row fitted. v1 to v4 were built in
Onshape (not public).

## Your decisions (2026-11-21, OLED pad and capacitors 2026-12-16)

Printed buttons are fine. The status LED stays hidden (debug only). Measured: USB-C 3.0 mm high, jack 5.0 mm high.
The jack stays exposed. The OLED active-area position was accepted. The OLED glass sits on 1 mm VHB
(as the J5 footprint says; v1 to v3 of the housing assumed 2.0). Reprinting both parts is fine. v2 fit (no wobble) is good, keep lid fit 0.06.

## Frame and board data

Front of the housing = PCB bottom (B) side: OLED, 3 buttons, USB-C, jack and the 47 µF bank. The top side is the flat back.
Frame (right-handed, board seen from the front): `X = x_kicad − 93`, `Y = y_kicad − 63`, `Z` = outward from the PCB bottom face.
PCB 56 × 18 × 1.6, corner R 2, X ±28, Y ±9, Z −1.6…0, no mounting holes. Source: `../pcb/WRT_v2.kicad_pcb` saved 2026-11-19 18:34.
If the board changes, edit the constants at the top of `wrt_housing.scad` (same frame).

| Part | X | Y | Z |
|---|---|---|---|
| OLED glass on VHB | −11.5…+2.9 | ±5.75 | VHB 0…1.0, glass 1.0…2.21; flex hinge edge at Y = −5.75 |
| OLED active area | −9.89…+1.29 | −1.31…+4.27 | 11.18 × 5.58, centre (−4.3, +1.48) |
| SW1/SW2/SW3 | 6.2 | −4.6 / 0 / +4.6 | 0…2.5, body 4.0 × 3.0, actuator 3.0 × 2.0 |
| C51/C53/C55 (47 µF 1210, outer row) | 15.0 | −4.6, +0.1, +4.8 | 0…2.5 |
| C50/C52/C54 (inner row) | 11.6 | −4.6, +0.1, +4.8 | **not fitted** |
| Jack body (PJ-313D) | 17.0…28.5 | ±3.5 | 0…5.0 (measured) |
| Jack nose | 28.5…31.0 | ±2.75 | 0…5.0 (envelope) |
| USB-C 16P | −27.95…−20.65 | ±4.47 | 0…3.0 (measured), port axis Z 1.5 |

Back side: tallest parts about 1.5 mm *(assumed)*; D5 LED hidden. The lid's rib positions were checked visually against the
courtyards of all back-side parts (see `lid_layout.png`); the tongues only cut voids in the lid plate and touch no part.

## Housing as built (v5 defaults, `SHAPE = "box"`)

Outer 61.0 × 22.4 × **10.6** mm (X −30.0…+31.0, Y ±11.2, Z −5.6…+5.0), corner R 4, front edge fillet R 1.
Front depth 3.8, back depth 2.0, front plate 1.2, **lid 2.0**, side walls 2.0, USB-C end wall 1.8, gap to PCB 0.2.

Front tray
- OLED window 12.38 × 6.78 at the glass, edge at Z 2.51 (0.3 above the glass). From there a funnel opens by 1.8 on three sides and
  1.1 on the button side up to the front face.
- 3 button holes 4.4 × 3.2 (0.45 room on the OLED side, because a pressed stem tilts that way), 0.3 chamfer at the front face and inside.
- Keypad seat: two posts between the arms (X 9.6…11.9), a rib behind the spine (X 13.5…14.3, 0.4 above the capacitors),
  and a 0.45 high clip bump on each long wall (X 4.4…6.4, apex Z 2.57).
- Jack: window over the body (top flush with the front, Z 5.0) and a 6.4 wide slot through the right wall, front to back, so the board
  with its nose drops in straight from behind. USB-C: 9.4 × 3.4 opening plus a 12.4 × 6.0 × 1.2 relief pocket.
- PCB seat: 45° ledges 1.5 wide along both long walls at Z = 0 (interrupted at X 4.0…13.9 so the keypad can pass), two stops at the right end. Lid seat: pocket 2.0 deep, ring 0.7 wide.
- 4 **blind** snap grooves (0.7 deep, 3.8 long, root corner chamfered 0.25) in the pocket walls; the **0.9 thick** lip below each groove
  (lip top Z −4.7) is what the hooks catch on. Grooves at X −14.3…−10.5 (both sides), +16.7…+20.5 (+Y), +15.0…+18.8 (−Y).
- **Pry slot** in the +Y wall: X −5.2…+5.6, cut from the rim up to Z −3.7. The lid's pry tab sits in it, a 0.7 mm slit stays open above the tab.

Back lid (unchanged since v3): 2.0 plate, fit gap **0.06** per side, chamfer 0.3 on the front edge (lead-in) and 0.5 on the back edge.
4 in-plane tongues, 1.0 wide slot beside each, 0.8 cross-slit at the free end, 3.0 long hook 0.4 from the free end:

| Side | X range | Length × width | Free length |
|---|---|---|---|
| +Y | −25.5…−10.5 | 15.0 × 2.6 | 11.6 |
| +Y | 6.0…20.5 | 14.5 × 2.4 | 11.1 |
| −Y | −25.5…−10.5 | 15.0 × 2.6 | 11.6 |
| −Y | 4.8…18.8 | 14.0 × 2.2 | 10.6 |

Hook: protrusion 0.6, **lead-in 40°** (gentle) and **holding face 52°** (steeper), both measured from the insertion direction.
Preload 0.12: the holding face passes through the lip edge when the tongue is flexed 0.12 inward, so the lid is drawn onto its seat
(CAD reports the hook/lip overlap as interference on purpose; with preload 0 there is none). Hook root-bottom Z −4.841, apex thickness 0.057.
4 clamp ribs 1.6 × 1.0 at (X, Y) = (**−6**, +9), (**23.1**, +9), (3, −9), (21, −9), tips 0.05 above the board (two ribs moved from v2).
Pry tab X −4.8…+5.2, 1.2 thick, sticks out to Y 11.0. Tail plug fills the nose slot under the jack.

Keypad (one part, 9.1 × 18.2 × 3.6): three stems 3.7 × 2.7, 0.6 proud of the front as before, 0.35 chamfer and a 0.6 high bump on top. Each stem sits on an arm
2.7 wide and 0.6 thick that grows out of a spine (X 12.0…13.4). Two snap fingers 1.0 wide along the walls click behind the tray's bumps.
Flat underside at Z 2.6, 0.1 above the switches. If the inner capacitor row is ever fitted, only 0.1 remains to the keypad.
Estimates (beam model, PETG E 1.5 GPa, friction 0.4, NOT measured): arm adds about 0.4 N to the switch force at 0.35 travel, strain 1.0 %;
fingers flex 0.35 while clipping in, strain 1.7 %, and hold about 4 N.

## Why v2 was too easy to remove, and what v3 changes

v2 tongues were 8 mm long, but the 3.4 mm hook block at the free end left only 4.6 mm of free beam. Flexing it 0.44 mm strains
the root about **3.1 %**, close to the yield strain of printed PETG. Possible consequences (not verified): a permanent set after the first
closing and little real engagement, which would fit "fit is good, holds weakly". The beam model also says v2 held only about 5–6 N per hook (19–25 N in total),
and both hook faces were 45°, so opening took exactly as much force as closing. My earlier figure of "about 15 N" used a longer lever and was off.

v3: tongues 14–15 mm long (free length 10.6–11.6 mm) and 2.2–2.6 wide, so the full flex of 0.54 mm now strains them only about **1.6 %**,
at the same time stiffer. Lid 2.0 thick (more tongue depth), lip 0.9 thick (carries the higher force), asymmetric hook: 40° lead-in, 52° holding face
(52° is a little past the 45° overhang that prints cleanly; with the lid back face down the face is only 2–3 layers tall, so it should still print,
but watch it on the first print; a much steeper face would not). Estimated with the beam model
(PETG E 1.5 GPa, friction 0.4, root compliance included, NOT measured):

| | closing (push-in) | pull straight off | per hook, pull-off | tongue strain |
|---|---|---|---|---|
| v2 (same model) | 19–25 N | 19–25 N | about 5–6 N | 3.1 % |
| v3 | 23 N | 42 N (32 N at friction 0.3, 57 N at E 2.0 GPa) | 9–11 N | 1.6 % |

## Tuning: keypad and OLED (names as in `wrt_housing.scad`)

- `BTN_CLR` 0.25 (tray): buttons still rub: 0.30; too loose: 0.20. Keep `BTN_TILT` 0.2 above it.
- `BUMP_H` 0.6, `BUMP_L` 2.2, `BUMP_W` 1.6 (keypad): height in layer multiples, 0 = no bump.
- `KEY_GAP` 0.1: button clicks by itself or feels pressed: 0.2; dead travel before the click: 0.05.
  Within 0.05…0.2 only the keypad needs a reprint; outside that the tray too, because its clip bumps move with this setting.
- `ARM_T` 0.6 (keypad): use layer multiples. 0.4 is much softer, 0.8 more than twice as stiff (strain about 1.3 %).
- `KEY_FIT` 0.1 (keypad and tray): does not go in: 0.15; rattles: 0.07.
- `CLIP` 0.45 (tray): keypad falls out: 0.55; too hard to clip in: 0.35.
- `BEZEL_GAP` 0.3 (tray): raise it if the bezel touches the glass.

## Tuning: lid (all lid-only unless noted)

- `TONGUE_SCALE` 1.0: the main knob. Force goes with the cube of the width: 1.08 gives about +25 % (and 1.08 × the strain),
  0.92 about −22 %. Do not go above about 1.15 (strain about 1.8 %).
- `HOLD_ANGLE` 52°: 56° holds about 35 % harder but prints rougher; 48° softer. Self-locking begins near 90° − atan(friction), about 68°.
- `LEAD_ANGLE` 40°: smaller = easier to close. About 39° is the limit with the default lid, lip and protrusion; below that the
  file stops with an error because the hook tip would get too thin.
- `HOOK` 0.6: +0.05 firmer (limit about 0.65, the groove is 0.7 deep). `PRELOAD` 0.12: more draw-in 0.15.
- `LID_FIT` 0.06: keep. Lid will not go in: 0.09; wobbles: 0.04.
- Tray (needs a tray reprint): `LIP_T` 0.9; the groove depth is a fixed number in `tray()`.

## What was checked in CAD, and what was not

Port: built with the v4 values, the SCAD parts match the Onshape v4 volumes within 0.05 % (tray, lid, keypad, PCB model).
Every `chk_*` part must render empty ("Current top level object is empty"), except `chk_clip`, which must not. Checked for both shapes:
no overlap between tray, lid, keypad and the PCB envelope model; with preload 0 the lid touches nothing; lid (hooks retracted) and keypad
(fingers flexed) pass the tray at 9 positions along the insertion path; pulled back 0.3 without flexing, the keypad is caught by the clip bumps;
pressed and tilted buttons stay clear of the hole walls. All STLs are closed single bodies. Thinnest outer wall: 0.60 behind the snap grooves
(same as v3/v4); the soft shoulder has at least 1.0.
Lid rib and tongue positions were checked against the back-side courtyards for v3 and have not changed.
Not checked: any print of v5; switch travel (0.25 assumed) and real switch height after soldering; the force numbers (theory only);
the pry-slot opening procedure; the OLED flex fold; box-shaped stand-ins for the parts; top-side part heights.
The slits beside the tongues are open from the back to the PCB's back side (1 mm wide): keep conductive swarf out.

## Assembly, opening and printing

Assembly: tray front face down on the table, keypad in from the back until both fingers click (it then stays in), PCB straight in (nose through the slot), lid pressed in until it clicks.
Opening (untested): slide a thin flat blade (0.5 mm, e.g. a small screwdriver or spudger) into the 0.7 slit above the pry tab on the +Y side,
twist it so the +Y edge of the lid comes out, lift that edge and peel the lid off over the −Y side.
Printing: tray front face down; lid back face down with **100 % infill or 6+ perimeters** (the tongues are only 2.2–2.6 wide); keypad with its
flat side on the bed, buttons up, 100 % infill, no supports. PETG, 0.2 mm layers (the keypad arms are exactly 3 layers).

## To check on the first v5 print

1. Do the buttons move freely in the holes without filing, and come back up after the click?
2. Is the bump the right height, or do you want it higher, lower or sharper?
3. Does the lid close with a firm push and click? How hard is it to pull off by hand, and is that enough for a bag?
4. Does the pry slot open it without damage? Do the tongues stay springy after 5–10 openings (no whitening, no set)?
5. USB-C plug depth and jack plug (unchanged since v1).
