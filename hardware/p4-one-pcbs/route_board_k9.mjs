// KiCad 9.0.8 compatible wrapper around pcb-design-workflow's A* grid router (route_net.mjs + apply_calls.mjs).
// Refills zones via refill_zones.py (pcbnew.ZONE_FILLER), reads unconnected_items from kicad-cli 9.0.8 DRC JSON,
// and routes each open connection one-by-one (skipping /GND which is handled by pours + gnd_graph.mjs).
// Usage: node route_board_k9.mjs --project <proj_dir> [--max 80] [--skip-gnd]
import { execFileSync } from "node:child_process";
import { existsSync, mkdirSync, readFileSync, rmSync } from "node:fs";
import { dirname, join, resolve } from "node:path";
import { fileURLToPath } from "node:url";

const HERE = dirname(fileURLToPath(import.meta.url));
const SCRIPTS = "/home/narioinc/.gemini/config/skills/pcb-design-workflow/scripts";
const KPY = "/home/narioinc/Documents/tools/kicad-tools/KiCAD-MCP-Server/.venv/bin/python";
const REFILL = join(HERE, "refill_zones.py");

const argv = process.argv.slice(2);
const opt = (n, d) => (argv.includes(n) ? argv[argv.indexOf(n) + 1] : d);
const projDir = resolve(opt("--project", process.cwd()));
const maxIters = Number(opt("--max", 80));
const skipGnd = !argv.includes("--include-gnd");

// Find .kicad_pcb inside projDir
const fs = await import("node:fs");
const pcbFile = fs.readdirSync(projDir).find((f) => f.endsWith(".kicad_pcb"));
if (!pcbFile) throw new Error(`No .kicad_pcb in ${projDir}`);
const pcbPath = join(projDir, pcbFile);
const buildDir = join(projDir, "build");
mkdirSync(join(buildDir, "calls"), { recursive: true });
const drcJson = join(buildDir, "drc.json");

// Read board frame (top-left of Edge.Cuts) via pcbnew
function getBoardFrame() {
  const out = execFileSync(KPY, ["-c", `
import warnings, pcbnew, json
warnings.filterwarnings("ignore")
b = pcbnew.LoadBoard(${JSON.stringify(pcbPath)})
bb = b.GetBoardEdgesBoundingBox()
print(json.dumps({"ox": pcbnew.ToMM(bb.GetLeft()), "oy": pcbnew.ToMM(bb.GetTop())}))
`], { encoding: "utf8" }).trim();
  return JSON.parse(out.split("\n").pop());
}

function refillAndDrc() {
  execFileSync(KPY, [REFILL, pcbPath], { stdio: "pipe" });
  try {
    execFileSync("kicad-cli", ["pcb", "drc", "--format", "json", "--severity-all", "--units", "mm", "-o", drcJson, pcbPath], { stdio: "pipe" });
  } catch {
    // kicad-cli exits non-zero when violations exist; JSON is still written
  }
  return JSON.parse(readFileSync(drcJson, "utf8"));
}

function loadPads() {
  execFileSync("node", [join(SCRIPTS, "pads.mjs"), "--project", projDir, "--offline"], { stdio: "pipe" });
  const raw = JSON.parse(readFileSync(join(buildDir, "pads.json"), "utf8"));
  return Array.isArray(raw) ? raw : raw.pads;
}

const frame = getBoardFrame();
const pads = loadPads();

function nearestPad(bx, by) {
  let best = null, bd = 1e9;
  for (const p of pads) {
    const d = Math.hypot(p.x - bx, p.y - by);
    if (d < bd) { bd = d; best = p; }
  }
  return best;
}

function padLayer(p) {
  if (!p) return "F.Cu";
  const ls = p.layers || [];
  if (ls.includes("F.Cu") && ls.includes("B.Cu")) return "F.Cu";
  if (ls.includes("B.Cu")) return "B.Cu";
  return "F.Cu";
}

const failed = new Set();
let routed = 0;

for (let iter = 0; iter < maxIters; iter++) {
  const rep = refillAndDrc();
  const opens = (rep.unconnected_items || []).filter((u) => {
    const net = (u.items?.[0]?.description || "").match(/\[([^\]]+)\]/)?.[1] || "";
    if (skipGnd && (net === "/GND" || net === "GND")) return false;
    return true;
  });
  if (opens.length === 0) {
    console.log(`All non-GND connections routed (${routed} routed, 0 remaining).`);
    break;
  }

  // Pick shortest remaining open connection not yet failed
  let chosen = null;
  for (const u of opens) {
    if (!u.items || u.items.length < 2) continue;
    const p1 = u.items[0].pos, p2 = u.items[1].pos;
    const bx1 = +(p1.x - frame.ox).toFixed(3), by1 = +(p1.y - frame.oy).toFixed(3);
    const bx2 = +(p2.x - frame.ox).toFixed(3), by2 = +(p2.y - frame.oy).toFixed(3);
    const netMatch = (u.items[0].description || "").match(/\[([^\]]+)\]/);
    const pad1 = nearestPad(bx1, by1);
    const pad2 = nearestPad(bx2, by2);
    const net = netMatch ? netMatch[1] : (pad1?.net || "");
    if (!net || (skipGnd && (net === "/GND" || net === "GND"))) continue;
    const key = `${net}|${bx1},${by1}|${bx2},${by2}`;
    if (failed.has(key)) continue;
    const dist = Math.hypot(bx2 - bx1, by2 - by1);
    if (!chosen || dist < chosen.dist) {
      chosen = { net, bx1, by1, l1: padLayer(pad1), bx2, by2, l2: padLayer(pad2), key, dist };
    }
  }
  if (!chosen) {
    console.log(`Stopped with ${opens.length} unrouted items remaining (all tried).`);
    break;
  }

  const callFile = join(buildDir, "calls", "75_manual.json");
  if (existsSync(callFile)) rmSync(callFile);
  try {
    const out = execFileSync("node", [
      join(SCRIPTS, "route_net.mjs"),
      "--project", projDir,
      chosen.net,
      String(chosen.bx1), String(chosen.by1), chosen.l1,
      String(chosen.bx2), String(chosen.by2), chosen.l2,
      "--fresh",
    ], { encoding: "utf8", stdio: ["pipe", "pipe", "pipe"] });
    if (!existsSync(callFile)) {
      console.log(`  NO PATH: ${chosen.net} (${chosen.bx1},${chosen.by1}) -> (${chosen.bx2},${chosen.by2})`);
      failed.add(chosen.key);
      continue;
    }
    execFileSync("node", [join(SCRIPTS, "apply_calls.mjs"), "--project", projDir, callFile], { stdio: "pipe" });
    routed++;
    const line = out.trim().split("\n").pop();
    console.log(`  [${routed}] ${chosen.net}: ${line}`);
  } catch (e) {
    console.log(`  FAILED: ${chosen.net} (${chosen.bx1},${chosen.by1}) -> (${chosen.bx2},${chosen.by2}): ${(e.stderr || e.message || "").toString().split("\n")[0]}`);
    failed.add(chosen.key);
  }
}
