// WRT_v2 soldering-iron controller - clamshell snap-fit housing (v5, OpenSCAD)
//
// This file is the source of the housing from v5 on. It is a port of the Onshape model v4
// (wrt_housing_v4.fs); with the v4 values it reproduces the v4 part volumes.
//   * front tray: holds the PCB, OLED bezel, button holes, USB-C opening, exposed jack
//   * back lid: 4 in-plane snap tongues, PCB clamp ribs, pry tab (unchanged since v3)
//   * keypad: one part, 3 buttons on flexing arms, clips into the tray
//
// v5 vs v4: a small bump on every button; button holes 0.1 larger per side, with a lead-in
// on the inside as well; optional softer outer shape (SHAPE = "soft").
//
// Select what to build with PART (on the command line: -D 'PART="tray"'):
//   "tray", "keypad", "lid"                       print-oriented, for STL export
//   "assembly", "exploded", "section"             preview, model frame
//   "chk_tray_keypad", "chk_tray_ref", "chk_keypad_ref", "chk_lid_ref", "chk_lid_keypad",
//   "chk_lid_tray", "chk_lid_path", "chk_keypad_path", "chk_pressed"     must render EMPTY
//   "chk_clip"                                    must NOT be empty (the clips hold the keypad)
//
// Model frame (mm): board seen from the FRONT (PCB bottom side: OLED, buttons, USB-C, jack).
// X = x_kicad - 93, Y = y_kicad - 63, Z = outward from the PCB bottom face (front = +Z).
// The PCB occupies Z -1.6..0; the top-side parts live at Z < -1.6.

PART = "assembly";
SHAPE = "box";        // "box" = as v4, "soft" = rounder corners and shoulders, same inside
SECT_Y = 0;           // cut position for PART = "section"
$fn = 64;
E = 0.001;

// ---------------------------------------------------------------- board (measured or from KiCad)
PCB_HX = 28; PCB_HY = 9; PCB_R = 2; PCB_T = 1.6;

OLED = [-11.5, 2.9, 5.75];              // glass x0, x1, half height
OLED_PAD = 1.0;                         // VHB under the glass
OLED_GLASS = 1.21;
AA = [-4.3, 1.48, 11.18, 5.58];         // active area: centre x, y, width, height

SW_X = 6.2; SW_Y = [-4.6, 0, 4.6];
SW_HEIGHT = 2.5;
SW_TRAVEL = 0.25;                       // assumed

USB = [-27.95, -20.65, 4.47];           // x0, x1, half width
USB_H = 3.0;                            // measured
JACK = [17.0, 28.5, 3.5];               // body x0, front face x, half width
NOSE_X = 31.0; NOSE_HY = 2.75;
JACK_H = 5.0;                           // measured
BANK_X = 15.0; BANK_Y = [-4.6, 0.1, 4.8];   // 47 uF, outer row only (C51, C53, C55)

// ---------------------------------------------------------------- housing
CLR = 0.2;            // PCB edge to wall
WALL = 2.0;           // long sides
WALL_END = 1.8;       // USB-C end
PLATE = 1.2;          // front plate
FRONT_D = 3.8;        // PCB bottom face to front plate
BACK_D = 2.0;         // PCB top face to lid

WIN_MARGIN = 0.6;     // OLED window around the active area, at the glass
BEZEL_GAP = 0.3;      // bezel edge above the glass
FUNNEL = 1.8;         // window flare towards the front, three sides
FUNNEL_BTN = 1.1;     // flare on the button side

// ---------------------------------------------------------------- buttons / keypad
STEM_L = 3.7; STEM_W = 2.7;
STEM_PROUD = 0.6;     // button top above the front face (without the bump)
STEM_CH = 0.35;
BUMP_H = 0.6;         // bump on top of each button (3 layers of 0.2); 0 = none
BUMP_L = 2.2; BUMP_W = 1.6;
BTN_CLR = 0.25;       // hole clearance per side (v4: 0.15)
BTN_TILT = 0.45;      // hole clearance on the OLED side, the stem tilts that way (v4: 0.35)
BTN_CH_OUT = 0.3;     // hole chamfer at the front face (squashed first layer)
BTN_CH_IN = 0.3;      // hole chamfer on the inside (lead-in for the stems; v4: 0)

KEY_GAP = 0.1;        // keypad to switch tops
KEY_FIT = 0.1;        // keypad to tray walls, posts and rib
ARM_T = 0.6;          // arm thickness (3 layers); thinner = softer
CLIP = 0.45;          // height of the tray's clip bumps
SPINE = [12.0, 13.4]; // x0, x1, above the empty inner capacitor row
FINGER_X0 = 4.6; FINGER_W = 1.0; FINGER_CH = 0.4;
CLIP_X = [4.4, 6.4];

// ---------------------------------------------------------------- lid and its snaps
LID_T = 2.0;
LID_FIT = 0.06;       // per side: 0.09 if it does not go in, 0.04 if it wobbles
RIB_GAP = 0.05;       // clamp ribs to PCB
SEAT = 0.7;           // ring the lid rests on
LIP_T = 0.9;          // tray lip below the snap grooves
HOOK = 0.6;           // hook protrusion
PRELOAD = 0.12;       // draws the lid onto its seat
LEAD_ANGLE = 40;      // smaller = easier to close
HOLD_ANGLE = 52;      // bigger = holds harder
TONGUE_SCALE = 1.0;   // holding force goes with the cube; stay below 1.15
HOOK_LEN = 3.0; HOOK_END = 0.4;
// [side, x root, x free end, width]
TONGUES = [[1, -25.5, -10.5, 2.6], [1, 6.0, 20.5, 2.4], [-1, -25.5, -10.5, 2.6], [-1, 4.8, 18.8, 2.2]];
RIBS = [[1, -6.0], [1, 23.1], [-1, 3.0], [-1, 21.0]];   // [side, x]
PRY_X = [-4.8, 5.2]; PRY_T = 1.2; PRY_SLIT = 0.7;
SLOT_HW = 3.2;        // half width of the slot for the jack nose

// ---------------------------------------------------------------- derived
XL = -(PCB_HX + CLR); XR = JACK[1] + 0.3; YI = PCB_HY + CLR; RI = PCB_R + CLR;
XLO = XL - WALL_END; XRO = NOSE_X; YO = YI + WALL;
R_OUT = SHAPE == "soft" ? 5 : 4;
ZF = FRONT_D + PLATE;
ZL = -(PCB_T + BACK_D);
ZB = ZL - LID_T;
Z_LIP = ZB + LIP_T;
LID_Y = YI + SEAT - LID_FIT;
COT_L = 1 / tan(LEAD_ANGLE); COT_H = 1 / tan(HOLD_ANGLE);

ZK = SW_HEIGHT + KEY_GAP;               // flat underside of the keypad
ZKT = FRONT_D - 0.05;                   // top of spine and fingers
Z_CAP = ZF + STEM_PROUD;
YK = YI - KEY_FIT;
Z_CLIP = ZK + KEY_FIT + FINGER_CH - CLIP - 0.08;   // clip apex: holding face 0.08 below the finger

WX0 = AA[0] - AA[2] / 2 - WIN_MARGIN; WX1 = AA[0] + AA[2] / 2 + WIN_MARGIN;
WY0 = AA[1] - AA[3] / 2 - WIN_MARGIN; WY1 = AA[1] + AA[3] / 2 + WIN_MARGIN;
Z_BEZ = OLED_PAD + OLED_GLASS + BEZEL_GAP;
Z_FUN = Z_BEZ + 0.4;                    // straight land above the glass, then the flare

hook_z0 = Z_LIP - (LID_FIT + PRELOAD) * COT_H;
assert((ZL - HOOK * COT_L) - (hook_z0 + HOOK * COT_H) >= 0.02,
       "snap hook does not fit: lower HOOK, PRELOAD or the angles, or thicken the lid");
assert(ZKT - ZK >= max(ARM_T + 0.2, 2 * FINGER_CH + 0.1), "not enough height for the keypad: raise FRONT_D");

// ---------------------------------------------------------------- helpers
module rr(x0, y0, x1, y1, r) { translate([x0 + r, y0 + r]) offset(r = r) square([x1 - x0 - 2 * r, y1 - y0 - 2 * r]); }
module zx(z0, z1) { translate([0, 0, z0]) linear_extrude(z1 - z0) children(); }
module yz(x0, x1) { translate([x0, 0, 0]) rotate([90, 0, 90]) linear_extrude(x1 - x0) children(); }   // profile in (Y, Z)
module bx(x0, y0, z0, x1, y1, z1) { translate([x0, y0, z0]) cube([x1 - x0, y1 - y0, z1 - z0]); }
module side(s) { if (s > 0) children(); else mirror([0, 1, 0]) children(); }
module stadium(cx, cy, l, w) { hull() for (d = [-1, 1]) translate([cx + d * (l - w) / 2, cy]) circle(d = w); }
// thin slice at height z, for hull() lofts
module at(z) { translate([0, 0, z]) linear_extrude(E) children(); }

// ---------------------------------------------------------------- outer shape
module outer2d(i = 0) { rr(XLO + i, -YO + i, XRO - i, YO - i, R_OUT - i); }
module outer_body() {
    n = 8;
    if (SHAPE == "soft") {
        // shoulder: arc of radius 5 that leaves the side wall tangentially and ends at 50 deg (prints face down)
        r = 5; a = 50; b = 0.5;
        hull() {
            at(ZB) outer2d(b);
            at(ZB + b) outer2d(0);
            for (k = [0:n]) at(ZF - r * (sin(a) - sin(a * k / n)) - E) outer2d(r * (1 - cos(a * k / n)));
        }
    } else {
        r = 1.0;
        hull() {
            zx(ZB, ZF - r) outer2d();
            for (k = [1:n]) at(ZF - r * (1 - sin(90 * k / n)) - E) outer2d(r * (1 - cos(90 * k / n)));
        }
    }
}

// ---------------------------------------------------------------- front tray
module tray_keep() {
    for (s = [1, -1]) side(s) {
        // PCB ledges (45 deg, contact at Z 0), interrupted where the keypad drops in
        for (x = [[-26, 4.0], [13.9, 26]]) yz(x[0], x[1]) polygon([[YI - 1.5, 0], [YI + 0.3, 0], [YI + 0.3, 1.8]]);
        // clip bump for the keypad finger
        yz(CLIP_X[0], CLIP_X[1]) polygon([[YI - CLIP, Z_CLIP], [YI + 0.3, Z_CLIP + CLIP + 0.3], [YI + 0.3, Z_CLIP - CLIP - 0.3]]);
        // post between two keypad arms, in front of the spine
        bx(9.6, 1.6, ZK, SPINE[0] - KEY_FIT, 3.0, FRONT_D + 0.1);
        // PCB stops at the jack end
        bx(PCB_HX + 0.2, 5, -2, XR + 0.3, 7, 1);
    }
    // rib behind the spine, 0.4 above the capacitors
    bx(SPINE[1] + KEY_FIT, -7, ZK + 0.3, SPINE[1] + KEY_FIT + 0.8, 7, FRONT_D + 0.1);
    // soft shape: rounder cavity corners in front of the PCB, so the shoulder keeps its wall there
    if (SHAPE == "soft") zx(0.2, FRONT_D + 0.1) difference() { rr(XL - 0.1, -YI - 0.1, XR + 0.1, YI + 0.1, RI); rr(XL, -YI, XR, YI, 5); }
    // OLED bezel
    f = (FRONT_D - Z_FUN) / (ZF - Z_FUN); w = 0.85;
    bx(WX0 - FUNNEL * f - w, WY0 - FUNNEL * f - w, Z_BEZ, WX1 + FUNNEL_BTN * f + w, WY1 + FUNNEL * f + w, FRONT_D + 0.1);
}

module button_hole(y) {
    l = STEM_L + BTN_CLR + BTN_TILT; w = STEM_W + 2 * BTN_CLR; x = SW_X + (BTN_CLR - BTN_TILT) / 2;
    zx(FRONT_D - 0.1, ZF + 0.1) stadium(x, y, l, w);
    c = BTN_CH_OUT; hull() { at(ZF - c) stadium(x, y, l, w); at(ZF + 0.1) stadium(x, y, l + 2 * c + 0.2, w + 2 * c + 0.2); }
    d = BTN_CH_IN; if (d > 0) hull() { at(FRONT_D + d) stadium(x, y, l, w); at(FRONT_D - 0.1) stadium(x, y, l + 2 * d + 0.2, w + 2 * d + 0.2); }
}

module tray() {
    difference() {
        outer_body();
        difference() { zx(ZB - 0.1, FRONT_D) rr(XL, -YI, XR, YI, RI); tray_keep(); }
        // lid seat
        zx(ZB - 0.1, ZL) rr(XL - SEAT, -YI - SEAT, XR + SEAT, YI + SEAT, RI + SEAT);
        // OLED window and funnel
        bx(WX0, WY0, Z_BEZ - 0.1, WX1, WY1, ZF + 0.1);
        g = 1 + 0.1 / (ZF - Z_FUN);
        hull() {
            at(Z_FUN) translate([WX0, WY0]) square([WX1 - WX0, WY1 - WY0]);
            at(ZF + 0.1) translate([WX0 - FUNNEL * g, WY0 - FUNNEL * g]) square([WX1 - WX0 + (FUNNEL + FUNNEL_BTN) * g, WY1 - WY0 + 2 * FUNNEL * g]);
        }
        for (y = SW_Y) button_hole(y);
        // jack window, and the slot for its nose (front to back, the PCB drops in straight)
        bx(JACK[0] - 0.3, -JACK[2] - 0.3, FRONT_D - 0.1, XR, JACK[2] + 0.3, ZF + 0.1);
        bx(XR - 0.1, -SLOT_HW, ZB - 0.1, XRO + 0.1, SLOT_HW, ZF + 0.1);
        // USB-C opening and relief for the plug body
        zc = USB_H / 2;
        yz(XLO - 0.1, XL + 0.1) rr(-4.7, zc - 1.7, 4.7, zc + 1.7, 1.2);
        yz(XLO - 0.1, XLO + 1.2) rr(-6.2, zc - 3, 6.2, zc + 3, 1.5);
        // blind snap grooves
        for (t = TONGUES) side(t[0]) yz(t[2] - HOOK_END - HOOK_LEN - 0.4, t[2] - HOOK_END + 0.4) {
            a = YI + SEAT - 0.1; b = YI + SEAT + 0.7;
            polygon([[a, Z_LIP], [b - 0.25, Z_LIP], [b, Z_LIP + 0.25], [b, ZL + 0.1], [a, ZL + 0.1]]);
        }
        // pry slot
        bx(PRY_X[0] - 0.4, YI + SEAT - 0.1, ZB - 0.1, PRY_X[1] + 0.4, YO + 0.1, ZB + PRY_T + PRY_SLIT);
    }
}

// ---------------------------------------------------------------- back lid
// hook_in: hooks moved inward (flexed tongues); preload: 0 for the "touches nothing" check
module lid_core(hook_in = 0, preload = PRELOAD) {
    z0 = Z_LIP - (LID_FIT + preload) * COT_H;
    hp = min(HOOK, (ZL - z0 - 0.02) / (COT_L + COT_H));
    module lid2d(i) { rr(XL - SEAT + LID_FIT + i, -LID_Y + i, XR + SEAT - LID_FIT - i, LID_Y - i, RI + SEAT - LID_FIT - i); }
    difference() {
        hull() { at(ZB) lid2d(0.5); zx(ZB + 0.5, ZL - 0.3) lid2d(0); at(ZL - E) lid2d(0.3); }
        for (t = TONGUES) side(t[0]) {
            w = t[3] * TONGUE_SCALE;
            bx(t[1], LID_Y - w - 1, ZB - 0.1, t[2] + 0.8, LID_Y - w, ZL + 0.1);
            bx(t[2], LID_Y - w - 1, ZB - 0.1, t[2] + 0.8, LID_Y + 0.2, ZL + 0.1);
        }
    }
    y = LID_Y - hook_in;
    for (t = TONGUES) side(t[0]) yz(t[2] - HOOK_END - HOOK_LEN, t[2] - HOOK_END)
        polygon([[y - 0.3, z0], [y, z0], [y + hp, z0 + hp * COT_H], [y + hp, ZL - hp * COT_L], [y, ZL], [y - 0.3, ZL]]);
    bx(PRY_X[0], LID_Y - 0.14, ZB, PRY_X[1], YO - 0.2, ZB + PRY_T);
}
module lid() {
    lid_core();
    for (r = RIBS) side(r[0]) bx(r[1] - 0.8, PCB_HY - 1, ZL - 0.1, r[1] + 0.8, PCB_HY, -(PCB_T + RIB_GAP));
    // plug below the jack nose
    bx(XR + SEAT - LID_FIT - 0.3, -SLOT_HW + 0.1, ZB, XRO - 0.15, SLOT_HW - 0.1, -0.5);
}

// ---------------------------------------------------------------- keypad
module button(y) {
    difference() {
        hull() {
            zx(ZK, Z_CAP - STEM_CH) stadium(SW_X, y, STEM_L, STEM_W);
            at(Z_CAP - E) stadium(SW_X, y, STEM_L - 2 * STEM_CH, STEM_W - 2 * STEM_CH);
        }
        // one layer left out under the far end: keeps the contact near the switch centre when the arm tilts
        bx(SW_X - STEM_L / 2 - 0.1, y - STEM_W / 2 - 0.1, ZK - 0.1, SW_X - 0.6, y + STEM_W / 2 + 0.1, ZK + 0.2);
    }
    if (BUMP_H > 0) hull() {
        at(Z_CAP - 0.05) stadium(SW_X, y, BUMP_L, BUMP_W);
        for (k = [0:6]) { q = sqrt(1 - pow(0.95 * k / 6, 2)); at(Z_CAP + BUMP_H * k / 6 - E) stadium(SW_X, y, BUMP_L - BUMP_W + BUMP_W * q, BUMP_W * q); }
    }
}
// flex: snap fingers moved inward, as while clipping in
module keypad(flex = 0) {
    bx(SPINE[0], -YK, ZK, SPINE[1], YK, ZKT);
    for (y = SW_Y) { button(y); bx(SW_X, y - STEM_W / 2, ZK, SPINE[0] + 0.2, y + STEM_W / 2, ZK + ARM_T); }
    y = YK - flex; c = FINGER_CH;
    for (s = [1, -1]) side(s) yz(FINGER_X0, SPINE[0] + 0.2)
        polygon([[y - FINGER_W, ZK], [y - c, ZK], [y, ZK + c], [y, ZKT - c], [y - c, ZKT], [y - FINGER_W, ZKT]]);
}

// ---------------------------------------------------------------- populated PCB (envelopes, not for printing)
module ref() {
    zx(-PCB_T, 0) rr(-PCB_HX, -PCB_HY, PCB_HX, PCB_HY, PCB_R);
    bx(OLED[0], -OLED[2], -E, OLED[1], OLED[2], OLED_PAD + OLED_GLASS);
    for (y = SW_Y) bx(SW_X - 2, y - 1.5, -E, SW_X + 2, y + 1.5, SW_HEIGHT);
    for (y = BANK_Y) bx(BANK_X - 1.25, y - 1.6, -E, BANK_X + 1.25, y + 1.6, 2.5);
    bx(USB[0], -USB[2], -E, USB[1], USB[2], USB_H);
    bx(JACK[0], -JACK[2], -E, JACK[1], JACK[2], JACK_H);
    bx(JACK[1] - E, -NOSE_HY, 0, NOSE_X, NOSE_HY, JACK_H);
}

// ---------------------------------------------------------------- checks
PATH = [-8, -5.0, -4.2, -3.4, -2.6, -1.8, -1.0, -0.5, -0.2];
// pressed button: rotation about the virtual hinge of the bent arm
fa = SPINE[0] - (SW_X + STEM_L / 2); sa = STEM_L / 2; drop = KEY_GAP + SW_TRAVEL;
tilt = drop * (fa * fa / 2 + sa * fa) / (pow(fa, 3) / 3 + sa * fa * fa + sa * sa * fa);   // rad
module pressed(y) {
    h = [SW_X + drop / tilt, 0, ZK + ARM_T / 2];
    translate(h) rotate([0, -tilt * 180 / PI, 0]) translate(-h) button(y);
}

// ---------------------------------------------------------------- output
module cut(d) { difference() { children(); bx(-50, SECT_Y - 50, -50, 50, SECT_Y + d, 50); } }   // d: keeps the cut faces from coinciding
C_TRAY = [0.22, 0.23, 0.27]; C_LID = [0.45, 0.47, 0.53]; C_KEY = [0.95, 0.55, 0.10]; C_REF = [0.15, 0.55, 0.30];

if (PART == "tray") translate([0, 0, ZF]) rotate([180, 0, 0]) tray();
else if (PART == "keypad") translate([0, 0, -ZK]) keypad();
else if (PART == "lid") translate([0, 0, -ZB]) lid();
else if (PART == "ref") ref();
else if (PART == "assembly") { color(C_TRAY) tray(); color(C_KEY) keypad(); color(C_LID) lid(); color(C_REF) ref(); }
else if (PART == "exploded") { color(C_TRAY) tray(); translate([0, 0, -14]) color(C_KEY) keypad(); translate([0, 0, -26]) color(C_REF) ref(); translate([0, 0, -36]) color(C_LID) lid(); }
else if (PART == "section") { color(C_TRAY) cut(0) tray(); color(C_KEY) cut(0.01) keypad(); color(C_LID) cut(0.02) lid(); color(C_REF) cut(0.03) ref(); }
else if (PART == "chk_tray_keypad") intersection() { tray(); keypad(); }
else if (PART == "chk_tray_ref") intersection() { tray(); translate([0, 0, -0.01]) ref(); }       // PCB 0.01 off its seat
else if (PART == "chk_keypad_ref") intersection() { keypad(); ref(); }
else if (PART == "chk_lid_ref") intersection() { lid(); ref(); }
else if (PART == "chk_lid_keypad") intersection() { lid(); keypad(); }
else if (PART == "chk_lid_tray") intersection() { tray(); translate([0, 0, -0.01]) lid_core(preload = -0.02); }   // lid 0.01 off its seat, hooks clear by the same
else if (PART == "chk_lid_path") intersection() { tray(); for (z = PATH) translate([0, 0, z]) lid_core(hook_in = HOOK); }
else if (PART == "chk_keypad_path") intersection() { tray(); for (z = PATH) translate([0, 0, z]) keypad(flex = CLIP - KEY_FIT + 0.02); }
else if (PART == "chk_pressed") intersection() { tray(); for (y = SW_Y) pressed(y); }
else if (PART == "chk_clip") intersection() { tray(); translate([0, 0, -0.3]) keypad(); }
else assert(false, str("unknown PART ", PART));
