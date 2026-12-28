use serde::{Deserialize, Serialize};
use std::io::{Read, Write};
use std::time::{Duration, Instant};

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct DspStats {
    pub cpu_pct: f32,
    pub peak_pct: f32,
    pub sr: u32,
    pub block: u16,
    pub xruns: u32,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct MemStats {
    pub sram_free: u32,
    pub sram_min: u32,
    pub sram_total: u32,
    pub psram_free: u32,
    pub psram_total: u32,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct NvsLiveStats {
    pub used: u32,
    pub free: u32,
    pub total: u32,
    pub namespaces: u32,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct SdLiveStats {
    pub mounted: bool,
    pub total_mb: u32,
    pub free_mb: u32,
    pub samples: u16,
    pub drums: u16,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct DispStats {
    pub w: u16,
    pub h: u16,
    pub physical: bool,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct LiveSlotInfo {
    pub label: String,
    pub name: String,
    pub ver: String,
    pub valid: bool,
    pub running: bool,
    pub size: u32,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct LiveDiagReport {
    pub chip: String,
    pub sdk: String,
    pub app: String,
    pub ver: String,
    pub date: String,
    pub slot: String,
    pub uptime_s: u32,
    pub reset_reason: i32,
    pub dsp: DspStats,
    pub mem: MemStats,
    pub nvs: NvsLiveStats,
    pub sd: SdLiveStats,
    pub disp: DispStats,
    pub sdio_online: bool,
    pub midi_connected: bool,
    pub slots: Vec<LiveSlotInfo>,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct SdDirEntry {
    pub name: String,
    pub dir: bool,
    pub size: u64,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct SdDirListing {
    pub path: String,
    pub mounted: bool,
    pub total_mb: u32,
    pub free_mb: u32,
    pub entries: Vec<SdDirEntry>,
}

fn query_serial_tagged_json(port_name: &str, cmd: &str, tag: &str, timeout_ms: u64) -> Result<String, String> {
    let mut port = serialport::new(port_name, 115_200)
        .dtr_on_open(false)
        .timeout(Duration::from_millis(80))
        .open()
        .map_err(|e| format!("Failed to open {port_name}: {e}"))?;
    let _ = port.write_request_to_send(false);
    let _ = port.write_data_terminal_ready(false);

    let line = format!("\n{cmd}\n");
    let start = Instant::now();
    let mut last_send = Instant::now() - Duration::from_secs(1);
    let mut acc = String::new();
    let mut chunk = [0u8; 512];

    while start.elapsed() < Duration::from_millis(timeout_ms) {
        if last_send.elapsed() >= Duration::from_millis(600) {
            let _ = port.write_all(line.as_bytes());
            let _ = port.flush();
            last_send = Instant::now();
        }
        if let Ok(n) = port.read(&mut chunk) {
            if n > 0 {
                acc.push_str(&String::from_utf8_lossy(&chunk[..n]));
                if let Some(idx) = acc.find(tag) {
                    let rest = &acc[idx + tag.len()..];
                    if let Some(nl) = rest.find('\n') {
                        return Ok(rest[..nl].trim().to_string());
                    }
                }
            }
        }
    }

    Err(format!("Timed out waiting for {tag} on {port_name} (firmware may predate p4_diag or board is stuck)"))
}

/// Query live runtime diagnostics (`P4DIAG?`) from a running P4-1 Synth over USB serial.
pub fn query_live_diag(port_name: &str) -> Result<LiveDiagReport, String> {
    let json = query_serial_tagged_json(port_name, "P4DIAG?", "@@P4DIAG:", 3500)?;
    serde_json::from_str(&json).map_err(|e| format!("Invalid P4DIAG JSON: {e}"))
}

/// Browse any directory inside the P4-1 Synth microSD card (`P4SDLS:<path>`) over USB serial.
pub fn query_sd_dir(port_name: &str, path: &str) -> Result<SdDirListing, String> {
    let clean = if path.is_empty() { "/" } else { path };
    let cmd = format!("P4SDLS:{clean}");
    let json = query_serial_tagged_json(port_name, &cmd, "@@P4SDLS:", 3500)?;
    serde_json::from_str(&json).map_err(|e| format!("Invalid P4SDLS JSON: {e}"))
}

/// Send clean software reset command (`P4REBOOT`) over USB serial.
pub fn send_soft_reboot(port_name: &str) -> Result<(), String> {
    let mut port = serialport::new(port_name, 115_200)
        .timeout(Duration::from_millis(100))
        .open()
        .map_err(|e| format!("Failed to open {port_name}: {e}"))?;
    port.write_all(b"P4REBOOT\n")
        .map_err(|e| format!("Serial write failed: {e}"))?;
    let _ = port.flush();
    Ok(())
}
