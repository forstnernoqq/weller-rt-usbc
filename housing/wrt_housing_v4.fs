FeatureScript 3132;
import(path : "onshape/std/common.fs", version : "3132.0");

// =============================================================================================
// WRT_v2 housing (clamshell snap-fit case for the WRT_v2 soldering-iron controller PCB), v4.
// Board data in mm, frame = board seen from the FRONT (PCB bottom / B side):
//   X = x_kicad - 93, Y = y_kicad - 63, Z = outward from the PCB bottom face (front = +Z).
//   The PCB occupies Z -1.6..0; the top-side parts live at Z < -1.6.
// Parts: front tray (holds the PCB, OLED bezel, button holes, USB-C opening, exposed jack, snap grooves, pry slot),
// back lid (identical to v3), one-piece button keypad, and a reference model of the populated PCB.
// v4 vs v3: the 3 loose button caps became one keypad that clips into the tray (3 stems on flexing arms, a spine and two
// in-plane snap fingers); the OLED window is a funnel that reaches down to the glass (1 mm VHB instead of the 2 mm pad);
// only the outer capacitor row C51/C53/C55 is fitted, the keypad spine sits above the empty inner row.
// =============================================================================================
const PCB_HX = 28;
const PCB_HY = 9;
const PCB_R = 2;
const PCB_T = 1.6;

const OLED_X0 = -11.5;
const OLED_X1 = 2.9;
const OLED_HY = 5.75;
const OLED_PAD = 1.0;
const OLED_GLASS = 1.21;
const AA_CX = -4.3;
const AA_CY = 1.48;
const AA_W = 11.18;
const AA_H = 5.58;

const SW_X = 6.2;
const SW_Y = [-4.6, 0, 4.6];
const SW_HEIGHT = 2.5;
const SW_TRAVEL = 0.25;

const USB_X0 = -27.95;
const USB_X1 = -20.65;
const USB_HY = 4.47;

const JACK_X0 = 17.0;
const JACK_FACE_X = 28.5;
const NOSE_TIP_X = 31.0;
const JACK_HY = 3.5;
const NOSE_HY = 2.75;

// 47 uF bank: only the outer row (next to the jack) is fitted
const BANK_X = 15.0;
const BANK_Y = [-4.6, 0.1, 4.8];

// snap hook: length along the tongue, distance from the tongue's free end; material guesses for the printed estimate
const HOOK_LEN = 3.0;
const HOOK_END = 0.4;
const E_PETG = 1500;
const MU_PETG = 0.4;

// ------------------------------------------ sketch helpers ------------------------------------------
function skRect(sk is Sketch, name is string, x0 is number, y0 is number, x1 is number, y1 is number)
{
    skRectangle(sk, name, { "firstCorner" : vector(x0, y0) * millimeter, "secondCorner" : vector(x1, y1) * millimeter });
}

function skRoundRect(sk is Sketch, name is string, x0 is number, y0 is number, x1 is number, y1 is number, r is number)
{
    const s = sqrt(0.5);
    skLineSegment(sk, name ~ "b", { "start" : vector(x0 + r, y0) * millimeter, "end" : vector(x1 - r, y0) * millimeter });
    skArc(sk, name ~ "br", { "start" : vector(x1 - r, y0) * millimeter, "mid" : vector(x1 - r + r * s, y0 + r - r * s) * millimeter, "end" : vector(x1, y0 + r) * millimeter });
    skLineSegment(sk, name ~ "r", { "start" : vector(x1, y0 + r) * millimeter, "end" : vector(x1, y1 - r) * millimeter });
    skArc(sk, name ~ "tr", { "start" : vector(x1, y1 - r) * millimeter, "mid" : vector(x1 - r + r * s, y1 - r + r * s) * millimeter, "end" : vector(x1 - r, y1) * millimeter });
    skLineSegment(sk, name ~ "t", { "start" : vector(x1 - r, y1) * millimeter, "end" : vector(x0 + r, y1) * millimeter });
    skArc(sk, name ~ "tl", { "start" : vector(x0 + r, y1) * millimeter, "mid" : vector(x0 + r - r * s, y1 - r + r * s) * millimeter, "end" : vector(x0, y1 - r) * millimeter });
    skLineSegment(sk, name ~ "l", { "start" : vector(x0, y1 - r) * millimeter, "end" : vector(x0, y0 + r) * millimeter });
    skArc(sk, name ~ "bl", { "start" : vector(x0, y0 + r) * millimeter, "mid" : vector(x0 + r - r * s, y0 + r - r * s) * millimeter, "end" : vector(x0 + r, y0) * millimeter });
}

// obround: length len along u, width wid along v, centred at (cx, cy)
function skStadium(sk is Sketch, name is string, cx is number, cy is number, len is number, wid is number)
{
    const r = wid / 2;
    const hx = len / 2 - r;
    skLineSegment(sk, name ~ "b", { "start" : vector(cx - hx, cy - r) * millimeter, "end" : vector(cx + hx, cy - r) * millimeter });
    skArc(sk, name ~ "r", { "start" : vector(cx + hx, cy - r) * millimeter, "mid" : vector(cx + hx + r, cy) * millimeter, "end" : vector(cx + hx, cy + r) * millimeter });
    skLineSegment(sk, name ~ "t", { "start" : vector(cx + hx, cy + r) * millimeter, "end" : vector(cx - hx, cy + r) * millimeter });
    skArc(sk, name ~ "l", { "start" : vector(cx - hx, cy + r) * millimeter, "mid" : vector(cx - hx - r, cy) * millimeter, "end" : vector(cx - hx, cy - r) * millimeter });
}

function skPoly(sk is Sketch, name is string, pts is array)
{
    const n = size(pts);
    for (var i = 0; i < n; i += 1)
    {
        const a = pts[i];
        const b = pts[(i + 1) % n];
        skLineSegment(sk, name ~ i, { "start" : vector(a[0], a[1]) * millimeter, "end" : vector(b[0], b[1]) * millimeter });
    }
}

// ------------------------------------------ solid helpers ------------------------------------------
function prism(context is Context, id is Id, origin is Vector, normal is Vector, xdir is Vector, depth is number, profile is function) returns Query
{
    var sk = newSketchOnPlane(context, id + "sk", { "sketchPlane" : plane(origin * millimeter, normal, xdir) });
    profile(sk);
    skSolve(sk);
    opExtrude(context, id + "ex", { "entities" : qSketchRegion(id + "sk"), "direction" : normal, "endBound" : BoundingType.BLIND, "endDepth" : depth * millimeter });
    return qCreatedBy(id + "ex", EntityType.BODY);
}

// profile in the XY plane (u = X, v = Y), extruded along +Z from z0
function prismXY(context is Context, id is Id, z0 is number, depth is number, profile is function) returns Query
{
    return prism(context, id, vector(0, 0, z0), vector(0, 0, 1), vector(1, 0, 0), depth, profile);
}

// profile in the YZ plane (u = Y, v = Z), extruded along +X from x0
function prismYZ(context is Context, id is Id, x0 is number, depth is number, profile is function) returns Query
{
    return prism(context, id, vector(x0, 0, 0), vector(1, 0, 0), vector(0, 1, 0), depth, profile);
}

function boxXYZ(context is Context, id is Id, x0 is number, y0 is number, z0 is number, x1 is number, y1 is number, z1 is number) returns Query
{
    return prismXY(context, id, z0, z1 - z0, function(sk is Sketch) { skRect(sk, "r", x0, y0, x1, y1); });
}

// solid between two parallel profiles at heights zA and zB (same topology)
function frustumXY(context is Context, id is Id, zA is number, profileA is function, zB is number, profileB is function) returns Query
{
    const skA = newSketchOnPlane(context, id + "a", { "sketchPlane" : plane(vector(0, 0, zA) * millimeter, vector(0, 0, 1), vector(1, 0, 0)) });
    profileA(skA);
    skSolve(skA);
    const skB = newSketchOnPlane(context, id + "b", { "sketchPlane" : plane(vector(0, 0, zB) * millimeter, vector(0, 0, 1), vector(1, 0, 0)) });
    profileB(skB);
    skSolve(skB);
    opLoft(context, id + "loft", { "profileSubqueries" : [qSketchRegion(id + "a"), qSketchRegion(id + "b")], "bodyType" : ToolBodyType.SOLID });
    return qCreatedBy(id + "loft", EntityType.BODY);
}

function subtractTools(context is Context, id is Id, target is Query, tools is Query)
{
    opBoolean(context, id, { "tools" : tools, "targets" : target, "operationType" : BooleanOperationType.SUBTRACTION });
}

function cnt(context is Context, q is Query) returns number
{
    return size(evaluateQuery(context, q));
}

function describe(context is Context, label is string, q is Query)
{
    if (cnt(context, q) == 0)
    {
        println(label ~ ": EMPTY query");
        return;
    }
    const v = evVolume(context, { "entities" : q }) / (millimeter ^ 3);
    const b = evBox3d(context, { "topology" : q });
    const lo = b.minCorner / millimeter;
    const hi = b.maxCorner / millimeter;
    println(label ~ ": n=" ~ cnt(context, q) ~ " vol=" ~ roundToPrecision(v, 2) ~ " box " ~ roundToPrecision(lo[0], 2) ~ "," ~ roundToPrecision(lo[1], 2) ~ "," ~ roundToPrecision(lo[2], 2) ~ " .. " ~ roundToPrecision(hi[0], 2) ~ "," ~ roundToPrecision(hi[1], 2) ~ "," ~ roundToPrecision(hi[2], 2));
}

function overlapCount(context is Context, a is Query, b is Query) returns number
{
    const hits = evCollision(context, { "tools" : a, "targets" : b });
    var overlaps = 0;
    for (var h in hits)
    {
        const t = "" ~ h["type"];
        if (t == "INTERFERE" || t == "TOOL_IN_TARGET" || t == "TARGET_IN_TOOL")
            overlaps += 1;
    }
    return overlaps;
}

function collisionSummary(context is Context, label is string, a is Query, b is Query)
{
    const hits = evCollision(context, { "tools" : a, "targets" : b });
    var overlaps = 0;
    var abuts = 0;
    for (var h in hits)
    {
        const t = "" ~ h["type"];
        if (t == "INTERFERE" || t == "TOOL_IN_TARGET" || t == "TARGET_IN_TOOL")
            overlaps += 1;
        else
            abuts += 1;
    }
    println("collision " ~ label ~ ": overlaps=" ~ overlaps ~ " touching=" ~ abuts);
}

// Lid plate with chamfers, snap tongues, hooks and the pry tab (no clamp ribs, no tail plug). Unchanged since v3.
// dz shifts it along Z; hookShift moves the hooks inward (simulates the flexed tongues, used for the insertion-path check).
// Hook profile (Y outward, Z forward): lead-in ramp on the front side (angle leadAngle from the insertion axis, gentle),
// holding face on the back side (angle holdAngle, steeper). Both measured from the Z axis, so 45 would be a symmetric hook.
// The holding face passes through the tray's lip edge when the tongue is flexed inward by "preload": that draws the lid onto its seat.
function buildLidCore(context is Context, id is Id, p is map, dz is number, hookShift is number) returns Query
{
    const lid = prismXY(context, id + "lid", p.zBack + dz, p.lidT, function(sk is Sketch) { skRoundRect(sk, "l", p.lidX0, -p.lidY, p.lidX1, p.lidY, p.lidR); });
    opChamfer(context, id + "chBack", { "entities" : qAdjacent(qCapEntity(id + "lid" + "ex", CapType.START, EntityType.FACE), AdjacencyType.EDGE, EntityType.EDGE), "chamferType" : ChamferType.EQUAL_OFFSETS, "width" : 0.5 * millimeter });
    opChamfer(context, id + "chFront", { "entities" : qAdjacent(qCapEntity(id + "lid" + "ex", CapType.END, EntityType.FACE), AdjacencyType.EDGE, EntityType.EDGE), "chamferType" : ChamferType.EQUAL_OFFSETS, "width" : 0.3 * millimeter });

    var slits = [];
    for (var i = 0; i < size(p.tongues); i += 1)
    {
        const tg = p.tongues[i];
        const s = tg[0];
        const tw = tg[3] * p.tongueScale;
        const yA = p.lidY - tw - 1.0;
        const yB = p.lidY - tw;
        slits = append(slits, boxXYZ(context, id + ("slot" ~ i), tg[1], min(s * yA, s * yB), p.zBack + dz - 0.1, tg[2] + 0.8, max(s * yA, s * yB), p.zLid + dz + 0.1));
        slits = append(slits, boxXYZ(context, id + ("slit" ~ i), tg[2], min(s * yA, s * (p.lidY + 0.2)), p.zBack + dz - 0.1, tg[2] + 0.8, max(s * yA, s * (p.lidY + 0.2)), p.zLid + dz + 0.1));
    }
    subtractTools(context, id + "lidSlits", lid, qUnion(slits));

    const z0 = p.zLip - (p.lidFit + p.preload) * p.cotH;
    // the two hook faces must not cross before they reach the tip (happens in the preload-0 probe): shorten the probe hook if needed
    const hpEff = min(p.hp, (p.zLid - z0 - 0.02) / (p.cotL + p.cotH));
    const yr = p.lidY - hookShift;
    var parts = [lid];
    for (var i = 0; i < size(p.tongues); i += 1)
    {
        const tg = p.tongues[i];
        const s = tg[0];
        parts = append(parts, prismYZ(context, id + ("hook" ~ i), tg[2] - HOOK_END - HOOK_LEN, HOOK_LEN, function(sk is Sketch) {
                    skPoly(sk, "h", [[s * (yr - 0.3), z0 + dz], [s * yr, z0 + dz], [s * (yr + hpEff), z0 + hpEff * p.cotH + dz], [s * (yr + hpEff), p.zLid - hpEff * p.cotL + dz], [s * yr, p.zLid + dz], [s * (yr - 0.3), p.zLid + dz]]);
                }));
    }
    if (p.pry)
    {
        parts = append(parts, boxXYZ(context, id + "pryTab", p.pryX0, p.lidY - 0.14, p.zBack + dz, p.pryX1, p.pryY1, p.zBack + p.tabT + dz));
    }
    opBoolean(context, id + "join", { "tools" : qUnion(parts), "operationType" : BooleanOperationType.UNION });
    return lid;
}

// One-piece keypad, flat on its PCB side (prints without supports, stems up): a spine across the tray, three flexing arms that
// carry the stems, and two in-plane snap fingers along the side walls whose chamfered edge clips behind the tray's wall bumps.
// dz shifts it along Z; shift moves the fingers inward (simulates the flexed fingers while it is clipped in).
function buildKeypad(context is Context, id is Id, k is map, dz is number, shift is number) returns Query
{
    const z0 = k.z0 + dz;
    const zT = k.zTop + dz;
    const hw = k.stemW / 2;
    const spine = boxXYZ(context, id + "spine", k.spX0, -k.yF, z0, k.spX1, k.yF, zT);
    var parts = [spine];
    for (var i = 0; i < 3; i += 1)
    {
        const by = SW_Y[i];
        const stem = prismXY(context, id + ("stem" ~ i), z0, k.zCap - k.z0, function(sk is Sketch) { skStadium(sk, "s", SW_X, by, k.stemL, k.stemW); });
        opChamfer(context, id + ("stemCh" ~ i), { "entities" : qAdjacent(qCapEntity(id + ("stem" ~ i) + "ex", CapType.END, EntityType.FACE), AdjacencyType.EDGE, EntityType.EDGE), "chamferType" : ChamferType.EQUAL_OFFSETS, "width" : 0.35 * millimeter });
        // one layer is left out under the far end of the stem: the arm tilts when pressed, this keeps the contact near the switch centre
        const relief = boxXYZ(context, id + ("relief" ~ i), SW_X - k.stemL / 2 - 0.1, by - hw - 0.1, z0 - 0.1, SW_X - 0.6, by + hw + 0.1, z0 + 0.2);
        subtractTools(context, id + ("reliefCut" ~ i), stem, relief);
        parts = append(parts, stem);
        parts = append(parts, boxXYZ(context, id + ("arm" ~ i), SW_X, by - hw, z0, k.spX0 + 0.2, by + hw, z0 + k.armT));
    }
    for (var i = 0; i < 2; i += 1)
    {
        const s = 1 - 2 * i;
        const yo = k.yF - shift;
        const c = k.fingerCh;
        parts = append(parts, prismYZ(context, id + ("finger" ~ i), k.fX0, k.spX0 + 0.2 - k.fX0, function(sk is Sketch) {
                    skPoly(sk, "f", [[s * (yo - k.fingerW), z0], [s * (yo - c), z0], [s * yo, z0 + c], [s * yo, zT - c], [s * (yo - c), zT], [s * (yo - k.fingerW), zT]]);
                }));
    }
    opBoolean(context, id + "join", { "tools" : qUnion(parts), "operationType" : BooleanOperationType.UNION });
    return spine;
}

// ------------------------------------------ the feature ------------------------------------------
annotation { "Feature Type Name" : "WRT_v2 housing" }
export const wrtHousing = defineFeature(function(context is Context, id is Id, definition is map)
    precondition
    {
        annotation { "Name" : "Gap between PCB and walls" }
        isLength(definition.clearance, NONNEGATIVE_LENGTH_BOUNDS);

        annotation { "Name" : "Wall thickness, long sides" }
        isLength(definition.wallSide, NONNEGATIVE_LENGTH_BOUNDS);

        annotation { "Name" : "Wall thickness, USB-C end" }
        isLength(definition.wallEnd, NONNEGATIVE_LENGTH_BOUNDS);

        annotation { "Name" : "Front plate thickness" }
        isLength(definition.plate, NONNEGATIVE_LENGTH_BOUNDS);

        annotation { "Name" : "Back lid thickness" }
        isLength(definition.lidThickness, NONNEGATIVE_LENGTH_BOUNDS);

        annotation { "Name" : "Front depth (PCB bottom face to front plate)" }
        isLength(definition.frontDepth, NONNEGATIVE_LENGTH_BOUNDS);

        annotation { "Name" : "Back depth (PCB top face to lid)" }
        isLength(definition.backDepth, NONNEGATIVE_LENGTH_BOUNDS);

        annotation { "Name" : "OLED window margin per side" }
        isLength(definition.windowMargin, NONNEGATIVE_LENGTH_BOUNDS);

        annotation { "Name" : "OLED bezel gap to the glass" }
        isLength(definition.bezelGap, NONNEGATIVE_LENGTH_BOUNDS);

        annotation { "Name" : "Jack height (measured)" }
        isLength(definition.jackHeight, NONNEGATIVE_LENGTH_BOUNDS);

        annotation { "Name" : "USB-C height (measured)" }
        isLength(definition.usbHeight, NONNEGATIVE_LENGTH_BOUNDS);

        annotation { "Name" : "Button hole clearance per side" }
        isLength(definition.btnClear, NONNEGATIVE_LENGTH_BOUNDS);

        annotation { "Name" : "Keypad gap to the switch tops" }
        isLength(definition.keypadGap, NONNEGATIVE_LENGTH_BOUNDS);

        annotation { "Name" : "Keypad arm thickness (smaller = softer)" }
        isLength(definition.armThickness, NONNEGATIVE_LENGTH_BOUNDS);

        annotation { "Name" : "Keypad fit gap (smaller = tighter)" }
        isLength(definition.keypadFit, NONNEGATIVE_LENGTH_BOUNDS);

        annotation { "Name" : "Keypad clip bump height (tray, bigger = firmer)" }
        isLength(definition.keypadBump, NONNEGATIVE_LENGTH_BOUNDS);

        annotation { "Name" : "Lid rib gap to PCB top face" }
        isLength(definition.ribGap, NONNEGATIVE_LENGTH_BOUNDS);

        annotation { "Name" : "Lid fit gap per side (smaller = tighter)" }
        isLength(definition.lidFit, NONNEGATIVE_LENGTH_BOUNDS);

        annotation { "Name" : "Lip thickness below the snap grooves (tray)" }
        isLength(definition.lipThickness, NONNEGATIVE_LENGTH_BOUNDS);

        annotation { "Name" : "Snap hook protrusion (bigger = firmer)" }
        isLength(definition.hookProtrusion, NONNEGATIVE_LENGTH_BOUNDS);

        annotation { "Name" : "Snap hook preload (draws the lid onto its seat)" }
        isLength(definition.hookPreload, NONNEGATIVE_LENGTH_BOUNDS);

        annotation { "Name" : "Snap hook lead-in angle from the insertion direction (smaller = easier to close)" }
        isAngle(definition.hookLeadAngle, ANGLE_360_BOUNDS);

        annotation { "Name" : "Snap hook holding angle from the insertion direction (bigger = holds harder)" }
        isAngle(definition.hookHoldAngle, ANGLE_360_BOUNDS);

        annotation { "Name" : "Snap tongue width scale (bigger = much firmer)" }
        isReal(definition.tongueScale, POSITIVE_REAL_BOUNDS);

        annotation { "Name" : "Add pry slot and pry tab (+Y side)" }
        definition.pryTab is boolean;

        annotation { "Name" : "Add PCB reference body (not for printing)" }
        definition.showReference is boolean;
    }
    {
        const clr = definition.clearance / millimeter;
        const wallSide = definition.wallSide / millimeter;
        const wallEnd = definition.wallEnd / millimeter;
        const plate = definition.plate / millimeter;
        const lidT = definition.lidThickness / millimeter;
        const frontDepth = definition.frontDepth / millimeter;
        const backDepth = definition.backDepth / millimeter;
        const winMargin = definition.windowMargin / millimeter;
        const bezelGap = definition.bezelGap / millimeter;
        const jackH = definition.jackHeight / millimeter;
        const usbH = definition.usbHeight / millimeter;
        const btnClear = definition.btnClear / millimeter;
        const keyGap = definition.keypadGap / millimeter;
        const armT = definition.armThickness / millimeter;
        const keyFit = definition.keypadFit / millimeter;
        const bump = definition.keypadBump / millimeter;
        const ribGap = definition.ribGap / millimeter;
        const lidFit = definition.lidFit / millimeter;
        const lipT = definition.lipThickness / millimeter;
        const hp = definition.hookProtrusion / millimeter;
        const preload = definition.hookPreload / millimeter;
        const cotL = 1 / tan(definition.hookLeadAngle);
        const cotH = 1 / tan(definition.hookHoldAngle);

        // derived frame
        const xLin = -(PCB_HX + clr);
        const xRin = JACK_FACE_X + 0.3;
        const yIn = PCB_HY + clr;
        const rIn = PCB_R + clr;
        const xLout = xLin - wallEnd;
        const xRout = NOSE_TIP_X;
        const yOut = yIn + wallSide;
        const rOut = 4.0;
        const zFront = frontDepth + plate;
        const zLid = -(PCB_T + backDepth);
        const zBack = zLid - lidT;
        const zLip = zBack + lipT;
        const seat = 0.7;
        const slotHW = 3.2;
        const tabT = 1.2;
        const slitH = 0.7;

        // snap tongues [side (+1 = +Y), xa (root), xb (free end), width] and lid clamp ribs [side, X]
        const tongues = [[1, -25.5, -10.5, 2.6], [1, 6.0, 20.5, 2.4], [-1, -25.5, -10.5, 2.6], [-1, 4.8, 18.8, 2.2]];
        const ribs = [[1, -6.0], [1, 23.1], [-1, 3.0], [-1, 21.0]];

        const lidY = yIn + seat - lidFit;
        const p = { "zBack" : zBack, "zLid" : zLid, "zLip" : zLip, "lidT" : lidT, "lidX0" : xLin - seat + lidFit, "lidX1" : xRin + seat - lidFit, "lidY" : lidY, "lidR" : rIn + seat - lidFit, "lidFit" : lidFit, "preload" : preload, "hp" : hp, "tongues" : tongues, "tongueScale" : definition.tongueScale, "cotL" : cotL, "cotH" : cotH, "pry" : definition.pryTab, "pryX0" : -4.8, "pryX1" : 5.2, "pryY1" : yOut - 0.2, "tabT" : tabT };

        const z0 = zLip - (lidFit + preload) * cotH;
        const apex = (zLid - hp * cotL) - (z0 + hp * cotH);
        if (apex < 0.02)
            throw regenError("The snap hook does not fit between the lip and the lid face: lower the protrusion, preload or angles, or thicken the lid.");

        // keypad: Z from just above the switch tops to just below the front plate; spine over the empty inner capacitor row
        const k = { "z0" : SW_HEIGHT + keyGap, "zTop" : frontDepth - 0.05, "zCap" : zFront + 0.6, "stemL" : 3.7, "stemW" : 2.7, "armT" : armT, "spX0" : 12.0, "spX1" : 13.4, "yF" : yIn - keyFit, "fX0" : 4.6, "fingerW" : 1.0, "fingerCh" : 0.4 };
        const tiltClr = 0.35; // extra hole room on the side the stem top swings to when an arm bends
        const bumpX0 = 4.4;
        const bumpX1 = 6.4;
        // the bump's 45 degree holding face runs 0.08 below the chamfer of the seated finger
        const zBump = k.z0 + keyFit + k.fingerCh - bump - 0.08;
        if (k.zTop - k.z0 < armT + 0.2 || k.zTop - k.z0 < 2 * k.fingerCh + 0.1)
            throw regenError("Not enough height between the switches and the front plate for the keypad: raise the front depth.");

        // ===================================== FRONT TRAY =====================================
        const tray = prismXY(context, id + "tray", zBack, zFront - zBack, function(sk is Sketch) { skRoundRect(sk, "o", xLout, -yOut, xRout, yOut, rOut); });
        // soft front edge
        opFillet(context, id + "frontFillet", { "entities" : qAdjacent(qCapEntity(id + "tray" + "ex", CapType.END, EntityType.FACE), AdjacencyType.EDGE, EntityType.EDGE), "radius" : 1.0 * millimeter });

        const cavity = prismXY(context, id + "cav", zBack - 0.1, frontDepth - (zBack - 0.1), function(sk is Sketch) { skRoundRect(sk, "c", xLin, -yIn, xRin, yIn, rIn); });
        // everything in "keep" stays standing in the cavity
        var keep = [];
        // PCB support ledges (45 degree triangles, contact face at Z = 0), interrupted where the keypad drops in; right-end stops
        const ledgeX = [[-26, 4.0], [13.9, 26]];
        for (var i = 0; i < 2; i += 1)
        {
            const s = 1 - 2 * i;
            for (var j = 0; j < 2; j += 1)
            {
                keep = append(keep, prismYZ(context, id + ("ledge" ~ i ~ "x" ~ j), ledgeX[j][0], ledgeX[j][1] - ledgeX[j][0], function(sk is Sketch) { skPoly(sk, "t", [[s * (yIn - 1.5), 0], [s * (yIn + 0.3), 0], [s * (yIn + 0.3), 1.8]]); }));
            }
            // clip bump for the keypad finger
            keep = append(keep, prismYZ(context, id + ("bump" ~ i), bumpX0, bumpX1 - bumpX0, function(sk is Sketch) { skPoly(sk, "t", [[s * (yIn - bump), zBump], [s * (yIn + 0.3), zBump + bump + 0.3], [s * (yIn + 0.3), zBump - bump - 0.3]]); }));
            // post between two arms, in front of the spine
            keep = append(keep, boxXYZ(context, id + ("post" ~ i), 9.6, s * 2.3 - 0.7, k.z0, k.spX0 - keyFit, s * 2.3 + 0.7, frontDepth + 0.1));
        }
        // rib behind the spine (0.4 above the fitted capacitors)
        keep = append(keep, boxXYZ(context, id + "spineRib", k.spX1 + keyFit, -7.0, k.z0 + 0.3, k.spX1 + keyFit + 0.8, 7.0, frontDepth + 0.1));
        keep = append(keep, boxXYZ(context, id + "stopP", PCB_HX + 0.2, 5.0, -2.0, xRin + 0.3, 7.0, 1.0));
        keep = append(keep, boxXYZ(context, id + "stopN", PCB_HX + 0.2, -7.0, -2.0, xRin + 0.3, -5.0, 1.0));

        // OLED bezel: a funnel from the front face down to just above the glass. Straight land 0.4 at the glass, then sloped walls;
        // the button side is steeper so that the wall to the button holes stays solid.
        const wx0 = AA_CX - AA_W / 2 - winMargin;
        const wx1 = AA_CX + AA_W / 2 + winMargin;
        const wy0 = AA_CY - AA_H / 2 - winMargin;
        const wy1 = AA_CY + AA_H / 2 + winMargin;
        const zBez = OLED_PAD + OLED_GLASS + bezelGap;
        const zFun = zBez + 0.4;
        const fo = 1.8;
        const foR = 1.1;
        const atCeil = (frontDepth - zFun) / (zFront - zFun);
        const bw = 0.85;
        keep = append(keep, boxXYZ(context, id + "bezel", wx0 - fo * atCeil - bw, wy0 - fo * atCeil - bw, zBez, wx1 + foR * atCeil + bw, wy1 + fo * atCeil + bw, frontDepth + 0.1));
        subtractTools(context, id + "cavMod", cavity, qUnion(keep));
        subtractTools(context, id + "trayCav", tray, cavity);

        // lid seat
        const pocket = prismXY(context, id + "pocket", zBack - 0.1, zLid - (zBack - 0.1), function(sk is Sketch) { skRoundRect(sk, "p", xLin - seat, -(yIn + seat), xRin + seat, yIn + seat, rIn + seat); });
        subtractTools(context, id + "trayPocket", tray, pocket);

        // openings
        var cuts = [];
        cuts = append(cuts, boxXYZ(context, id + "oledWin", wx0, wy0, zBez - 0.1, wx1, wy1, zFront + 0.1));
        const over = 0.1 / (zFront - zFun); // the funnel tool runs 0.1 past the front face at the same slope
        cuts = append(cuts, frustumXY(context, id + "funnel", zFront + 0.1, function(sk is Sketch) { skRect(sk, "r", wx0 - fo * (1 + over), wy0 - fo * (1 + over), wx1 + foR * (1 + over), wy1 + fo * (1 + over)); }, zFun, function(sk is Sketch) { skRect(sk, "r", wx0, wy0, wx1, wy1); }));

        const holeL = k.stemL + btnClear + tiltClr;
        const holeW = k.stemW + 2 * btnClear;
        const holeX = SW_X + (btnClear - tiltClr) / 2;
        for (var i = 0; i < 3; i += 1)
        {
            const by = SW_Y[i];
            cuts = append(cuts, prismXY(context, id + ("btnHole" ~ i), frontDepth - 0.1, plate + 0.2, function(sk is Sketch) { skStadium(sk, "s", holeX, by, holeL, holeW); }));
            // 0.3 x 45 degree chamfer at the front face (keeps a squashed first layer away from the stem)
            cuts = append(cuts, frustumXY(context, id + ("btnCh" ~ i), zFront + 0.1, function(sk is Sketch) { skStadium(sk, "s", holeX, by, holeL + 0.8, holeW + 0.8); }, zFront - 0.3, function(sk is Sketch) { skStadium(sk, "s", holeX, by, holeL, holeW); }));
        }
        // exposed jack: window over the body, and a through-slot (front to back) for the nose so the PCB drops in straight from the back
        cuts = append(cuts, boxXYZ(context, id + "jackWin", JACK_X0 - 0.3, -(JACK_HY + 0.3), frontDepth - 0.1, xRin, JACK_HY + 0.3, zFront + 0.1));
        cuts = append(cuts, boxXYZ(context, id + "jackSlot", xRin - 0.1, -slotHW, zBack - 0.1, xRout + 0.1, slotHW, zFront + 0.1));
        const usbZ = usbH / 2;
        cuts = append(cuts, prismYZ(context, id + "usbOpen", xLout - 0.1, (xLin + 0.1) - (xLout - 0.1), function(sk is Sketch) { skRoundRect(sk, "u", -4.7, usbZ - 1.7, 4.7, usbZ + 1.7, 1.2); }));
        cuts = append(cuts, prismYZ(context, id + "usbRelief", xLout - 0.1, 1.3, function(sk is Sketch) { skRoundRect(sk, "u", -6.2, usbZ - 3.0, 6.2, usbZ + 3.0, 1.5); }));
        // blind snap grooves in the lid seat walls (the lip below each groove is what the hooks catch on);
        // the root corner at the lip is chamfered 0.25 to spread the load
        for (var i = 0; i < size(tongues); i += 1)
        {
            const tg = tongues[i];
            const s = tg[0];
            const ya = yIn + seat - 0.1;
            const yb = yIn + seat + 0.7;
            const gx0 = tg[2] - HOOK_END - HOOK_LEN - 0.4;
            const gx1 = tg[2] - HOOK_END + 0.4;
            cuts = append(cuts, prismYZ(context, id + ("groove" ~ i), gx0, gx1 - gx0, function(sk is Sketch) {
                        skPoly(sk, "g", [[s * ya, zLip], [s * (yb - 0.25), zLip], [s * yb, zLip + 0.25], [s * yb, zLid + 0.1], [s * ya, zLid + 0.1]]);
                    }));
        }
        // pry slot: the wall is cut away from the rim up to a slit above the lid's pry tab (twist a thin blade in the slit)
        if (definition.pryTab)
        {
            cuts = append(cuts, boxXYZ(context, id + "pryNotch", p.pryX0 - 0.4, yIn + seat - 0.1, zBack - 0.1, p.pryX1 + 0.4, yOut + 0.1, zBack + tabT + slitH));
        }
        subtractTools(context, id + "trayCuts", tray, qUnion(cuts));
        setProperty(context, { "entities" : tray, "propertyType" : PropertyType.NAME, "value" : "WRT_v2 front tray" });
        setProperty(context, { "entities" : tray, "propertyType" : PropertyType.APPEARANCE, "value" : color(0.17, 0.18, 0.21) });

        // ===================================== BACK LID =====================================
        const lid = buildLidCore(context, id + "L", p, 0, 0);
        var extras = [lid];
        for (var i = 0; i < size(ribs); i += 1)
        {
            const rb = ribs[i];
            const s = rb[0];
            const ya = s * (PCB_HY - 1.0);
            const yb = s * PCB_HY;
            extras = append(extras, boxXYZ(context, id + ("rib" ~ i), rb[1] - 0.8, min(ya, yb), zLid - 0.1, rb[1] + 0.8, max(ya, yb), -(PCB_T + ribGap)));
        }
        // tail plug: fills the nose slot below the jack (gap of 0.5 to the nose)
        extras = append(extras, boxXYZ(context, id + "lidPlug", p.lidX1 - 0.3, -(slotHW - 0.1), zBack, xRout - 0.15, slotHW - 0.1, -0.5));
        opBoolean(context, id + "lidJoin", { "tools" : qUnion(extras), "operationType" : BooleanOperationType.UNION });
        setProperty(context, { "entities" : lid, "propertyType" : PropertyType.NAME, "value" : "WRT_v2 back lid" });
        setProperty(context, { "entities" : lid, "propertyType" : PropertyType.APPEARANCE, "value" : color(0.40, 0.42, 0.47) });

        // ===================================== KEYPAD =====================================
        const keypad = buildKeypad(context, id + "K", k, 0, 0);
        setProperty(context, { "entities" : keypad, "propertyType" : PropertyType.NAME, "value" : "WRT_v2 button keypad" });
        setProperty(context, { "entities" : keypad, "propertyType" : PropertyType.APPEARANCE, "value" : color(0.95, 0.55, 0.10) });

        // ===================================== CHECKS =====================================
        println("front plane Z=" ~ roundToPrecision(zFront, 2) ~ " back plane Z=" ~ roundToPrecision(zBack, 2) ~ " total thickness " ~ roundToPrecision(zFront - zBack, 2) ~ "; OLED glass top Z=" ~ roundToPrecision(OLED_PAD + OLED_GLASS, 2) ~ " bezel edge Z=" ~ roundToPrecision(zBez, 2) ~ "; jack top " ~ roundToPrecision(jackH, 2) ~ "; keypad Z " ~ roundToPrecision(k.z0, 2) ~ ".." ~ roundToPrecision(k.zTop, 2) ~ " bump apex Z=" ~ roundToPrecision(zBump, 2));
        println("snap: lip top Z=" ~ roundToPrecision(zLip, 2) ~ " hook root-bottom Z=" ~ roundToPrecision(z0, 3) ~ " apex thickness=" ~ roundToPrecision(apex, 3) ~ " release flex=" ~ roundToPrecision(hp - lidFit, 3) ~ " seated flex=" ~ roundToPrecision(preload, 3) ~ " lid Y half-width=" ~ roundToPrecision(lidY, 3));

        // beam-theory estimate of the snap (printed PETG, not measured): cantilever tongue, rigid hook block, root compliance
        var totalIn = 0;
        var totalOut = 0;
        const flexY = hp - lidFit;
        for (var i = 0; i < size(tongues); i += 1)
        {
            const tg = tongues[i];
            const tw = tg[3] * definition.tongueScale;
            const fl = (tg[2] - tg[1]) - (HOOK_END + HOOK_LEN);
            const kk = E_PETG * lidT * tw ^ 3 / (4 * (fl + 0.5 * tw) ^ 3);
            const ww = kk * flexY;
            totalIn += ww * tan(definition.hookLeadAngle + atan(MU_PETG));
            totalOut += ww * tan(definition.hookHoldAngle + atan(MU_PETG));
        }
        println("lid snap estimate total: close " ~ roundToPrecision(totalIn, 0) ~ " N, pull straight off " ~ roundToPrecision(totalOut, 0) ~ " N (E " ~ E_PETG ~ " MPa, friction " ~ MU_PETG ~ ", not measured)");

        // keypad arm: cantilever of length fa from the spine, rigid stem of half length sa, finger force at the stem centre
        const fa = k.spX0 - (SW_X + k.stemL / 2);
        const sa = k.stemL / 2;
        const ei = E_PETG * k.stemW * armT ^ 3 / 12;
        const drop = keyGap + SW_TRAVEL;
        const cDefl = fa ^ 3 / 3 + sa * fa ^ 2 + sa ^ 2 * fa;
        const force = drop * ei / cDefl;
        const tilt = force * (fa ^ 2 / 2 + sa * fa) / ei;
        println("keypad arm estimate: drop " ~ roundToPrecision(drop, 2) ~ " mm, arm force " ~ roundToPrecision(force, 2) ~ " N, strain " ~ roundToPrecision(force * (fa + sa) * armT / 2 / ei * 100, 2) ~ " %, tilt " ~ roundToPrecision(tilt * 57.2958, 1) ~ " deg");
        const fLen = k.spX0 - bumpX1;
        const fFlex = bump - keyFit;
        const fForce = E_PETG * (k.zTop - k.z0) * k.fingerW ^ 3 / (4 * fLen ^ 3) * fFlex;
        println("keypad clip estimate: finger flex " ~ roundToPrecision(fFlex, 2) ~ " mm, strain " ~ roundToPrecision(3 * k.fingerW * fFlex / (2 * fLen ^ 2) * 100, 2) ~ " %, hold " ~ roundToPrecision(2 * fForce * tan(45 * degree + atan(MU_PETG)), 1) ~ " N");

        describe(context, "tray", tray);
        describe(context, "lid", lid);
        describe(context, "keypad", keypad);
        collisionSummary(context, "tray vs lid (hooks overlap the lip by the preload wedge on purpose)", tray, lid);
        collisionSummary(context, "tray vs keypad", tray, keypad);
        collisionSummary(context, "lid vs keypad", lid, keypad);

        // the same lid with preload 0 must not touch the tray anywhere except the seat
        var p0 = p;
        p0["preload"] = 0;
        const probe0 = buildLidCore(context, id + "Pre", p0, 0, 0);
        println("lid with preload 0 at the seat: overlaps with tray = " ~ overlapCount(context, probe0, tray));
        opDeleteBodies(context, id + "Predel", { "entities" : probe0 });

        // hooks retracted flush with the tongue must pass the tray along the whole insertion path
        const dzs = [-8, -5.0, -4.2, -3.4, -2.6, -1.8, -1.0, -0.5, -0.2, 0];
        var lidPath = "";
        var keyPath = "";
        for (var n = 0; n < size(dzs); n += 1)
        {
            const probe = buildLidCore(context, id + ("P" ~ n), p, dzs[n], hp);
            lidPath = lidPath ~ " " ~ overlapCount(context, probe, tray);
            opDeleteBodies(context, id + ("Pdel" ~ n), { "entities" : probe });
            // keypad with its fingers flexed inward, same path
            const probeK = buildKeypad(context, id + ("KP" ~ n), k, dzs[n], fFlex + 0.02);
            keyPath = keyPath ~ " " ~ overlapCount(context, probeK, tray);
            opDeleteBodies(context, id + ("KPdel" ~ n), { "entities" : probeK });
        }
        println("insertion path, overlaps with the tray per step: lid (hooks retracted)" ~ lidPath ~ " | keypad (fingers flexed)" ~ keyPath);
        // unflexed fingers must be caught by the bumps when the keypad is pulled back by 0.3
        const probeH = buildKeypad(context, id + "KH", k, -0.3, 0);
        println("keypad pulled back 0.3 without flexing: overlaps with tray = " ~ overlapCount(context, probeH, tray) ~ " (must be > 0)");
        opDeleteBodies(context, id + "KHdel", { "entities" : probeH });
        // pressed stems: rotated about the virtual hinge of the bent arm, must stay clear of the hole walls
        var pressed = "";
        for (var i = 0; i < 3; i += 1)
        {
            const by = SW_Y[i];
            const st = prismXY(context, id + ("press" ~ i), k.z0, k.zCap - k.z0, function(sk is Sketch) { skStadium(sk, "s", SW_X, by, k.stemL, k.stemW); });
            opTransform(context, id + ("pressT" ~ i), { "bodies" : st, "transform" : rotationAround(line(vector(SW_X + drop / tilt, 0, k.z0 + armT / 2) * millimeter, vector(0, 1, 0)), -tilt * radian) });
            const pb = evBox3d(context, { "topology" : st });
            pressed = pressed ~ " " ~ overlapCount(context, st, tray) ~ " (X min " ~ roundToPrecision(pb.minCorner[0] / millimeter, 2) ~ ", Z top " ~ roundToPrecision(pb.maxCorner[2] / millimeter, 2) ~ ")";
            opDeleteBodies(context, id + ("pressD" ~ i), { "entities" : st });
        }
        println("pressed stems, overlaps with the tray:" ~ pressed);

        if (definition.showReference)
        {
            const pcb = prismXY(context, id + "refPcb", -PCB_T, PCB_T, function(sk is Sketch) { skRoundRect(sk, "p", -PCB_HX, -PCB_HY, PCB_HX, PCB_HY, PCB_R); });
            var refs = [pcb];
            refs = append(refs, boxXYZ(context, id + "refPad", OLED_X0, -OLED_HY, 0, OLED_X1, OLED_HY, OLED_PAD));
            refs = append(refs, boxXYZ(context, id + "refGlass", OLED_X0, -OLED_HY, OLED_PAD, OLED_X1, OLED_HY, OLED_PAD + OLED_GLASS));
            for (var i = 0; i < 3; i += 1)
            {
                refs = append(refs, boxXYZ(context, id + ("refSw" ~ i), SW_X - 2.0, SW_Y[i] - 1.5, 0, SW_X + 2.0, SW_Y[i] + 1.5, SW_HEIGHT));
                refs = append(refs, boxXYZ(context, id + ("refCap" ~ i), BANK_X - 1.25, BANK_Y[i] - 1.6, 0, BANK_X + 1.25, BANK_Y[i] + 1.6, 2.5));
            }
            refs = append(refs, boxXYZ(context, id + "refUsb", USB_X0, -USB_HY, 0, USB_X1, USB_HY, usbH));
            refs = append(refs, boxXYZ(context, id + "refJack", JACK_X0, -JACK_HY, 0, JACK_FACE_X, JACK_HY, jackH));
            refs = append(refs, boxXYZ(context, id + "refNose", JACK_FACE_X, -NOSE_HY, 0, NOSE_TIP_X, NOSE_HY, jackH));
            opBoolean(context, id + "refJoin", { "tools" : qUnion(refs), "operationType" : BooleanOperationType.UNION });
            setProperty(context, { "entities" : pcb, "propertyType" : PropertyType.NAME, "value" : "REF PCB with parts (not for printing)" });
            setProperty(context, { "entities" : pcb, "propertyType" : PropertyType.APPEARANCE, "value" : color(0.10, 0.55, 0.25, 0.5) });
            describe(context, "ref", pcb);
            collisionSummary(context, "tray vs REF", tray, pcb);
            collisionSummary(context, "lid vs REF", lid, pcb);
            collisionSummary(context, "keypad vs REF", keypad, pcb);
        }
        println("solid bodies in the context: " ~ cnt(context, qBodyType(qEverything(EntityType.BODY), BodyType.SOLID)) ~ " (expected 4: tray, lid, keypad, reference)");
    }, {
            "clearance" : 0.2 * millimeter,
            "wallSide" : 2.0 * millimeter,
            "wallEnd" : 1.8 * millimeter,
            "plate" : 1.2 * millimeter,
            "lidThickness" : 2.0 * millimeter,
            "frontDepth" : 3.8 * millimeter,
            "backDepth" : 2.0 * millimeter,
            "windowMargin" : 0.6 * millimeter,
            "bezelGap" : 0.3 * millimeter,
            "jackHeight" : 5.0 * millimeter,
            "usbHeight" : 3.0 * millimeter,
            "btnClear" : 0.15 * millimeter,
            "keypadGap" : 0.1 * millimeter,
            "armThickness" : 0.6 * millimeter,
            "keypadFit" : 0.1 * millimeter,
            "keypadBump" : 0.45 * millimeter,
            "ribGap" : 0.05 * millimeter,
            "lidFit" : 0.06 * millimeter,
            "lipThickness" : 0.9 * millimeter,
            "hookProtrusion" : 0.6 * millimeter,
            "hookPreload" : 0.12 * millimeter,
            "hookLeadAngle" : 40 * degree,
            "hookHoldAngle" : 52 * degree,
            "tongueScale" : 1.0,
            "pryTab" : true,
            "showReference" : true
        });
