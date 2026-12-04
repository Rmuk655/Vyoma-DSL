// Builds the Vyoma final deck as .pptx for import into Google Slides.
// Content mirrors docs/final-presentation/main.tex.
const pptxgen = require("pptxgenjs");
const pres = new pptxgen();
pres.layout = "LAYOUT_WIDE"; // 13.33 x 7.5 in
pres.title = "Vyoma: final presentation";
pres.theme = { headFontFace: "Arial", bodyFontFace: "Arial" };

const BLUE = "1F3A5F", ORANGE = "C8641E", INK = "222222", MUTED = "5F6B7A",
      CODEBG = "EEF2F7", RED = "B3261E", GREEN = "2E7D32", LIGHT = "DCE6F1", WHITE = "FFFFFF";
const MONO = "Courier New";
const W = 13.333, M = 0.6;

pres.defineSlideMaster({
  title: "CONTENT",
  background: { color: WHITE },
  objects: [
    { text: { text: "Vyoma  |  CS3423 Compilers II", options: { x: M, y: 7.05, w: 6, h: 0.3, fontSize: 10, color: MUTED, fontFace: "Arial" } } },
  ],
  slideNumber: { x: W - 1.1, y: 7.05, w: 0.5, h: 0.3, fontSize: 10, color: MUTED, fontFace: "Arial" },
});

let n = 0;
function content(title) {
  const s = pres.addSlide({ masterName: "CONTENT" });
  s.addText(title, { x: M, y: 0.35, w: W - 2 * M, h: 0.75, fontSize: 30, bold: true, color: BLUE, isTextBox: true, margin: 0, valign: "middle" });
  return s;
}
function text(s, t, x, y, w, h, o = {}) {
  s.addText(t, Object.assign({ x, y, w, h, fontSize: 15, color: INK, valign: "top", isTextBox: true, margin: 0, paraSpaceAfter: 4 }, o));
}
function bullets(s, items, x, y, w, h, size = 15) {
  const runs = items.map((it, i) => {
    const arr = Array.isArray(it) ? it : [{ text: it }];
    return arr.map((r, j) => ({ text: r.text, options: Object.assign({ bullet: j === 0 ? { indent: 15 } : undefined, breakLine: j === arr.length - 1 && i < items.length - 1, fontFace: r.mono ? MONO : undefined, bold: r.bold }, r.o || {}) }));
  }).flat();
  s.addText(runs, { x, y, w, h, fontSize: size, color: INK, valign: "top", isTextBox: true, margin: 0, paraSpaceAfter: 8 });
}
function head(s, t, x, y, w, color = BLUE) {
  s.addText(t, { x, y, w, h: 0.4, fontSize: 18, bold: true, color, isTextBox: true, margin: 0 });
}
function code(s, t, x, y, w, h, size = 12) {
  s.addShape(pres.shapes.ROUNDED_RECTANGLE, { x, y, w, h, fill: { color: CODEBG }, line: { color: CODEBG }, rectRadius: 0.08 });
  s.addText(t, { x: x + 0.15, y: y + 0.1, w: w - 0.3, h: h - 0.2, fontFace: MONO, fontSize: size, color: INK, valign: "top", isTextBox: true, margin: 0 });
}
function err(s, t, x, y, w) {
  s.addText(t, { x, y, w, h: 0.5, fontFace: MONO, fontSize: 12, color: RED, isTextBox: true, margin: 0, valign: "top" });
}
function table(s, rows, x, y, w, colW, size = 13, o = {}) {
  const data = rows.map((r, i) => r.map(c => {
    const cell = typeof c === "object" ? c : { text: String(c) };
    cell.options = Object.assign({ fontSize: size, color: INK, fontFace: "Arial", valign: "middle", margin: [2, 6, 2, 6] },
      i === 0 ? { bold: true, color: WHITE, fill: { color: BLUE } } : (i % 2 === 0 ? { fill: { color: "F5F7FA" } } : {}), cell.options || {});
    return cell;
  }));
  s.addTable(data, Object.assign({ x, y, w, colW, border: { type: "solid", pt: 0.5, color: "C9D3DF" } }, o));
}
const mono = t => ({ text: t, options: { fontFace: MONO } });

// 1 Title
{
  const s = pres.addSlide();
  s.background = { color: BLUE };
  s.addText("Vyoma", { x: M, y: 1.5, w: 12, h: 1.2, fontSize: 60, bold: true, color: WHITE, isTextBox: true, margin: 0 });
  s.addText("A typed DSL and MLIR compiler for satellite access analysis", { x: M, y: 2.75, w: 12, h: 0.7, fontSize: 26, color: LIGHT, isTextBox: true, margin: 0 });
  s.addText("CS3423 Compilers II, final presentation", { x: M, y: 3.5, w: 12, h: 0.5, fontSize: 18, color: LIGHT, isTextBox: true, margin: 0 });
  s.addText("Praneeth Kodavati, Maka Nehith, Jeshwanth Krishna, Krishnan R, Mahidhar, Budde Dhathvi Charan, Nikunj Pokharel",
    { x: M, y: 4.9, w: 12, h: 0.8, fontSize: 16, color: WHITE, isTextBox: true, margin: 0 });
  s.addText("IIT Hyderabad  |  November 2026  |  github.com/Rmuk655/Vyoma-DSL", { x: M, y: 5.8, w: 12, h: 0.4, fontSize: 14, color: LIGHT, isTextBox: true, margin: 0 });
}

// 2 Team and roles
{
  const s = content("Team and roles");
  table(s, [["Role", "Members", "Responsible for"],
    ["Language guru", "Praneeth Kodavati, Maka Nehith", "Language definition and change log"],
    ["System architect", "Maka Nehith, Jeshwanth Krishna", "Compiler architecture, modules, interfaces"],
    ["Project manager", "Krishnan R", "Schedule, coordination, deliverables"],
    ["System integrator", "Mahidhar, Budde Dhathvi Charan", "Build system, toolchain, integration"],
    ["Tester", "Nikunj Pokharel", "Test plan and test suites"]],
    M, 1.5, 12.1, [2.6, 4.3, 5.2], 16, { rowH: 0.6 });
}

// 3 Problem
{
  const s = content("The problem");
  text(s, [{ text: "A ground-access study asks: " }, { text: "when can station g see satellite s?", options: { italic: true } }], M, 1.4, 6.6, 0.9, { fontSize: 17 });
  bullets(s, [
    "Every quantity is a double: km and m, deg and rad look the same to the compiler.",
    "Inertial (ECI) and Earth-fixed (ECEF) positions are both double[3]. Mixing them gives a wrong answer, not an error.",
    "The loop is satellites × stations × time steps. A general-purpose compiler does not know that the orbit does not depend on the station.",
  ], M, 2.45, 6.6, 3.9, 17);
  s.addShape(pres.shapes.ROUNDED_RECTANGLE, { x: 7.7, y: 1.4, w: 5.0, h: 4.6, fill: { color: LIGHT }, line: { color: LIGHT }, rectRadius: 0.1 });
  head(s, "Vyoma's answer", 8.0, 1.65, 4.4);
  s.addText([
    { text: "Units and frames are part of the type system, checked before any code runs.", options: { bullet: { type: "number" }, breakLine: true } },
    { text: "The study is one sweep with a when filter.", options: { bullet: { type: "number" }, breakLine: true } },
    { text: "Domain passes on a custom MLIR dialect optimize the sweep.", options: { bullet: { type: "number" } } },
  ], { x: 8.0, y: 2.2, w: 4.4, h: 3.6, fontSize: 17, color: INK, valign: "top", isTextBox: true, margin: 0, paraSpaceAfter: 10 });
}

// 4 Program
{
  const s = content("A complete Vyoma program");
  code(s, `Orbit orb = Keplerian(a: 7000.0km, e: 0.001, i: 98.2deg,
                      raan: 0.0deg, argp: 0.0deg, nu: 0.0deg);
Satellite sat1 = Satellite { orbit: orb };
GroundStation shar = GroundStation { latitude: 13.72deg,
    longitude: 80.23deg, altitude: 1.0m, min_elevation: 10.0deg };
Constellation fleet = [sat1];
GroundNetwork network = [shar];
TimeGrid window = Epoch("2026-10-01T00:00:00Z")
                  to Epoch("2026-10-02T00:00:00Z") step 60s;
sweep (s in fleet, g in network) over (t in window) {
  SpatialVector<Frame::ECEF> p =
      s.position(t).in_frame(Frame::ECEF, t);
  Angle el = p.elevation(g, t);
  when (el >= g.min_elevation) {
    print(t);
    print(p.distance(g.position()));
  }
}`, M, 1.35, 7.9, 5.45, 12.5);
  const x = 8.85, w = 3.9;
  head(s, "Unit literals", x, 1.4, w);
  text(s, "7000.0km, 98.2deg, 60s have types Distance, Angle, Duration.", x, 1.85, w, 0.9);
  head(s, "Frame-tagged vectors", x, 2.9, w);
  text(s, "SpatialVector<Frame::ECEF> cannot be mixed with an ECI vector.", x, 3.35, w, 0.9);
  head(s, "sweep and when", x, 4.4, w);
  text(s, "One loop nest over assets and time. Assets are read-only inside it.", x, 4.85, w, 0.9);
  text(s, "examples/01_ground_access.vy (whitepaper §3.1)", x, 6.3, w, 0.4, { fontSize: 11, color: MUTED });
}

// 5 Errors
{
  const s = content("Errors caught before the program runs");
  text(s, "Output of vyoma --check, verbatim. None of these needs a run of the program.", M, 1.2, 12, 0.4, { fontSize: 15, color: MUTED });
  const L = M, R = 6.85, cw = 5.9;
  head(s, "Unit mismatch", L, 1.75, cw);
  code(s, "Distance d = 500.0km;\nDuration t = 60s;\nDistance bad = d + t;", L, 2.15, cw, 0.95);
  err(s, "3:18: error: cannot apply operator to mismatched units 'Distance' and 'Duration'", L, 3.15, cw);
  head(s, "Frame mismatch", L, 4.0, cw);
  code(s, "SpatialVector<Frame::ECI> p = sat1.position(t0);\nDistance r = p.distance(g.position());  // ECEF", L, 4.4, cw, 0.75, 11.5);
  err(s, "6:14: error: frame mismatch in distance(): ECI vs ECEF", L, 5.25, cw);
  head(s, "Asset written inside a sweep", R, 1.75, cw);
  code(s, "sweep (s in fleet, g in network) over (t in w) {\n  g.min_elevation = 5.0deg;\n}", R, 2.15, cw, 0.95, 11.5);
  err(s, "8:3: error: cannot assign to read-only variable 'g'", R, 3.15, cw);
  head(s, "Unknown unit suffix", R, 4.0, cw);
  code(s, "Distance d = 5.0furlongs;", R, 4.4, cw, 0.5);
  err(s, "1:14: unknown unit 'furlongs'", R, 5.0, cw);
  text(s, "The read-only rule is also what makes the sweep safe to run in parallel.", R, 5.75, cw, 0.6, { fontSize: 14, color: MUTED });
}

// 6 Pipeline
{
  const s = content("Compiler pipeline");
  const stages = [["flex lexer", "unit literals", 0], ["bison parser", "AST", 0], ["semantic checker", "", 0], ["AST optimizer", "", 0],
    ["mlirgen", "vyoma dialect", 1], ["domain passes", "", 1], ["lowering", "affine/scf/arith", 1], ["LLVM IR", "+ runtime", 1]];
  const bw = 1.33, gap = 0.2, y = 1.7, bh = 1.15;
  stages.forEach(([a, b, k], i) => {
    const x = M + i * (bw + gap);
    s.addShape(pres.shapes.ROUNDED_RECTANGLE, { x, y, w: bw, h: bh, fill: { color: k ? "FBE9DC" : LIGHT }, line: { color: k ? ORANGE : BLUE, width: 1.25 }, rectRadius: 0.08 });
    s.addText([{ text: a, options: { bold: true, fontSize: 13, breakLine: !!b } }].concat(b ? [{ text: b, options: { fontSize: 10, color: MUTED } }] : []),
      { x: x + 0.05, y, w: bw - 0.1, h: bh, align: "center", valign: "middle", color: INK, isTextBox: true, margin: 0 });
    if (i < stages.length - 1) s.addShape(pres.shapes.LINE, { x: x + bw, y: y + bh / 2, w: gap, h: 0, line: { color: MUTED, width: 1.5, endArrowType: "triangle" } });
  });
  text(s, "front end (C++, flex, bison)", M, 3.0, 5.9, 0.4, { fontSize: 13, color: BLUE, align: "center" });
  text(s, "back end (MLIR / LLVM 21)", M + 4 * (bw + gap), 3.0, 5.9, 0.4, { fontSize: 13, color: ORANGE, align: "center" });
  head(s, "Front end", M, 3.75, 5.8);
  text(s, "One flex rule for number + suffix; bison C skeleton building an AST with error recovery; type, unit, frame and sweep checks; then folding and dead-code removal on the AST.", M, 4.2, 5.8, 1.6);
  head(s, "Back end", 6.9, 3.75, 5.8, ORANGE);
  text(s, "vyoma dialect ops, domain passes, lowering to LLVM IR; clang links runtime/vyoma_rt.c into a native binary.", 6.9, 4.2, 5.8, 1.6);
  text(s, [{ text: "Tools: " , options: { bold: true } }, { text: "vyoma (--check, --dump-ast, --emit-mlir, --emit-opt-mlir, --emit-llvm, -O0/-O1/-O2, --parallel, -o) and vyoma-opt (runs single passes in tests)." }],
    M, 5.9, 12.1, 0.8, { fontSize: 13, color: MUTED });
}

// 7 Front end
{
  const s = content("Front end");
  const cols = [
    ["Lexer", "lexer.l, 245 lines", ["One rule matches a number followed by letters; a table classifies the suffix: m km deg rad s min hours days.", "lexer_adapter.cpp converts the value to SI (m, rad, s) before parsing.", "An unknown suffix is an error; '-' is never folded into a literal."]],
    ["Parser", "parser.y, 491 lines", ["Bison C skeleton with %locations, builds an AST (ast.hpp).", "Type names are keywords, so Array<Double> x and a < b parse without conflicts.", "error productions recover and report several errors per run."]],
    ["Semantic checker", "sema.hpp", ["Types and unit dimensions of every expression.", "Frame tags on vectors and legal frame conversions.", "Domain object fields, named constructor arguments.", "Assets read-only inside sweep.", "33 negative tests check the exact message and position."]],
  ];
  cols.forEach(([h, sub, items], i) => {
    const x = M + i * 4.1, w = 3.8;
    s.addShape(pres.shapes.ROUNDED_RECTANGLE, { x, y: 1.35, w, h: 4.25, fill: { color: "F5F7FA" }, line: { color: "F5F7FA" }, rectRadius: 0.08 });
    head(s, h, x + 0.2, 1.5, w - 0.4);
    text(s, sub, x + 0.2, 1.9, w - 0.4, 0.3, { fontSize: 11, color: MUTED, fontFace: MONO });
    bullets(s, items, x + 0.2, 2.3, w - 0.4, 3.2, 14);
  });
  text(s, [{ text: "AST optimizer: ", options: { bold: true } }, { text: "constant folding (units included, Epoch(\"...\") to seconds), propagation of never-mutated variables, algebraic simplification, dead-code removal, and purity and dependency flags that the MLIR passes reuse." }],
    M, 5.85, 12.1, 1.0, { fontSize: 14 });
}

// 8 Dialect
{
  const s = content("The vyoma dialect and lowering");
  text(s, "mlirgen turns the checked AST into 30 vyoma ops (src/dialect/Vyoma.td). Domain ops are Pure, so MLIR's own CSE and loop-invariant code motion can move them.", M, 1.35, 6.0, 1.1);
  table(s, [["Group", "Ops"], ["Loop", "sweep, yield, timegrid"], ["Orbit", "sat_position, orbit_prep, orbit_eval"], ["Frames", "frame_matrix, rotate"],
    ["Geometry", "station_position, elevation, sin_elevation, has_los, distance"], ["Tables", "tabulate, lookup"], ["General", "call, construct, get_field, print, ..."]],
    M, 2.6, 6.0, [1.3, 4.7], 13);
  head(s, "Lowering", 7.2, 1.35, 5.5);
  s.addText([
    { text: "vyoma.sweep to an scf.for nest (SweepToLoops)", options: { bullet: { type: "number" }, breakLine: true } },
    { text: "domain ops to arith, math, memref, scf (VyomaToStd)", options: { bullet: { type: "number" }, breakLine: true } },
    { text: "standard dialects to the llvm dialect, then LLVM IR", options: { bullet: { type: "number" }, breakLine: true } },
    { text: "clang -O2 links runtime/vyoma_rt.c (epochs, TLE and station files, printing)", options: { bullet: { type: "number" } } },
  ], { x: 7.2, y: 1.85, w: 5.5, h: 3.2, fontSize: 15, color: INK, valign: "top", isTextBox: true, margin: 0, paraSpaceAfter: 8 });
  text(s, "Kepler's equation is solved inside the generated code; the runtime only handles input, output and parsing.", 7.2, 5.3, 5.5, 0.9, { color: MUTED });
}

// 9 Domain passes
{
  const s = content("Domain passes");
  table(s, [["", "Pass", "Level", "What it does"],
    ["O1", "sweep schedule", "-O1", "Places each pure op at the shallowest loop level that binds its operands"],
    ["O2", "per-axis tabulation", "-O1", "Station positions and R(t) computed once per element into a table before the loop nest"],
    ["O3", "orbit split", "-O1", "sat_position becomes orbit_prep (per satellite) + orbit_eval (per step)"],
    ["O4", "strength reduction", "-O1", "elevation ≥ mask becomes a dot-product test against sin²(mask): no asin, no sqrt"],
    ["O5", "Kepler specialization", "-O1", "Circular closed form, or Newton with a fixed 8 iterations, by eccentricity class"],
    ["O6", "mem2reg-lite", "-O2", "Forwards stores to loads of local slots"],
    ["O7", "when hoisting", "-O1", "Folds constant guards; unswitches invariant guards out of loops"],
    ["O8", "parallel marking", "--parallel", "Marks sweeps with only reductions and no print as parallel-safe"],
    ["", "step skipping", "-O2", "Bounds how fast elevation can change; jumps over steps that cannot reach the mask"],
    ["", "visibility pruning", "-O2", "Removes satellite-station pairs that can never see each other"]],
    M, 1.3, 12.1, [0.6, 2.4, 1.2, 7.9], 12.5, { rowH: 0.42 });
  text(s, "-O2 also runs MLIR's canonicalize, CSE and LICM. Before MLIR, AST passes fold and propagate constants, remove dead code, and compute the purity, dependency and reduction facts used by O1, O2 and O8.",
    M, 6.15, 12.1, 0.8, { fontSize: 13, color: MUTED });
}

// 10 Before/after
{
  const s = content("One pass, before and after");
  text(s, "Sweep body of examples/01_ground_access.vy, types removed. Left: --emit-mlir. Right: -O2 --emit-opt-mlir.", M, 1.2, 12, 0.4, { fontSize: 14, color: MUTED });
  code(s, `vyoma.sweep(fleet, network, window) {
^bb0(%s, %g, %t):
  %p   = vyoma.sat_position(%s, %t)
  %R   = vyoma.frame_matrix(%t)
  %pe  = vyoma.rotate(%R, %p)
  %gs  = vyoma.station_position(%g)
  %el  = vyoma.elevation(%pe, %g)
  %min = vyoma.get_field(%g) min_elevation
  %v   = arith.cmpf oge, %el, %min
  scf.if %v { ... print ... }
}`, M, 1.75, 5.6, 3.9, 12);
  code(s, `%GS = vyoma.tabulate(network) { station_position }
%RT = vyoma.tabulate(window)  { frame_matrix }
vyoma.sweep(...) {schedule_order = [0,1,2]} {
^bb0(%s, %g, %t):
  %op = vyoma.orbit_prep(%s)       // level 0
  %gs = vyoma.lookup(%GS, %g)
  %pe = vyoma.orbit_eval(%op, %t)  // fixed 8 iters
  %R  = vyoma.lookup(%RT, %t)
  %pr = vyoma.rotate(%R, %pe)
  %el = vyoma.elevation(%pr, %g) {skip_metric}
  scf.if ... {skip_guard}
} {skip_rate = 0.0131, skip_min_el = 0.1745}`, 6.4, 1.75, 6.33, 3.9, 12);
  text(s, "Every iteration solves Kepler's equation and builds R(t), once per station.", M, 5.85, 5.6, 0.9, { fontSize: 14 });
  text(s, "Orbit split (O3), per-axis tabulation (O2), Kepler specialization (O5), and step skipping: steps where the satellite cannot reach the mask are jumped over.", 6.4, 5.85, 6.33, 0.9, { fontSize: 14 });
}

// 11 Performance
{
  const s = content("Performance");
  s.addChart(pres.charts.BAR, [{ name: "median ms", labels: ["driver -O0", "V0", "V1", "V2", "V3", "V3 + skip", "driver -O2"], values: [150.7, 151.4, 149.8, 143.2, 139.2, 42.9, 37.1] }], {
    x: M, y: 1.3, w: 7.0, h: 5.3, barDir: "bar", chartColors: [BLUE], showValue: true, dataLabelPosition: "outEnd", dataLabelFontSize: 12, dataLabelColor: INK,
    showTitle: true, title: "Median wall time (ms), lower is better", titleFontSize: 14, titleColor: INK,
    catAxisLabelFontSize: 12, valAxisLabelFontSize: 11, catAxisLabelColor: INK, valAxisLabelColor: MUTED, valAxisMaxVal: 180, valAxisMinVal: 0,
    valGridLine: { color: "E3E8EE", size: 0.5 }, catGridLine: { style: "none" }, showLegend: false, catAxisOrientation: "maxMin",
    titleFontFace: "Arial", catAxisLabelFontFace: "Arial", valAxisLabelFontFace: "Arial", dataLabelFontFace: "Arial" });
  const x = 7.9, w = 4.85;
  s.addText([{ text: "4.06×", options: { fontSize: 54, bold: true, color: ORANGE, breakLine: true } }, { text: "-O2 vs -O0 on the benchmark", options: { fontSize: 15, color: INK } }],
    { x, y: 1.3, w, h: 1.5, isTextBox: true, margin: 0, valign: "top" });
  table(s, [["Measure", "Value"], ["step skipping alone, vs V3", "3.25×"], ["elevation tests", "553k to 137k"]], x, 3.0, w, [3.2, 1.65], 13);
  text(s, "Workload: 8 satellites × 8 stations × 8641 epochs (1 day at 10 s). 2 warm-ups, 7 timed runs, shuffled; identical output (32,076 lines) in every configuration.", x, 4.35, w, 1.2, { fontSize: 13 });
  text(s, "V0 canonicalize only; V1 + orbit split, slot promotion, CSE, schedule; V2 + tabulation; V3 + strength reduction. Source: bench/results.md.", x, 5.6, w, 1.0, { fontSize: 11, color: MUTED });
}

// 12 GMAT
{
  const s = content("Vyoma compared with NASA GMAT");
  text(s, "Same scenarios in both: two-body point-mass gravity, same elements, epoch, stations and 10° mask. GMAT R2025a console, Vyoma -O2; i7-13700H, single thread; median of 5 runs (GMAT: 3).",
    M, 1.2, 12.1, 0.7, { fontSize: 13, color: MUTED });
  const sec = t => [{ text: t, options: { italic: true, bold: true, colspan: 3, fill: { color: LIGHT } } }];
  table(s, [["", "Vyoma", "GMAT"], sec("Program size (non-blank lines)"),
    ["ground access (example 01)", "16", "52"], ["100 sats × 10 stations", "23", "1915"],
    sec("End-to-end time (Vyoma includes compiling)"),
    ["ground access (example 01)", "1.50 s", "3.14 s"], ["24 × 5, 1441 steps", "1.73 s", "56.5 s"], ["100 × 10, 8641 steps", "8.13 s", "313 s"],
    sec("Agreement and deployment"),
    ["ECI position after 24 h", { text: "max 0.99 m apart", options: { colspan: 2, align: "center" } }],
    ["visible time, 100 × 10", "1,661,010 s", "1,660,993 s"], ["what the user runs", "30.8 KB binary", "701 MB install"]],
    M, 2.0, 6.6, [3.2, 1.7, 1.7], 12.5, { rowH: 0.36 });
  head(s, "Mistakes caught before the run", 7.55, 2.0, 5.2);
  const ok = t => ({ text: t, options: { color: GREEN, bold: true } }), bad = t => ({ text: t, options: { color: RED, bold: true } });
  table(s, [["Mistake", "Vyoma", "GMAT"], ["km + seconds", ok("compile"), bad("runs silently")], ["ECI used as ECEF", ok("compile"), bad("runs silently")],
    ["misspelled name", ok("compile"), ok("load")], ["wrong argument type", ok("compile"), ok("load")], ["asset changed in loop", ok("compile"), "allowed"], ["latitude 94°", bad("runs"), ok("load")]],
    7.55, 2.45, 5.2, [2.2, 1.3, 1.7], 12.5, { rowH: 0.36 });
  text(s, "GMAT integrates numerically (RK89) and root-finds window edges; Vyoma samples closed-form Kepler, so the time gap is partly less work.",
    7.55, 5.2, 5.2, 1.2, { fontSize: 13, color: MUTED });
}

// 13 Where GMAT is better
{
  const s = content("Where GMAT is the better tool");
  head(s, "GMAT does much more", M, 1.4, 5.9);
  bullets(s, ["Full force models: harmonics, drag, solar pressure, third bodies (DE405). J2 alone moves a 7000 km orbit 477 km from two-body in one day.", "Integrators with error control; exact event edges by root finding.",
    "Complete frames and time systems: precession, nutation, UT1, polar motion.", "Maneuvers, targeters, optimizers, orbit determination.",
    "GUI, MATLAB and Python APIs, flight heritage.", "Validates inputs at load time (latitude range)."], M, 1.9, 5.9, 4.6, 15);
  s.addShape(pres.shapes.ROUNDED_RECTANGLE, { x: 6.9, y: 1.35, w: 5.85, h: 2.9, fill: { color: "FBE9DC" }, line: { color: "FBE9DC" }, rectRadius: 0.08 });
  head(s, "What the comparison exposed in Vyoma", 7.1, 1.5, 5.5, ORANGE);
  bullets(s, ["No precession: ECEF positions at a 2026 epoch differ by up to 45.7 km (0.34 km at J2000).", "30-day-month calendar: 2026-10-01 lands 3.74 days early.",
    "Station coordinates are not range-checked."], 7.1, 2.0, 5.5, 2.2, 14);
  head(s, "Where Vyoma is the better fit", 6.9, 4.55, 5.85);
  text(s, "Quick access and coverage studies over many satellites and stations, where unit and frame errors should be compile errors and the output is a small native program.", 6.9, 5.0, 5.85, 1.4);
}

// 14 Testing
{
  const s = content("Testing");
  table(s, [["Suite", "Checks", "Cases"], ["Lexer", "token dumps", "20"], ["Parser (grammar)", "accept / reject", "17"], ["Parser (AST)", "AST dumps", "56"], ["AST", "tree shape", "34"],
    ["Semantic", "errors + messages", "47"], ["Optimized AST", "folding, DCE", "28"], ["Single passes", "vyoma-opt IR", "49"], ["Codegen", "MLIR goldens + runs", "79"],
    ["Optimizations O1-O8", "IR directives", "13"], ["Regression", "output equality", "16"], ["Reference model", "numeric vs Python", "4"],
    [{ text: "Total", options: { bold: true } }, "", { text: "363", options: { bold: true } }]],
    M, 1.3, 5.9, [2.4, 2.5, 1.0], 12, { rowH: 0.38 });
  text(s, "make test-all: every suite passes, 0 known gaps (20 Nov 2026).", 6.9, 1.35, 5.85, 0.5, { fontSize: 15, bold: true, color: BLUE });
  bullets(s, ["Regression tests compile one program with every pipeline (default, -O0, -O1, --no-domain-opts, --no-ast-opt) and require identical output.",
    "Optimization tests check the optimized IR itself (op present, absent, or ordered).", "The 5 example programs run at all four levels and are compared with .expected files.",
    "Positions and elevations are checked against an independent Python reference.",
    "The last xfail now passes: WhenHoisting.cpp unswitches a when guard that depends only on the station out of the time loop."], 6.9, 2.0, 5.85, 4.7, 14);
}

// 15 Whitepaper changes
{
  const s = content("Changes from the whitepaper");
  text(s, "The whitepaper (1 Oct) was a design proposal. What changed while building it:", M, 1.2, 12, 0.4, { fontSize: 15, color: MUTED });
  head(s, "Decided changes", M, 1.8, 5.9);
  bullets(s, ["No if / while / functions: only sweep and when, which keeps sweeps analyzable.", "Boolean only (no Bool); no Void, no Quaternion.",
    "s.position(t) and g.position() added where the whitepaper had '...'.", "in_frame: only ECI to ECEF and ECEF to ENU; Body frame and attitude are out of scope.",
    "Back end fixed as MLIR to LLVM (the whitepaper named none).", "LoadGroundStations reads CSV, not JSON."], M, 2.25, 5.9, 4.5, 14);
  head(s, "Promised and done", 6.9, 1.8, 5.85, GREEN);
  text(s, "Hoisting (O1-O3), step skipping, visibility pruning.", 6.9, 2.25, 5.85, 0.5, { fontSize: 14 });
  head(s, "Promised, not done", 6.9, 2.95, 5.85, RED);
  bullets(s, ["Loop tiling, struct-of-arrays layout, trajectory sharing and interpolation.", "Parallel sweeps run serially (O8 only marks them).",
    ".label on collections, .distance(groundEntity).", "Immutable collection membership (fleet[0] = s is accepted)."], 6.9, 3.4, 5.85, 2.8, 14);
  text(s, "Full list with reasons: report chapter 5, §4.", 6.9, 6.3, 5.85, 0.4, { fontSize: 12, color: MUTED });
}

// 16 Limitations
{
  const s = content("Limitations and known issues");
  text(s, "Found in our final audit (20 Nov); open, with fixes planned:", M, 1.2, 12, 0.4, { fontSize: 15, color: MUTED });
  const b = (h, t) => [{ text: h, bold: true }, { text: t }];
  bullets(s, [b("Calendar: ", "Epoch(...) treats every month as 30 days, so ECEF positions and access times for real dates are shifted (inertial positions are unaffected)."),
    b("TLE epoch ignored: ", "LoadTLE propagates every TLE from J2000."), b("Integer division by zero ", "at run time is not trapped."),
    b("Two -O2 miscompiles: ", "has_line_of_sight uses a fixed 10° mask, and strength reduction ignores a conditional reassignment of the elevation variable."),
    "A station position printed directly inside a sweep fails IR verification at -O1/-O2.",
    "No precession in ECI to ECEF; station coordinates not range-checked (found against GMAT).", "No buffer deallocation: long sweeps grow memory."],
    M, 1.75, 12.1, 3.9, 15);
  s.addShape(pres.shapes.ROUNDED_RECTANGLE, { x: M, y: 5.65, w: 12.1, h: 1.15, fill: { color: "F5F7FA" }, line: { color: "F5F7FA" }, rectRadius: 0.08 });
  text(s, [{ text: "Out of scope by design: ", options: { bold: true } }, { text: "perturbations (J2, drag), attitude and the Body frame, sensor field of view, real parallel execution. " },
    { text: "Whitepaper items not built: ", options: { bold: true } }, { text: "loop tiling, struct-of-arrays layout, trajectory sharing." }], M + 0.2, 5.78, 11.7, 0.95, { fontSize: 14 });
}

// 17 Lessons
{
  const s = content("What we learned");
  head(s, "Design", M, 1.4, 5.9);
  bullets(s, ["Making type names keywords removed the Array<Double> x vs a < b ambiguity without parser hacks.",
    "Rules in the type system pay twice: the read-only rule for sweep assets is both a safety check and the proof the optimizer needs.",
    "A small domain dialect was easier to optimize than lowered loops: the passes match orbit_eval, not 40 lines of arith."], M, 1.9, 5.9, 3.9, 15);
  head(s, "Process", 6.9, 1.4, 5.85);
  bullets(s, ["An independent numeric reference (Python) and output-equality tests across all pipelines caught most optimizer bugs.",
    "xfail tests kept promised-but-missing optimizations visible until they were built.",
    "Our final audit still found a calendar bug that the reference copied: an independent check must not share code or formulas."], 6.9, 1.9, 5.85, 3.9, 15);
  text(s, [{ text: "Next: ", options: { bold: true } }, { text: "real calendar and TLE epochs, J2 perturbation, OpenMP execution of O8-marked sweeps, buffer deallocation." }], M, 6.0, 12.1, 0.7);
}

// 18 Demo
{
  const s = pres.addSlide();
  s.background = { color: BLUE };
  s.addText("Demo", { x: M, y: 2.0, w: 12.1, h: 1.1, fontSize: 54, bold: true, color: WHITE, align: "center", isTextBox: true, margin: 0 });
  s.addText("build, run examples/01_ground_access.vy, --emit-mlir vs --emit-opt-mlir, -O0 vs -O2 timing, one compile-time unit error",
    { x: 1.2, y: 3.4, w: 10.9, h: 1.0, fontSize: 18, color: LIGHT, align: "center", isTextBox: true, margin: 0 });
  s.addText("github.com/Rmuk655/Vyoma-DSL", { x: M, y: 5.0, w: 12.1, h: 0.5, fontSize: 16, color: WHITE, align: "center", fontFace: MONO, isTextBox: true, margin: 0 });
}

pres.writeFile({ fileName: process.argv[2] || "Vyoma-final-presentation.pptx" }).then(f => console.log("wrote", f));
