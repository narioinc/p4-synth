use serde::{Deserialize, Serialize};
use serialport::{SerialPortInfo, SerialPortType};
use std::io::Read;
use std::time::{Duration, Instant};

use crate::chip::TargetChip;

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct DetectedDevice {
    pub port: String,
    pub vid: Option<u16>,
    pub pid: Option<u16>,
    pub product: String,
    pub manufacturer: String,
    pub serial_number: String,
    pub likely_chip: TargetChip,
    pub likely_p4_synth: bool,
    pub health_hint: String,
    pub appears_stuck: bool,
}

pub fn classify_usb(vid: u16, pid: u16, product: &str) -> (TargetChip, bool) {
    let prod_low = product.to_lowercase();
    match (vid, pid) {
        // Waveshare ESP32-P4-WIFI6-DEV-KIT CH343 USB-UART bridge
        (0x1A86, 0x55D3) | (0x1A86, 0x7523) => (TargetChip::Esp32P4, true),
        // Espressif Native USB-Serial/JTAG (ESP32-P4 or ESP32-C6)
        (0x303A, 0x1001) => {
            if prod_low.contains("c6") {
                (TargetChip::Esp32C6, true)
            } else {
                (TargetChip::Esp32P4, true)
            }
        }
        // Silicon Labs CP210x / FTDI often used on dev boards
        (0x10C4, 0xEA60) | (0x0403, 0x6001) => (TargetChip::Unknown, true),
        _ => (TargetChip::Unknown, false),
    }
}

/// Enumerate all connected serial ports and highlight P4-1 Synth USB devices.
pub fn scan_ports() -> Vec<DetectedDevice> {
    let ports: Vec<SerialPortInfo> = serialport::available_ports().unwrap_or_default();
    let mut out = Vec::new();

    for p in ports {
        match p.port_type {
            SerialPortType::UsbPort(u) => {
                let prod = u.product.clone().unwrap_or_default();
                let mfg = u.manufacturer.clone().unwrap_or_default();
                let sn = u.serial_number.clone().unwrap_or_default();
                let (likely_chip, likely_p4_synth) = classify_usb(u.vid, u.pid, &prod);
                out.push(DetectedDevice {
                    port: p.port_name,
                    vid: Some(u.vid),
                    pid: Some(u.pid),
                    product: if prod.is_empty() { "USB Serial Device".into() } else { prod },
                    manufacturer: mfg,
                    serial_number: sn,
                    likely_chip,
                    likely_p4_synth,
                    health_hint: if likely_p4_synth {
                        "Ready to inspect".into()
                    } else {
                        "Other USB serial".into()
                    },
                    appears_stuck: false,
                });
            }
            _ => {}
        }
    }

    // Sort likely P4-1 Synth ports first
    out.sort_by(|a, b| b.likely_p4_synth.cmp(&a.likely_p4_synth).then(a.port.cmp(&b.port)));
    out
}

/// Passively listen on a serial port for `listen_ms` without toggling DTR/RTS to detect
/// crash loops, Guru Meditations, assertion failures, or healthy running logs.
pub fn passive_health_check(port_name: &str, listen_ms: u64) -> (bool, String, String) {
    let Ok(mut port) = serialport::new(port_name, 115_200)
        .timeout(Duration::from_millis(80))
        .open()
    else {
        return (false, "Could not open port (busy or permissions)".into(), String::new());
    };

    let start = Instant::now();
    let mut buf = Vec::new();
    let mut chunk = [0u8; 512];
    while start.elapsed() < Duration::from_millis(listen_ms) {
        if let Ok(n) = port.read(&mut chunk) {
            if n > 0 {
                buf.extend_from_slice(&chunk[..n]);
                if buf.len() > 8192 {
                    break;
                }
            }
        }
    }

    let text = String::from_utf8_lossy(&buf).to_string();
    let (stuck, hint) = analyze_serial_log(&text);
    (stuck, hint, text)
}

/// Analyze captured serial log output for crash loops, corrupt images, WDT timeouts, or healthy P4-1 logs.
pub fn analyze_serial_log(text: &str) -> (bool, String) {
    let low = text.to_lowercase();
    if low.contains("guru meditation") || low.contains("assert failed") || low.contains("abort() was called") {
        return (true, "Crash loop detected (Guru Meditation / assert) — Recovery recommended".into());
    }
    if low.contains("invalid header") || low.contains("no bootable app") {
        return (true, "Corrupt firmware / invalid header — Recovery recommended".into());
    }
    if low.contains("task_wdt") {
        return (true, "Watchdog timeout detected — Firmware may be stalled".into());
    }
    if text.contains("p4_nova") || text.contains("p4_sdio_link") || text.contains("p4synth") {
        return (false, "Healthy P4-1 Synth firmware running".into());
    }
    (false, "Connected (idle serial)".into())
}
