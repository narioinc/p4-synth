// Bridge to Tauri v2 Rust backend (with realistic preview fallback when opened in a plain browser)

export interface DetectedDevice {
  port: string;
  vid: number | null;
  pid: number | null;
  product: string;
  manufacturer: string;
  serial_number: string;
  likely_chip: 'esp32p4' | 'esp32c6' | 'unknown';
  likely_p4_synth: boolean;
  health_hint: string;
  appears_stuck: boolean;
}

export interface LiveDiagReport {
  chip: string;
  sdk: string;
  app: string;
  ver: string;
  date: string;
  slot: string;
  uptime_s: number;
  reset_reason: number;
  dsp: { cpu_pct: number; peak_pct: number; sr: number; block: number; xruns: number };
  mem: { sram_free: number; sram_min: number; sram_total: number; psram_free: number; psram_total: number };
  nvs: { used: number; free: number; total: number; namespaces: number };
  sd: { mounted: boolean; total_mb: number; free_mb: number; samples: number; drums: number };
  disp: { w: number; h: number; physical: boolean };
  sdio_online: boolean;
  midi_connected: boolean;
  slots: Array<{ label: string; name: string; ver: string; valid: boolean; running: boolean; size: number }>;
}

export interface SdDirListing {
  path: string;
  mounted: boolean;
  total_mb: number;
  free_mb: number;
  entries: Array<{ name: string; dir: boolean; size: number }>;
}

export interface PartitionEntry {
  name: string;
  ptype: string;
  subtype: string;
  offset: number;
  size: number;
  role: string;
}

export interface FirmwareImageInfo {
  valid: boolean;
  chip: 'esp32p4' | 'esp32c6' | 'unknown';
  chip_id_raw: number;
  project_name: string;
  version: string;
  compile_date: string;
  compile_time: string;
  idf_version: string;
  size_bytes: number;
  sha256: string;
}

export interface BackupManifest {
  created_at: string;
  chip: string;
  mac_address: string;
  full_flash: boolean;
  partitions: Array<{ name: string; offset: number; size: number; filename: string; sha256: string }>;
}

export interface SerialLogLine {
  level: string;
  text: string;
}

export interface ReleaseAsset {
  name: string;
  size: number;
  download_url: string;
  installed_size: number | null;
  status: 'new' | 'update' | 'up_to_date';
}

export interface SynthReleaseInfo {
  tag: string;
  name: string;
  published_at: string;
  body: string;
  assets: ReleaseAsset[];
}

export interface WavPrepReport {
  orig_sr: number;
  orig_channels: number;
  orig_bits: number;
  orig_frames: number;
  out_sr: number;
  out_channels: number;
  out_frames: number;
  trimmed_frames: number;
  peak_before: number;
  peak_after: number;
  duration_sec: number;
  out_bytes: number;
  preview_peaks: number[];
}

export const isTauri = typeof window !== 'undefined' && '__TAURI_INTERNALS__' in window;

async function call<T>(cmd: string, args?: Record<string, unknown>): Promise<T> {
  const { invoke } = await import('@tauri-apps/api/core');
  return invoke<T>(cmd, args);
}

// Representative P4-1 Synth snapshot used ONLY when previewing the UI in a standalone browser (outside Tauri)
const DEMO_DIAG: LiveDiagReport = {
  chip: 'esp32p4',
  sdk: '0.2.0',
  app: 'p4_synth_base',
  ver: 'b70f832',
  date: 'Dec 28 2026',
  slot: 'ota_0',
  uptime_s: 1842,
  reset_reason: 1,
  dsp: { cpu_pct: 18.4, peak_pct: 42.1, sr: 48000, block: 64, xruns: 0 },
  mem: { sram_free: 418_240, sram_min: 389_120, sram_total: 524_288, psram_free: 29_120_000, psram_total: 33_554_432 },
  nvs: { used: 42, free: 588, total: 630, namespaces: 5 },
  sd: { mounted: true, total_mb: 61120, free_mb: 60984, samples: 24, drums: 16 },
  disp: { w: 1280, h: 720, physical: true },
  sdio_online: true,
  midi_connected: true,
  slots: [
    { label: 'ota_0', name: 'p4_synth_base', ver: 'b70f832', valid: true, running: true, size: 3145728 },
    { label: 'ota_1', name: 'p4_port_JIANT', ver: '407614f', valid: true, running: false, size: 3145728 },
    { label: 'ota_2', name: 'p4_studio', ver: 'b358f30', valid: true, running: false, size: 3145728 },
  ],
};

const DEMO_SD: Record<string, SdDirListing> = {
  '/': {
    path: '/', mounted: true, total_mb: 61120, free_mb: 60984,
    entries: [
      { name: 'firmwares', dir: true, size: 0 },
      { name: 'samples', dir: true, size: 0 },
      { name: 'drums', dir: true, size: 0 },
      { name: 'patches', dir: true, size: 0 },
      { name: 'recordings', dir: true, size: 0 },
    ],
  },
  '/firmwares': {
    path: '/firmwares', mounted: true, total_mb: 61120, free_mb: 60984,
    entries: [
      { name: 'p4_mars8.bin', dir: false, size: 662704 },
      { name: 'p4_orion.bin', dir: false, size: 660976 },
      { name: 'p4_disciple5.bin', dir: false, size: 660592 },
      { name: 'p4_hera106.bin', dir: false, size: 661696 },
      { name: 'p4_patch26.bin', dir: false, size: 678640 },
      { name: 'p4_h1.bin', dir: false, size: 1254400 },
      { name: 'p4_tonitor.bin', dir: false, size: 1342464 },
      { name: 'p4_zenith1.bin', dir: false, size: 858112 },
      { name: 'p4_frasil.bin', dir: false, size: 1226752 },
      { name: 'p4_echofield.bin', dir: false, size: 795648 },
      { name: 'p4_tono.bin', dir: false, size: 1395712 },
    ],
  },
  '/samples': {
    path: '/samples', mounted: true, total_mb: 61120, free_mb: 60984,
    entries: [
      { name: 'analog_pad_c3.wav', dir: false, size: 384044 },
      { name: 'rhodes_chords.wav', dir: false, size: 512044 },
      { name: 'breakbeat_120.wav', dir: false, size: 768044 },
    ],
  },
};

const DEMO_PARTS_P4: PartitionEntry[] = [
  { name: 'nvs', ptype: 'data', subtype: 'nvs', offset: 0x9000, size: 0x6000, role: 'Settings & Calibration' },
  { name: 'otadata', ptype: 'data', subtype: 'ota', offset: 0xf000, size: 0x2000, role: 'Active Boot Slot Pointer' },
  { name: 'phy_init', ptype: 'data', subtype: 'phy', offset: 0x11000, size: 0x1000, role: 'RF Calibration' },
  { name: 'ota_0', ptype: 'app', subtype: 'ota_0', offset: 0x20000, size: 0x300000, role: 'Primary Synth Slot (Factory / P4-NOVA)' },
  { name: 'ota_1', ptype: 'app', subtype: 'ota_1', offset: 0x320000, size: 0x300000, role: 'Synth Slot 1' },
  { name: 'ota_2', ptype: 'app', subtype: 'ota_2', offset: 0x620000, size: 0x300000, role: 'Synth Slot 2' },
  { name: 'presets', ptype: 'data', subtype: 'spiffs', offset: 0x920000, size: 0x200000, role: 'User Presets & Patches (2 MB)' },
  { name: 'fm1_stor', ptype: 'data', subtype: '0x99', offset: 0xb20000, size: 0x100000, role: 'Layer 2 FM-1 Virtual NOR Flash (1 MB)' },
  { name: 'sd_slot_a', ptype: 'app', subtype: 'ota_3', offset: 0xc20000, size: 0x1f0000, role: 'Hidden microSD Staging Slot A' },
  { name: 'sd_slot_b', ptype: 'app', subtype: 'ota_4', offset: 0xe10000, size: 0x1f0000, role: 'Hidden microSD Staging Slot B' },
];

const DEMO_PARTS_C6: PartitionEntry[] = [
  { name: 'nvs', ptype: 'data', subtype: 'nvs', offset: 0x9000, size: 0x10000, role: 'Wi-Fi Credentials & Radio Config' },
  { name: 'otadata', ptype: 'data', subtype: 'ota', offset: 0x19000, size: 0x2000, role: 'Active Radio Slot Pointer' },
  { name: 'phy_init', ptype: 'data', subtype: 'phy', offset: 0x1b000, size: 0x1000, role: 'Wi-Fi / BLE PHY Calibration' },
  { name: 'ota_0', ptype: 'app', subtype: 'ota_0', offset: 0x20000, size: 0x280000, role: 'C6 Radio & WebUI Firmware Slot 0' },
  { name: 'ota_1', ptype: 'app', subtype: 'ota_1', offset: 0x2a0000, size: 0x280000, role: 'C6 Radio & WebUI Firmware Slot 1' },
  { name: 'webui', ptype: 'data', subtype: 'spiffs', offset: 0x520000, size: 0x2e0000, role: 'WebUI Asset Storage' },
];

export const api = {
  scanPorts: (): Promise<DetectedDevice[]> =>
    isTauri
      ? call('scan_ports')
      : Promise.resolve([
          {
            port: '/dev/ttyACM1',
            vid: 0x1a86,
            pid: 0x55d3,
            product: 'USB Single Serial (Waveshare ESP32-P4)',
            manufacturer: 'wch.cn',
            serial_number: '5B90177216',
            likely_chip: 'esp32p4',
            likely_p4_synth: true,
            health_hint: 'Healthy P4-1 Synth firmware running',
            appears_stuck: false,
          },
        ]),
  passiveHealth: (port: string): Promise<[boolean, string, string]> =>
    isTauri ? call('passive_health', { port }) : Promise.resolve([false, 'Healthy P4-1 Synth firmware running', '']),
  probeChip: (port: string): Promise<any> =>
    isTauri
      ? call('probe_chip', { port })
      : Promise.resolve({
          port, chip: 'esp32p4', chip_name: 'ESP32-P4 (Main Synth)',
          revision: 'v3.1', crystal_freq: '40 MHz', flash_size_bytes: 16 * 1024 * 1024, mac_address: '84:FC:E6:7A:1B:04',
        }),
  queryLiveDiag: (port: string): Promise<LiveDiagReport> =>
    isTauri ? call('query_live_diag', { port }) : Promise.resolve(DEMO_DIAG),
  querySdDir: (port: string, path: string): Promise<SdDirListing> =>
    isTauri ? call('query_sd_dir', { port, path }) : Promise.resolve(DEMO_SD[path] || DEMO_SD['/']),
  softReboot: (port: string): Promise<void> => (isTauri ? call('soft_reboot', { port }) : Promise.resolve()),
  inspectBin: (path: string): Promise<FirmwareImageInfo> =>
    isTauri
      ? call('inspect_bin', { path })
      : Promise.resolve({
          valid: true, chip: 'esp32p4', chip_id_raw: 0x0012, project_name: 'p4_synth_base',
          version: 'b70f832', compile_date: 'Dec 28 2026', compile_time: '09:30:12',
          idf_version: 'v6.1.1', size_bytes: 744_032, sha256: 'df89a23af01c4b2e88a9d1e044f12c9b3a7e0f11',
        }),
  getPartitionMap: (chipName: string): Promise<PartitionEntry[]> =>
    isTauri ? call('get_partition_map', { chipName }) : Promise.resolve(chipName === 'esp32c6' ? DEMO_PARTS_C6 : DEMO_PARTS_P4),
  flashFirmware: (port: string, path: string, slot: string, baud: number): Promise<string> =>
    isTauri ? call('flash_firmware', { port, path, slot, baud }) : Promise.resolve(`Flashed ${path} to ${slot} @ ${baud}`),
  softRecover: (port: string): Promise<string> =>
    isTauri ? call('soft_recover', { port }) : Promise.resolve('Soft recovery complete! Erased otadata -> booting ota_0.'),
  inspectNvsOffline: (port: string): Promise<any> =>
    isTauri
      ? call('inspect_nvs_offline', { port })
      : Promise.resolve({ total_pages: 6, active_pages: 1, full_pages: 0, empty_pages: 5, total_entries: 630, used_entries: 42, free_entries: 588, namespaces: ['p4_settings', 'p4_ota_sd', 'nvs.net80211'] }),
  backupFirmware: (port: string, outPath: string, fullFlash: boolean): Promise<BackupManifest> =>
    isTauri
      ? call('backup_firmware', { port, outPath, fullFlash })
      : Promise.resolve({
          created_at: new Date().toISOString(),
          chip: 'esp32p4',
          mac_address: '84:FC:E6:7A:1B:04',
          full_flash: fullFlash,
          partitions: [
            { name: 'nvs', offset: 0x9000, size: 0x6000, filename: 'nvs.bin', sha256: 'a1b2c3d4e5f60718293a4b5c' },
            { name: 'otadata', offset: 0xf000, size: 0x2000, filename: 'otadata.bin', sha256: '9f8e7d6c5b4a39281706f5e4' },
            { name: 'ota_0', offset: 0x20000, size: 0x300000, filename: 'ota_0.bin', sha256: 'df89a23af01c4b2e88a9d1e0' },
            { name: 'presets', offset: 0x920000, size: 0x200000, filename: 'presets.bin', sha256: '5c4d3e2f1a0b9c8d7e6f5a4b' },
            { name: 'fm1_stor', offset: 0xb20000, size: 0x100000, filename: 'fm1_stor.bin', sha256: '1234567890abcdef12345678' },
          ],
        }),
  startMonitor: (port: string): Promise<void> => (isTauri ? call('start_monitor', { port }) : Promise.resolve()),
  stopMonitor: (): Promise<void> => (isTauri ? call('stop_monitor') : Promise.resolve()),
  fetchSynthRelease: (host: string): Promise<SynthReleaseInfo> =>
    isTauri
      ? call('fetch_synth_release', { host })
      : Promise.resolve({
          tag: 'synths-v0.4.0',
          name: 'P4-1 Synth Firmwares (synths-v0.4.0)',
          published_at: new Date().toISOString(),
          body: 'Preview mode — run inside Tauri desktop app for live GitHub Releases fetch.',
          assets: [
            { name: 'p4_guitarsynth.bin', size: 745648, download_url: '#', installed_size: null, status: 'new' },
            { name: 'p4_prism.bin', size: 712400, download_url: '#', installed_size: 712400, status: 'up_to_date' },
            { name: 'p4_drums.bin', size: 682100, download_url: '#', installed_size: 678000, status: 'update' },
          ],
        }),
  installReleaseWifi: (host: string, assetName: string, downloadUrl: string, bootAfter: boolean): Promise<any> =>
    isTauri
      ? call('install_release_wifi', { host, assetName, downloadUrl, bootAfter })
      : Promise.resolve({ filename: assetName, bytes: 745648, booted: bootAfter, response: '{"ok":true}' }),
  prepWavPreview: (path: string, monoDownmix: boolean, trimSilence: boolean): Promise<WavPrepReport> =>
    isTauri
      ? call('prep_wav_preview', { path, monoDownmix, trimSilence })
      : Promise.resolve({
          orig_sr: 44100, orig_channels: 2, orig_bits: 16, orig_frames: 88200,
          out_sr: 48000, out_channels: monoDownmix ? 1 : 2, out_frames: 92000,
          trimmed_frames: 4000, peak_before: 0.42, peak_after: 0.95, duration_sec: 1.92,
          out_bytes: 368044, preview_peaks: Array.from({ length: 128 }, (_, i) => Math.round(Math.sin(i * 0.25) * 95)),
        }),
  prepAndSaveWav: (inPath: string, outPath: string, monoDownmix: boolean, trimSilence: boolean): Promise<WavPrepReport> =>
    isTauri
      ? call('prep_and_save_wav', { inPath, outPath, monoDownmix, trimSilence })
      : api.prepWavPreview(inPath, monoDownmix, trimSilence),
  sendOscNote: (host: string, port: number, note: number, velocity: number): Promise<number> =>
    isTauri ? call('send_osc_note', { host, port, note, velocity }) : Promise.resolve(20),
  sendOscCtrl: (host: string, port: number, ctrlId: number, value: number): Promise<number> =>
    isTauri ? call('send_osc_ctrl', { host, port, ctrlId, value }) : Promise.resolve(20),
  sendOscRaw: (host: string, port: number, address: string, value: number): Promise<number> =>
    isTauri ? call('send_osc_raw', { host, port, address, value }) : Promise.resolve(20),
};
