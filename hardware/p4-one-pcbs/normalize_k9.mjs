// Normalizes KiCad 10 S-expression tokens written by KiCAD-MCP-Server v2.9 into strict KiCad 9.0.8 format
// so kicad-cli 9.0.8 (erc.mjs, verify_netlist.mjs, drc.mjs, export_fab.py) loads every .kicad_sch / .kicad_pcb cleanly.
import { readFileSync, writeFileSync, existsSync } from "node:fs";

for (const p of process.argv.slice(2)) {
  if (!existsSync(p)) continue;
  let s = readFileSync(p, "utf8");
  s = s
    .replace(/\(version 2026\d+\)/g, "(version 20250114)")
    .replace(/\(generator_version "10\.0"\)/g, '(generator_version "9.0")')
    .replace(/\(uuid ([0-9a-f-]+)\)/g, '(uuid "$1")')
    .replace(/\(bold yes\)/g, "bold")
    .replace(/\(bold no\)/g, "")
    .replace(/\(italic yes\)/g, "italic")
    .replace(/\(italic no\)/g, "")
    .replace(/\s*\((?:body_style \d+|in_pos_files (?:yes|no)|show_name (?:yes|no)|do_not_autoplace (?:yes|no))\)/g, "")
    // Fix any earlier misplaced (hide yes) inside (font ...) AND move property-level (hide yes) into (effects ...)
    .replace(/(\(size [^)]+\))\s*\(hide yes\)(\s*\))/g, "$1$2\n\t\t\t\t(hide yes)")
    .replace(/\n\t+\(hide yes\)(\s*\(effects\s*\(font\s*\([^)]+\)[\s\S]*?\))/g, "$1\n\t\t\t\t(hide yes)")
    .replace(/\(hide no\)/g, "");
  writeFileSync(p, s);
}
