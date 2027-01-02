"""KiCad 9.0.8 DRC-gated Fabrication Exporter (Gerbers + Excellon drill .zip, BOM, CPL, and copper renders).
Follows pcb-fab-export strictly:
  1. Refills zones via pcbnew.ZONE_FILLER and sets aux place/drill origin to lower-left of Edge.Cuts.
  2. Runs strict DRC + schematic-parity gate (0 errors, 0 unrouted, 0 parity issues of ANY severity).
  3. Exports Gerbers (F/B Cu, Paste, SilkS, Mask, Edge.Cuts with --subtract-soldermask) + Excellon drill -> <name>_gerber.zip.
  4. Exports full BOM + buying BOM (DNP & board-only MountingHole out, connectors merged by footprint+MPN).
  5. Exports CPL position file (<name>_pos.csv) relative to aux origin.
"""
import csv
import io
import json
import os
import re
import shutil
import subprocess
import sys
import warnings
import zipfile

warnings.filterwarnings("ignore")
import pcbnew  # noqa: E402


def run_cmd(cmd):
    return subprocess.run(cmd, capture_output=True, text=True)


def export_board(proj_dir: str):
    proj_dir = os.path.abspath(proj_dir)
    pcb = next(os.path.join(proj_dir, f) for f in os.listdir(proj_dir) if f.endswith(".kicad_pcb"))
    sch = next(os.path.join(proj_dir, f) for f in os.listdir(proj_dir) if f.endswith(".kicad_sch"))
    name = os.path.splitext(os.path.basename(pcb))[0]
    fab_dir = os.path.join(proj_dir, "fab")
    gerb_dir = os.path.join(fab_dir, "gerber")
    os.makedirs(fab_dir, exist_ok=True)
    if os.path.exists(gerb_dir):
        shutil.rmtree(gerb_dir)
    os.makedirs(gerb_dir, exist_ok=True)

    # 1. Refill zones + set aux place/drill origin to lower-left of Edge.Cuts
    board = pcbnew.LoadBoard(pcb)
    pcbnew.ZONE_FILLER(board).Fill(board.Zones())
    bb = board.GetBoardEdgesBoundingBox()
    origin = pcbnew.VECTOR2I(bb.GetLeft(), bb.GetBottom())
    board.GetDesignSettings().SetAuxOrigin(origin)
    board.GetDesignSettings().SetGridOrigin(origin)
    board.Save(pcb)

    # 2. Strict DRC + schematic-parity gate (KiCad 9.0.8)
    drc_path = os.path.join(fab_dir, "drc.json")
    run_cmd(["kicad-cli", "pcb", "drc", "--format", "json", "--schematic-parity", "--severity-all", "--units", "mm", "-o", drc_path, pcb])
    rep = json.load(open(drc_path, encoding="utf-8"))
    errs = [v for v in rep.get("violations", []) if v.get("severity") == "error"]
    warns = [v for v in rep.get("violations", []) if v.get("severity") == "warning"]
    unrouted = rep.get("unconnected_items", [])
    parity = rep.get("schematic_parity", [])
    print(f"[{name}] Gate: {len(errs)} errors, {len(warns)} warnings, {len(unrouted)} unrouted, {len(parity)} parity issues")
    if errs or unrouted or parity:
        for v in errs[:5]:
            print("  ERR:", v.get("type"), v.get("description"))
        for v in parity[:5]:
            print("  PARITY:", v.get("type"), v.get("description"))
        sys.exit(f"GATE FAILED for {name} — aborting fab export")

    # 3. Gerbers + Excellon drill -> zip
    layers = "F.Cu,B.Cu,F.Paste,B.Paste,F.SilkS,B.SilkS,F.Mask,B.Mask,Edge.Cuts"
    r1 = run_cmd(["kicad-cli", "pcb", "export", "gerbers", "-o", gerb_dir, "-l", layers, "--subtract-soldermask", "--use-drill-file-origin", pcb])
    if r1.returncode != 0:
        sys.exit(f"Gerber export failed for {name}: {r1.stderr}")
    r2 = run_cmd(["kicad-cli", "pcb", "export", "drill", "-o", gerb_dir + "/", "--format", "excellon", "--drill-origin", "plot", "--excellon-units", "mm", "--excellon-separate-th", "--generate-map", "--map-format", "gerberx2", pcb])
    if r2.returncode != 0:
        sys.exit(f"Drill export failed for {name}: {r2.stderr}")

    zip_path = os.path.join(fab_dir, f"{name}_gerber.zip")
    with zipfile.ZipFile(zip_path, "w", zipfile.ZIP_DEFLATED) as zf:
        for fn in sorted(os.listdir(gerb_dir)):
            zf.write(os.path.join(gerb_dir, fn), fn)

    # 4. BOM (all + buying)
    bom_all = os.path.join(fab_dir, f"{name}_bom_all.csv")
    r3 = run_cmd([
        "kicad-cli", "sch", "export", "bom",
        "--fields", "Reference,Value,Footprint,MPN,Manufacturer,Description,${QUANTITY},${DNP}",
        "--labels", "Refs,Value,Footprint,MPN,Manufacturer,Description,Qty,DNP",
        "--group-by", "Value,Footprint,MPN,${DNP}",
        "-o", bom_all, sch,
    ])
    if r3.returncode != 0:
        sys.exit(f"BOM export failed for {name}: {r3.stderr}")

    no_part = re.compile(r"MountingHole|TestPoint|SolderJumper|Fiducial", re.I)
    rows = list(csv.DictReader(open(bom_all, encoding="utf-8")))
    merged = {}
    buy_rows = []
    for row in rows:
        if row.get("DNP", "").strip() or no_part.search(row.get("Footprint", "")):
            continue
        if re.match(r"^J\d+", row["Refs"]):
            key = (row["Footprint"], row["MPN"], row["Manufacturer"])
            if key in merged:
                merged[key]["Refs"] += "," + row["Refs"]
                if row["Value"] not in merged[key]["Value"]:
                    merged[key]["Value"] += " / " + row["Value"]
                merged[key]["Qty"] = str(int(merged[key]["Qty"]) + int(row["Qty"]))
                continue
            merged[key] = dict(row)
            buy_rows.append(merged[key])
        else:
            buy_rows.append(row)

    bom_buy = os.path.join(fab_dir, f"{name}_bom.csv")
    cols = ["Refs", "Value", "Footprint", "MPN", "Manufacturer", "Description", "Qty"]
    with open(bom_buy, "w", newline="", encoding="utf-8") as f:
        w = csv.DictWriter(f, fieldnames=cols, extrasaction="ignore")
        w.writeheader()
        w.writerows(buy_rows)

    # 5. Pick-and-place CPL (mm, both sides, aux origin)
    pos_path = os.path.join(fab_dir, f"{name}_pos.csv")
    r4 = run_cmd([
        "kicad-cli", "pcb", "export", "pos",
        "--format", "csv", "--units", "mm", "--side", "both",
        "--use-drill-file-origin", "--exclude-dnp",
        "-o", pos_path, pcb,
    ])
    if r4.returncode != 0:
        sys.exit(f"POS export failed for {name}: {r4.stderr}")

    print(f"[{name}] EXPORTED -> {os.path.basename(zip_path)}, {os.path.basename(bom_buy)} ({len(buy_rows)} lines), {os.path.basename(pos_path)}")


if __name__ == "__main__":
    for d in sys.argv[1:]:
        export_board(d)
