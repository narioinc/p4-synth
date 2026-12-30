import './style.css';
import { api, isTauri, LiveDiagReport, PartitionEntry, SerialLogLine } from './api';

const $ = <T extends HTMLElement = HTMLElement>(id: string) => document.getElementById(id) as T;

const VIEW_META: Record<string, { title: string; sub: string }> = {
  dashboard: { title: 'Dashboard & Board Health', sub: 'Real-time ESP32-P4 + ESP32-C6 telemetry, installed firmware slots & hardware health' },
  flash: { title: 'Flash & One-Click Recovery', sub: 'Recover stuck/corrupt synths or flash ESP32-P4, ESP32-C6, or both with chip-ID protection' },
  backup: { title: 'Backup & Restore', sub: 'Read-back SPI flash partitions & user presets into SHA-256 verified .p4bak archives' },
  storage: { title: 'Storage & Partition Map', sub: '16 MB ESP32-P4 / 8 MB ESP32-C6 flash layout, NVS usage & RAM budget' },
  sdcard: { title: 'microSD Card Browser', sub: 'Inspect /sdcard/firmwares, samples, drums, patches & recordings directly over USB' },
  releases: { title: '1-Click GitHub Release Updater', sub: 'Fetch latest synths-v* releases and push updated .bin firmwares over Wi-Fi' },
  studio: { title: 'Sample & Patch Lab', sub: '48 kHz Hermite WAV preprocessor, silence trim, normalization & recordings/patch librarian' },
  bridge: { title: 'Hardware Bench & Wireless OSC Bridge', sub: 'Live 1 Hz Core 1 DSP telemetry sparkline + wireless UDP OSC MIDI/CC sender' },
  monitor: { title: 'Live Serial Monitor & Crash Decoder', sub: '115200-baud UART console with automatic Guru Meditation / WDT / assert highlighting' },
};

const PART_COLORS = ['#38bdf8', '#f59e0b', '#a78bfa', '#34d399', '#2dd4bf', '#60a5fa', '#fb923c', '#f472b6', '#818cf8', '#22d3ee'];

let activePort = '';
let lastDiag: LiveDiagReport | null = null;
let curSdPath = '/';
let curSdEntries: Array<{ name: string; dir: boolean; size: number }> = [];
let curSdPage = 0;
const SD_PAGE_SIZE = 10;
let monitorRunning = false;
let monLines: SerialLogLine[] = [];

function showAlert(msg: string, kind: 'ok' | 'err' | 'info' = 'info') {
  const el = $('alert-bar');
  el.textContent = msg;
  el.className = 'alert' + (kind === 'ok' ? ' ok' : kind === 'err' ? ' err' : '');
}
function hideAlert() { $('alert-bar').classList.add('hidden'); }

function fmtBytes(n: number): string {
  if (n >= 1024 * 1024) return `${(n / (1024 * 1024)).toFixed(2)} MB`;
  if (n >= 1024) return `${(n / 1024).toFixed(1)} KB`;
  return `${n} B`;
}

function fmtUptime(s: number): string {
  const h = Math.floor(s / 3600);
  const m = Math.floor((s % 3600) / 60);
  const sec = s % 60;
  return h > 0 ? `${h}h ${m}m ${sec}s` : `${m}m ${sec}s`;
}

function setView(name: string) {
  document.querySelectorAll('.nav-btn').forEach((b) => b.classList.toggle('active', b.getAttribute('data-view') === name));
  document.querySelectorAll('.view').forEach((v) => v.classList.toggle('active', v.id === `view-${name}`));
  const meta = VIEW_META[name] || VIEW_META.dashboard;
  $('view-title').textContent = meta.title;
  $('view-sub').textContent = meta.sub;
  if (name === 'sdcard') refreshSd(curSdPath);
  if (name === 'storage') renderPartitionMap('esp32p4');
}

function renderDashboard(d: LiveDiagReport) {
  lastDiag = d;
  $('chip-pill').textContent = d.chip.toUpperCase();
  $('fw-pill').textContent = `${d.app} · ${d.slot}`;
  $('uptime-badge').textContent = `uptime ${fmtUptime(d.uptime_s)}`;

  const sramFreeKb = Math.round(d.mem.sram_free / 1024);
  const sramTotKb = Math.round(d.mem.sram_total / 1024);
  const psramFreeMb = (d.mem.psram_free / (1024 * 1024)).toFixed(1);
  const psramTotMb = (d.mem.psram_total / (1024 * 1024)).toFixed(0);
  const nvsPct = d.nvs.total > 0 ? Math.round((d.nvs.used / d.nvs.total) * 100) : 0;

  $('kpi-grid').innerHTML = [
    { lbl: 'Core 1 DSP CPU', val: `${d.dsp.cpu_pct.toFixed(1)}%`, sub: `peak ${d.dsp.peak_pct.toFixed(1)}% · ${d.dsp.xruns} xruns` },
    { lbl: 'Audio Engine', val: `${(d.dsp.sr / 1000).toFixed(1)} kHz`, sub: `${d.dsp.block}-frame I2S DMA` },
    { lbl: 'Internal SRAM', val: `${sramFreeKb} KB`, sub: `of ${sramTotKb} KB (min ${Math.round(d.mem.sram_min / 1024)} KB)` },
    { lbl: '32 MB PSRAM', val: `${psramFreeMb} MB`, sub: `free of ${psramTotMb} MB` },
    { lbl: 'NVS Storage', val: `${d.nvs.used}/${d.nvs.total}`, sub: `${nvsPct}% used · ${d.nvs.namespaces} ns` },
    { lbl: 'microSD Card', val: d.sd.mounted ? `${(d.sd.free_mb / 1024).toFixed(1)} GB` : 'Not Mounted', sub: d.sd.mounted ? `free of ${(d.sd.total_mb / 1024).toFixed(1)} GB` : 'Insert FAT32 SD' },
  ]
    .map((k) => `<div class="kpi"><div class="kpi-lbl">${k.lbl}</div><div class="kpi-val">${k.val}</div><div class="kpi-sub">${k.sub}</div></div>`)
    .join('');

  $('slots-table').innerHTML = `<table>
    <thead><tr><th>Slot</th><th>Firmware</th><th>Version</th><th>Size</th><th>Status</th></tr></thead>
    <tbody>
      ${d.slots
        .map(
          (s) => `<tr>
          <td class="mono">${s.label}</td>
          <td class="mono"><strong>${s.name}</strong></td>
          <td class="mono">${s.ver}</td>
          <td class="mono">${fmtBytes(s.size)}</td>
          <td>${s.running ? '<span class="pill pill-ok">RUNNING</span>' : s.valid ? '<span class="pill pill-info">READY</span>' : '<span class="muted">empty</span>'}</td>
        </tr>`,
        )
        .join('')}
    </tbody>
  </table>`;

  $('hw-health-list').innerHTML = [
    ['Running Firmware', `${d.app} (${d.ver}) · SDK v${d.sdk}`],
    ['Compile Date', d.date || '—'],
    ['Display Panel', `${d.disp.w}×${d.disp.h} (${d.disp.physical ? 'Waveshare 7" MIPI-DSI Active' : 'Virtual WebUI'})`],
    ['ESP32-C6 SDIO Link', d.sdio_online ? 'ONLINE (4-bit SDIO)' : 'OFFLINE'],
    ['USB-MIDI Host', d.midi_connected ? 'Controller Connected' : 'No USB-MIDI device'],
    ['microSD Media', d.sd.mounted ? `${d.sd.samples} samples · ${d.sd.drums} drum kits` : 'No SD card'],
  ]
    .map(([k, v]) => `<div class="kv-row"><span>${k}</span><span>${v}</span></div>`)
    .join('');

  renderStorageSubpanels(d);
}

function renderStorageSubpanels(d: LiveDiagReport) {
  const nvsPct = d.nvs.total > 0 ? ((d.nvs.used / d.nvs.total) * 100).toFixed(1) : '0.0';
  $('nvs-panel').innerHTML = `
    <div class="kv-list">
      <div class="kv-row"><span>Used Entries</span><span>${d.nvs.used} / ${d.nvs.total} (${nvsPct}%)</span></div>
      <div class="kv-row"><span>Free Entries</span><span>${d.nvs.free}</span></div>
      <div class="kv-row"><span>Namespaces</span><span>${d.nvs.namespaces}</span></div>
    </div>`;

  const sramUsedPct = (((d.mem.sram_total - d.mem.sram_free) / Math.max(1, d.mem.sram_total)) * 100).toFixed(1);
  const psramUsedPct = (((d.mem.psram_total - d.mem.psram_free) / Math.max(1, d.mem.psram_total)) * 100).toFixed(1);
  $('mem-panel').innerHTML = `
    <div class="kv-list">
      <div class="kv-row"><span>Internal HP SRAM Free</span><span>${fmtBytes(d.mem.sram_free)} (${sramUsedPct}% used)</span></div>
      <div class="kv-row"><span>Internal SRAM Low Watermark</span><span>${fmtBytes(d.mem.sram_min)}</span></div>
      <div class="kv-row"><span>32 MB PSRAM Free</span><span>${fmtBytes(d.mem.psram_free)} (${psramUsedPct}% used)</span></div>
      <div class="kv-row"><span>Core 1 Audio DSP Load</span><span>${d.dsp.cpu_pct.toFixed(1)}% avg / ${d.dsp.peak_pct.toFixed(1)}% peak</span></div>
    </div>`;
}

async function renderPartitionMap(chipName: string) {
  $('part-p4-btn').classList.toggle('active', chipName === 'esp32p4');
  $('part-c6-btn').classList.toggle('active', chipName === 'esp32c6');
  const parts: PartitionEntry[] = await api.getPartitionMap(chipName);
  const totalFlash = chipName === 'esp32c6' ? 8 * 1024 * 1024 : 16 * 1024 * 1024;

  $('part-bar').innerHTML = parts
    .map((p, i) => {
      const pct = Math.max(2.5, (p.size / totalFlash) * 100);
      return `<div class="part-seg" style="width:${pct}%;background:${PART_COLORS[i % PART_COLORS.length]}" title="${p.name}: ${fmtBytes(p.size)} @ 0x${p.offset.toString(16)}">${p.size >= 0x100000 ? p.name : ''}</div>`;
    })
    .join('');

  $('part-table').innerHTML = `<table>
    <thead><tr><th>Partition</th><th>Type</th><th>Offset</th><th>Size</th><th>Role</th></tr></thead>
    <tbody>
      ${parts
        .map(
          (p) => `<tr>
          <td class="mono"><strong>${p.name}</strong></td>
          <td class="mono">${p.ptype}/${p.subtype}</td>
          <td class="mono">0x${p.offset.toString(16).toUpperCase().padStart(6, '0')}</td>
          <td class="mono">${fmtBytes(p.size)}</td>
          <td>${p.role}</td>
        </tr>`,
        )
        .join('')}
    </tbody>
  </table>`;
}

function renderSdEntries() {
  const q = ($<HTMLInputElement>('sd-filter').value || '').trim().toLowerCase();
  const filtered = q
    ? curSdEntries.filter((e) => e.name.toLowerCase().includes(q))
    : curSdEntries;

  if (!curSdEntries.length) {
    $('sd-entries').innerHTML = '<div class="muted" style="padding:0.8rem">Folder is empty.</div>';
    return;
  }
  if (!filtered.length) {
    $('sd-entries').innerHTML = `<div class="muted" style="padding:0.8rem">No files matching "${q.replace(/[<>&"]/g, '')}".</div>`;
    return;
  }

  const totalPages = Math.max(1, Math.ceil(filtered.length / SD_PAGE_SIZE));
  if (curSdPage >= totalPages) curSdPage = totalPages - 1;
  if (curSdPage < 0) curSdPage = 0;
  const start = curSdPage * SD_PAGE_SIZE;
  const pageItems = filtered.slice(start, start + SD_PAGE_SIZE);

  const countNote = q
    ? `<div class="muted" style="padding:0 0 0.45rem;font-size:0.75rem">Showing ${start + 1}–${start + pageItems.length} of ${filtered.length} matching (${curSdEntries.length} total)</div>`
    : '';

  const pagerHtml = totalPages > 1
    ? `<div style="display:flex;justify-content:center;align-items:center;gap:0.75rem;padding:0.65rem 0 0.15rem;font-size:0.78rem">
         <button id="sd-page-prev" class="btn-xs" ${curSdPage === 0 ? 'disabled' : ''}>← Prev</button>
         <span class="muted">Page ${curSdPage + 1} / ${totalPages} (${start + 1}–${start + pageItems.length} of ${filtered.length})</span>
         <button id="sd-page-next" class="btn-xs" ${curSdPage >= totalPages - 1 ? 'disabled' : ''}>Next →</button>
       </div>`
    : '';

  $('sd-entries').innerHTML = `${countNote}<table><thead><tr><th>Name</th><th>Type</th><th>Size</th></tr></thead><tbody>
      ${pageItems
        .map(
          (e) => `<tr class="${e.dir ? 'clickable' : ''}" data-dir="${e.dir ? e.name : ''}">
          <td class="mono">${e.dir ? '📁 ' : e.name.endsWith('.bin') ? '⚡ ' : e.name.endsWith('.wav') ? '🎵 ' : '📄 '}${e.name}</td>
          <td>${e.dir ? '<span class="pill pill-info">FOLDER</span>' : e.name.endsWith('.bin') ? '<span class="pill pill-ok">FIRMWARE</span>' : '<span class="muted">file</span>'}</td>
          <td class="mono">${e.dir ? '—' : fmtBytes(e.size)}</td>
        </tr>`,
        )
        .join('')}
    </tbody></table>${pagerHtml}`;

  const prevBtn = document.getElementById('sd-page-prev');
  const nextBtn = document.getElementById('sd-page-next');
  if (prevBtn) prevBtn.addEventListener('click', () => { if (curSdPage > 0) { curSdPage--; renderSdEntries(); } });
  if (nextBtn) nextBtn.addEventListener('click', () => { if (curSdPage < totalPages - 1) { curSdPage++; renderSdEntries(); } });

  $('sd-entries').querySelectorAll('tr[data-dir]').forEach((tr) => {
    const name = tr.getAttribute('data-dir');
    if (name) {
      tr.addEventListener('click', () => {
        const next = curSdPath === '/' ? `/${name}` : `${curSdPath}/${name}`;
        refreshSd(next);
      });
    }
  });
}

async function refreshSd(path: string) {
  const nextPath = path || '/';
  if (nextPath !== curSdPath) {
    $<HTMLInputElement>('sd-filter').value = '';
    curSdPage = 0;
  }
  curSdPath = nextPath;
  $('sd-path-badge').textContent = curSdPath;
  try {
    const ls = await api.querySdDir(activePort, curSdPath);
    const usedMb = Math.max(0, ls.total_mb - ls.free_mb);
    const pct = ls.total_mb > 0 ? ((usedMb / ls.total_mb) * 100).toFixed(1) : '0';
    $('sd-capacity-bar').innerHTML = ls.mounted
      ? `<div class="progress-hdr"><span>FAT32 microSD Mounted — ${(ls.free_mb / 1024).toFixed(2)} GB free of ${(ls.total_mb / 1024).toFixed(2)} GB</span><span>${pct}% used</span></div>
         <div class="progress-bar"><div style="width:${Math.max(2, Number(pct))}%"></div></div>`
      : '<div class="muted">microSD card is not mounted.</div>';

    curSdEntries = [...ls.entries].sort((a, b) => Number(b.dir) - Number(a.dir) || a.name.localeCompare(b.name));
    renderSdEntries();
  } catch (e) {
    curSdEntries = [];
    $('sd-entries').innerHTML = `<div class="muted" style="padding:0.8rem">${String(e)}</div>`;
  }
}

function renderMonitor() {
  const q = ($<HTMLInputElement>('mon-filter').value || '').toLowerCase();
  const box = $('mon-log');
  box.innerHTML = monLines
    .filter((l) => !q || l.text.toLowerCase().includes(q))
    .slice(-400)
    .map((l) => `<div class="log-line log-${l.level}">${l.text.replace(/</g, '&lt;')}</div>`)
    .join('');
  box.scrollTop = box.scrollHeight;
}

async function scanAndConnect() {
  const devs = await api.scanPorts();
  const sel = $<HTMLSelectElement>('port-select');
  sel.innerHTML = '';
  if (!devs.length) {
    $('conn-dot').className = 'dot';
    $('conn-title').textContent = 'No USB device found';
    sel.innerHTML = '<option value="">(Connect P4-1 Synth USB)</option>';
    activePort = '';
    return;
  }
  for (const d of devs) {
    const opt = document.createElement('option');
    opt.value = d.port;
    opt.textContent = `${d.port} — ${d.likely_p4_synth ? '★ ' : ''}${d.product}`;
    sel.appendChild(opt);
  }
  activePort = devs[0].port;
  $('conn-dot').className = 'dot ok';
  $('conn-title').textContent = devs[0].likely_p4_synth ? 'P4-1 Synth Ready' : 'USB Serial Connected';
  await refreshLive();
}

async function refreshLive() {
  if (!activePort) return;
  hideAlert();
  try {
    const diag = await api.queryLiveDiag(activePort);
    renderDashboard(diag);
  } catch (e) {
    showAlert(`Live diag unavailable: ${String(e)}. Use Probe Chip or Soft Recover if the synth is stuck.`, 'err');
  }
}

async function initEvents() {
  if (isTauri) {
    const { listen } = await import('@tauri-apps/api/event');
    await listen<{ stage: string; pct: number }>('flash-progress', (ev) => {
      $('flash-prog-wrap').classList.remove('hidden');
      $('flash-prog-stage').textContent = ev.payload.stage;
      $('flash-prog-pct').textContent = `${ev.payload.pct.toFixed(0)}%`;
      $<HTMLDivElement>('flash-prog-fill').style.width = `${ev.payload.pct}%`;
    });
    await listen<SerialLogLine>('serial-line', (ev) => {
      monLines.push(ev.payload);
      if (monLines.length > 1000) monLines.shift();
      renderMonitor();
    });
  } else {
    // Seed realistic serial monitor preview lines when viewed outside Tauri
    monLines = [
      { level: 'info', text: 'I (1485) p4_nova_main: === P4-NOVA Flagship Layer 1 Groovebox & SD Workstation ===' },
      { level: 'info', text: 'I (1553) p4_sdcard: microSD mounted at /sdcard: 61120 MB total, 60984 MB free' },
      { level: 'info', text: 'I (1562) p4_ota: Mandatory Multi-Slot OTA active (3 slots, hidden sd_slot=YES, running=\'ota_0\')' },
      { level: 'info', text: 'I (2156) p4_display: Physical Waveshare 7-DSI-TOUCH-A active (1280x720)' },
      { level: 'info', text: 'I (2267) p4_audio: Core 1 audio engine initialized: 48000 Hz, 64 frames (1.33 ms/block)' },
      { level: 'info', text: 'I (3949) p4_sdio_link: 4-bit SDIO link to ESP32-C6 ONLINE (http://p4-synth.local)' },
      { level: 'warn', text: 'W (4012) p4_ota: 12s rollback safety gate active — confirming after healthy boot' },
      { level: 'info', text: 'I (16012) p4_ota: Health gate passed (12s) -> confirmed \'ota_0\' (ESP_OK)' },
    ];
    renderMonitor();
  }
}

// Navigation & Controls
document.querySelectorAll('.nav-btn').forEach((btn) => {
  btn.addEventListener('click', () => setView(btn.getAttribute('data-view') || 'dashboard'));
});
$<HTMLSelectElement>('port-select').addEventListener('change', (e) => {
  activePort = (e.target as HTMLSelectElement).value;
});
$('btn-scan').addEventListener('click', scanAndConnect);
$('btn-refresh').addEventListener('click', refreshLive);
$('btn-probe').addEventListener('click', async () => {
  if (!activePort) return;
  try {
    const info = await api.probeChip(activePort);
    showAlert(`Probed ${info.chip_name} (${info.revision}) · MAC ${info.mac_address} · Flash ${fmtBytes(info.flash_size_bytes)}`, 'ok');
  } catch (e) { showAlert(String(e), 'err'); }
});
$('btn-reboot').addEventListener('click', async () => {
  if (!activePort) return;
  try { await api.softReboot(activePort); showAlert('Sent clean P4REBOOT command.', 'ok'); }
  catch (e) { showAlert(String(e), 'err'); }
});

$('btn-soft-recover').addEventListener('click', async () => {
  if (!activePort) return;
  try { showAlert(await api.softRecover(activePort), 'ok'); }
  catch (e) { showAlert(String(e), 'err'); }
});
$('btn-check-stuck').addEventListener('click', async () => {
  if (!activePort) return;
  const [stuck, msg] = await api.passiveHealth(activePort);
  showAlert(msg, stuck ? 'err' : 'ok');
});

$('btn-pick-bin').addEventListener('click', async () => {
  let path = $<HTMLInputElement>('flash-file').value;
  if (isTauri) {
    const { open } = await import('@tauri-apps/plugin-dialog');
    const picked = await open({ filters: [{ name: 'ESP32 Firmware', extensions: ['bin'] }] });
    if (typeof picked === 'string') path = picked;
  } else if (!path) {
    path = '/dist/p4-synth-esp32p4.bin';
  }
  if (!path) return;
  $<HTMLInputElement>('flash-file').value = path;
  try {
    const info = await api.inspectBin(path);
    const box = $('bin-preview');
    box.classList.remove('hidden');
    box.innerHTML = info.valid
      ? `<strong>${info.project_name}</strong> (${info.version}) · Chip: <strong>${info.chip.toUpperCase()}</strong> · IDF ${info.idf_version} · ${fmtBytes(info.size_bytes)} · SHA256 ${info.sha256.slice(0, 16)}…`
      : `Raw binary (${fmtBytes(info.size_bytes)}) — no ESP-IDF app header detected`;
  } catch (e) { showAlert(String(e), 'err'); }
});

$('btn-flash-now').addEventListener('click', async () => {
  const path = $<HTMLInputElement>('flash-file').value.trim();
  const slot = $<HTMLSelectElement>('flash-slot').value;
  const baud = Number($<HTMLSelectElement>('flash-baud').value);
  if (!activePort || !path) { showAlert('Select a USB port and firmware .bin file first.', 'err'); return; }
  try {
    const msg = await api.flashFirmware(activePort, path, slot, baud);
    showAlert(msg, 'ok');
  } catch (e) { showAlert(String(e), 'err'); }
});

$('btn-backup-now').addEventListener('click', async () => {
  if (!activePort) return;
  const full = ($<HTMLInputElement>('input[name="bak-mode"]:checked') as any)?.value === 'full' ||
    (document.querySelector('input[name="bak-mode"]:checked') as HTMLInputElement)?.value === 'full';
  let outPath = `p4_backup_${Date.now()}.p4bak`;
  if (isTauri) {
    const { save } = await import('@tauri-apps/plugin-dialog');
    const picked = await save({ defaultPath: outPath, filters: [{ name: 'P4 Backup Archive', extensions: ['p4bak', 'zip'] }] });
    if (!picked) return;
    outPath = picked;
  }
  try {
    const m = await api.backupFirmware(activePort, outPath, full);
    $('backup-manifest').innerHTML = [
      ['Created', m.created_at],
      ['Chip / MAC', `${m.chip.toUpperCase()} · ${m.mac_address}`],
      ...m.partitions.map((p) => [`${p.name} (0x${p.offset.toString(16)})`, `${fmtBytes(p.size)} · ${p.sha256.slice(0, 12)}…`]),
    ]
      .map(([k, v]) => `<div class="kv-row"><span>${k}</span><span>${v}</span></div>`)
      .join('');
    showAlert(`Backup saved to ${outPath}`, 'ok');
  } catch (e) { showAlert(String(e), 'err'); }
});

$('part-p4-btn').addEventListener('click', () => renderPartitionMap('esp32p4'));
$('part-c6-btn').addEventListener('click', () => renderPartitionMap('esp32c6'));
$('btn-nvs-offline').addEventListener('click', async () => {
  if (!activePort) return;
  try {
    const n = await api.inspectNvsOffline(activePort);
    $('nvs-panel').innerHTML = `<div class="kv-list">
      <div class="kv-row"><span>Pages (Active/Empty/Total)</span><span>${n.active_pages} / ${n.empty_pages} / ${n.total_pages}</span></div>
      <div class="kv-row"><span>Used Entries</span><span>${n.used_entries} / ${n.total_entries}</span></div>
      <div class="kv-row"><span>Free Entries</span><span>${n.free_entries}</span></div>
      <div class="kv-row"><span>Namespaces</span><span>${(n.namespaces || []).join(', ') || 'none'}</span></div>
    </div>`;
  } catch (e) { showAlert(String(e), 'err'); }
});

$('sd-filter').addEventListener('input', () => { curSdPage = 0; renderSdEntries(); });
$('sd-root-btn').addEventListener('click', () => refreshSd('/'));
$('sd-fw-btn').addEventListener('click', () => refreshSd('/firmwares'));
$('sd-samples-btn').addEventListener('click', () => refreshSd('/samples'));
$('sd-rec-btn').addEventListener('click', () => refreshSd('/recordings'));
$('sd-proj-btn').addEventListener('click', () => refreshSd('/projects'));
$('sd-refresh-btn').addEventListener('click', () => refreshSd(curSdPath));
$('sd-up-btn').addEventListener('click', () => {
  const parts = curSdPath.split('/').filter(Boolean);
  parts.pop();
  refreshSd('/' + parts.join('/'));
});

$('btn-mon-toggle').addEventListener('click', async () => {
  if (!activePort) return;
  if (!monitorRunning) {
    await api.startMonitor(activePort);
    monitorRunning = true;
    $('btn-mon-toggle').textContent = 'Stop Monitor';
  } else {
    await api.stopMonitor();
    monitorRunning = false;
    $('btn-mon-toggle').textContent = 'Start Monitor';
  }
});
$('btn-mon-clear').addEventListener('click', () => { monLines = []; renderMonitor(); });
$('mon-filter').addEventListener('input', renderMonitor);
$('btn-mon-copy').addEventListener('click', () => {
  navigator.clipboard?.writeText(monLines.map((l) => l.text).join('\n'));
  showAlert('Copied serial log to clipboard.', 'ok');
});

// ── 1-Click GitHub Release Updater ──
$('btn-rel-fetch').addEventListener('click', async () => {
  const host = $<HTMLInputElement>('rel-host').value.trim();
  showAlert('Fetching latest synths-v* release from GitHub…', 'info');
  try {
    const rel = await api.fetchSynthRelease(host);
    $('rel-meta').innerHTML = `<strong>${rel.tag}</strong> — ${rel.name} (${rel.assets.length} synths)`;
    $('rel-table').innerHTML = `<table>
      <thead><tr><th>Synth Binary</th><th>Release Size</th><th>On Synth</th><th>Status</th><th>Action</th></tr></thead>
      <tbody>
        ${rel.assets
          .map(
            (a) => `<tr>
            <td class="mono"><strong>${a.name}</strong></td>
            <td class="mono">${fmtBytes(a.size)}</td>
            <td class="mono">${a.installed_size ? fmtBytes(a.installed_size) : '—'}</td>
            <td><span class="pill ${a.status === 'up_to_date' ? 'pill-ok' : a.status === 'update' ? 'pill-warn' : 'pill-info'}">${a.status.toUpperCase()}</span></td>
            <td>
              <button class="btn-xs rel-inst" data-name="${a.name}" data-url="${a.download_url}" data-boot="0">Install</button>
              <button class="btn-xs rel-inst" data-name="${a.name}" data-url="${a.download_url}" data-boot="1">Install &amp; Boot</button>
            </td>
          </tr>`,
          )
          .join('')}
      </tbody>
    </table>`;
    document.querySelectorAll('.rel-inst').forEach((btn) => {
      btn.addEventListener('click', async () => {
        const name = btn.getAttribute('data-name') || '';
        const url = btn.getAttribute('data-url') || '';
        const boot = btn.getAttribute('data-boot') === '1';
        showAlert(`Downloading & uploading ${name} to ${host}…`, 'info');
        try {
          const r = await api.installReleaseWifi(host, name, url, boot);
          showAlert(`Installed ${r.filename} (${fmtBytes(r.bytes)})${r.booted ? ' & booting!' : ''}`, 'ok');
        } catch (e) { showAlert(String(e), 'err'); }
      });
    });
    hideAlert();
  } catch (e) { showAlert(String(e), 'err'); }
});

// ── WAV Sample Preprocessor & Librarian ──
function drawWavPeaks(peaks: number[]) {
  const c = $<HTMLCanvasElement>('wav-canvas');
  const ctx = c.getContext('2d');
  if (!ctx) return;
  ctx.fillStyle = '#0a0e16';
  ctx.fillRect(0, 0, c.width, c.height);
  const mid = c.height / 2;
  ctx.strokeStyle = '#38bdf8';
  ctx.lineWidth = 2;
  const step = c.width / Math.max(1, peaks.length);
  peaks.forEach((p, i) => {
    const h = (Math.abs(p) / 127) * (mid - 8);
    ctx.beginPath();
    ctx.moveTo(i * step + step * 0.5, mid - h);
    ctx.lineTo(i * step + step * 0.5, mid + h);
    ctx.stroke();
  });
}

$('btn-wav-browse').addEventListener('click', async () => {
  if (!isTauri) { $<HTMLInputElement>('wav-in-path').value = 'demo_loop_44k.wav'; return; }
  const { open } = await import('@tauri-apps/plugin-dialog');
  const picked = await open({ filters: [{ name: 'WAV Audio', extensions: ['wav'] }] });
  if (typeof picked === 'string') $<HTMLInputElement>('wav-in-path').value = picked;
});

$('btn-wav-preview').addEventListener('click', async () => {
  const path = $<HTMLInputElement>('wav-in-path').value.trim();
  if (!path) return;
  try {
    const rep = await api.prepWavPreview(path, $<HTMLInputElement>('wav-opt-mono').checked, $<HTMLInputElement>('wav-opt-trim').checked);
    drawWavPeaks(rep.preview_peaks);
    $('wav-report').innerHTML = [
      ['Source', `${rep.orig_sr} Hz · ${rep.orig_channels}ch · ${rep.orig_bits}-bit (${rep.orig_frames} frames)`],
      ['Output', `${rep.out_sr} Hz · ${rep.out_channels}ch · 16-bit (${rep.duration_sec.toFixed(2)}s · ${fmtBytes(rep.out_bytes)})`],
      ['Trimmed / Peak', `-${rep.trimmed_frames} silent frames · Peak ${rep.peak_before.toFixed(2)} → ${rep.peak_after.toFixed(2)}`],
    ].map(([k, v]) => `<div class="kv-row"><span>${k}</span><span>${v}</span></div>`).join('');
  } catch (e) { showAlert(String(e), 'err'); }
});

$('btn-wav-save').addEventListener('click', async () => {
  const inPath = $<HTMLInputElement>('wav-in-path').value.trim();
  if (!inPath) return;
  let outPath = inPath.replace(/\.wav$/i, '_48k.wav');
  if (isTauri) {
    const { save } = await import('@tauri-apps/plugin-dialog');
    const picked = await save({ defaultPath: outPath, filters: [{ name: '48 kHz WAV', extensions: ['wav'] }] });
    if (!picked) return;
    outPath = picked;
  }
  try {
    const rep = await api.prepAndSaveWav(inPath, outPath, $<HTMLInputElement>('wav-opt-mono').checked, $<HTMLInputElement>('wav-opt-trim').checked);
    drawWavPeaks(rep.preview_peaks);
    showAlert(`Exported 48 kHz WAV (${fmtBytes(rep.out_bytes)}) to ${outPath}`, 'ok');
  } catch (e) { showAlert(String(e), 'err'); }
});

$('btn-lib-rec').addEventListener('click', () => { curSdPath = '/recordings'; setView('sdcard'); });
$('btn-lib-proj').addEventListener('click', () => { curSdPath = '/projects'; setView('sdcard'); });
$('btn-lib-samples').addEventListener('click', () => { curSdPath = '/samples'; setView('sdcard'); });

// ── Live Hardware Telemetry Bench & Wireless OSC Bridge ──
let benchTimer: number | null = null;
const benchCpuHistory: number[] = [];

function drawBenchChart() {
  const c = $<HTMLCanvasElement>('bench-canvas');
  const ctx = c.getContext('2d');
  if (!ctx) return;
  ctx.fillStyle = '#0a0e16';
  ctx.fillRect(0, 0, c.width, c.height);
  ctx.strokeStyle = '#34d399';
  ctx.lineWidth = 2;
  ctx.beginPath();
  benchCpuHistory.forEach((v, i) => {
    const x = (i / Math.max(1, 59)) * c.width;
    const y = c.height - (Math.min(100, v) / 100) * (c.height - 16) - 8;
    if (i === 0) ctx.moveTo(x, y); else ctx.lineTo(x, y);
  });
  ctx.stroke();
}

$('btn-bench-toggle').addEventListener('click', () => {
  if (benchTimer !== null) {
    window.clearInterval(benchTimer);
    benchTimer = null;
    $('btn-bench-toggle').textContent = 'Start 1 Hz Poll';
    return;
  }
  $('btn-bench-toggle').textContent = 'Stop Poll';
  benchTimer = window.setInterval(async () => {
    if (!activePort) return;
    try {
      const d = await api.queryLiveDiag(activePort);
      benchCpuHistory.push(d.dsp.cpu_pct);
      if (benchCpuHistory.length > 60) benchCpuHistory.shift();
      drawBenchChart();
      $('bench-stats').innerHTML = [
        ['Core 1 DSP Load', `${d.dsp.cpu_pct.toFixed(1)}% (peak ${d.dsp.peak_pct.toFixed(1)}%, ${d.dsp.xruns} xruns)`],
        ['Internal SRAM', `${Math.round(d.mem.sram_free / 1024)} KB free (min ${Math.round(d.mem.sram_min / 1024)} KB)`],
        ['PSRAM', `${(d.mem.psram_free / (1024 * 1024)).toFixed(1)} MB free`],
        ['Peripherals', `SDIO=${d.sdio_online ? 'OK' : 'OFF'} · MIDI=${d.midi_connected ? 'YES' : 'NO'} · SD=${d.sd.mounted ? 'OK' : 'NO'}`],
      ].map(([k, v]) => `<div class="kv-row"><span>${k}</span><span>${v}</span></div>`).join('');
    } catch { /* ignore transient poll error */ }
  }, 1000);
});

const oscNotes = [
  ['C3', 48], ['D3', 50], ['E3', 52], ['F3', 53],
  ['G3', 55], ['A3', 57], ['B3', 59], ['C4', 60],
] as const;
$('osc-pads').innerHTML = oscNotes
  .map(([lbl, n]) => `<button class="btn-sec osc-pad-btn" data-note="${n}">${lbl} (${n})</button>`)
  .join('');
document.querySelectorAll('.osc-pad-btn').forEach((b) => {
  const note = Number(b.getAttribute('data-note'));
  b.addEventListener('pointerdown', () => {
    const h = $<HTMLInputElement>('osc-host').value.trim();
    const p = Number($<HTMLInputElement>('osc-port').value) || 9000;
    api.sendOscNote(h, p, note, 0.85).catch((e) => showAlert(String(e), 'err'));
  });
  b.addEventListener('pointerup', () => {
    const h = $<HTMLInputElement>('osc-host').value.trim();
    const p = Number($<HTMLInputElement>('osc-port').value) || 9000;
    api.sendOscNote(h, p, note, 0.0).catch(() => {});
  });
});

$('osc-ctrl-val').addEventListener('input', () => {
  const v = Number($<HTMLInputElement>('osc-ctrl-val').value);
  $('osc-ctrl-readout').textContent = v.toFixed(2);
  const h = $<HTMLInputElement>('osc-host').value.trim();
  const p = Number($<HTMLInputElement>('osc-port').value) || 9000;
  const id = Number($<HTMLInputElement>('osc-ctrl-id').value) || 0;
  api.sendOscCtrl(h, p, id, v).catch(() => {});
});

$('btn-osc-send').addEventListener('click', async () => {
  const h = $<HTMLInputElement>('osc-host').value.trim();
  const p = Number($<HTMLInputElement>('osc-port').value) || 9000;
  const addr = $<HTMLInputElement>('osc-addr').value.trim();
  const val = Number($<HTMLInputElement>('osc-val').value);
  try {
    const n = await api.sendOscRaw(h, p, addr, val);
    showAlert(`Sent OSC ${addr} = ${val} (${n} B -> ${h}:${p})`, 'ok');
  } catch (e) { showAlert(String(e), 'err'); }
});

// Support ?view=sdcard etc. for automated documentation screenshots
const initialView = new URLSearchParams(window.location.search).get('view') || 'dashboard';
initEvents().then(async () => {
  await scanAndConnect();
  if (initialView !== 'dashboard') setView(initialView);
});
