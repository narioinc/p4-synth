use chrono::Utc;
use espflash::connection::reset::{ResetAfterOperation, ResetBeforeOperation};
use espflash::flasher::{Flasher, ProgressCallbacks};
use espflash::targets::Chip;
use serde::{Deserialize, Serialize};
use sha2::{Digest, Sha256};
use std::fs::File;
use std::io::Write;
use std::path::{Path, PathBuf};
use zip::write::SimpleFileOptions;
use zip::ZipWriter;

use crate::chip::{
    c6_partition_table, inspect_firmware_binary, p4_partition_table, slot_offset, TargetChip,
};
use crate::nvs::{parse_nvs_partition, NvsSummary};

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct ChipProbeInfo {
    pub port: String,
    pub chip: TargetChip,
    pub chip_name: String,
    pub revision: String,
    pub crystal_freq: String,
    pub flash_size_bytes: u32,
    pub mac_address: String,
    pub features: Vec<String>,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct FlashProgressEvent {
    pub stage: String,
    pub current: usize,
    pub total: usize,
    pub pct: f32,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct BackupManifest {
    pub created_at: String,
    pub chip: TargetChip,
    pub mac_address: String,
    pub full_flash: bool,
    pub partitions: Vec<BackupPartitionMeta>,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct BackupPartitionMeta {
    pub name: String,
    pub offset: u32,
    pub size: u32,
    pub filename: String,
    pub sha256: String,
}

struct ClosureProgress<F: FnMut(FlashProgressEvent)> {
    stage: String,
    total: usize,
    cb: F,
}

impl<F: FnMut(FlashProgressEvent)> ProgressCallbacks for ClosureProgress<F> {
    fn init(&mut self, _addr: u32, total: usize) {
        self.total = total.max(1);
        (self.cb)(FlashProgressEvent {
            stage: self.stage.clone(),
            current: 0,
            total: self.total,
            pct: 0.0,
        });
    }

    fn update(&mut self, current: usize) {
        let pct = (current as f32 / self.total as f32 * 100.0).min(100.0);
        (self.cb)(FlashProgressEvent {
            stage: self.stage.clone(),
            current,
            total: self.total,
            pct,
        });
    }

    fn finish(&mut self) {
        (self.cb)(FlashProgressEvent {
            stage: self.stage.clone(),
            current: self.total,
            total: self.total,
            pct: 100.0,
        });
    }
}

fn map_esp_chip(c: Chip) -> TargetChip {
    match c {
        Chip::Esp32p4 => TargetChip::Esp32P4,
        Chip::Esp32c6 => TargetChip::Esp32C6,
        _ => TargetChip::Unknown,
    }
}

fn connect_flasher(port_name: &str, baud: u32) -> Result<Flasher, String> {
    let ports = serialport::available_ports().map_err(|e| format!("Port enumeration failed: {e}"))?;
    let port_info = ports
        .into_iter()
        .find(|p| p.port_name == port_name)
        .ok_or_else(|| format!("Serial port '{port_name}' not found"))?;

    let usb_info = match port_info.port_type {
        serialport::SerialPortType::UsbPort(u) => u,
        _ => serialport::UsbPortInfo {
            vid: 0,
            pid: 0,
            serial_number: None,
            manufacturer: None,
            product: None,
        },
    };

    let serial = serialport::new(port_name, 115_200)
        .timeout(std::time::Duration::from_secs(3))
        .open_native()
        .map_err(|e| format!("Failed to open {port_name}: {e}"))?;

    Flasher::connect(
        serial,
        usb_info,
        Some(baud),
        true,
        true,
        true,
        None,
        ResetAfterOperation::HardReset,
        ResetBeforeOperation::DefaultReset,
    )
    .map_err(|e| format!("ROM bootloader sync failed on {port_name}: {e} (Try holding BOOT, tapping RESET, then releasing BOOT)"))
}

/// Probe chip identity, MAC address, revision, and flash size via ROM bootloader.
pub fn probe_chip(port_name: &str) -> Result<ChipProbeInfo, String> {
    let mut flasher = connect_flasher(port_name, 460_800)?;
    let info = flasher
        .device_info()
        .map_err(|e| format!("Failed to read device info: {e}"))?;

    let chip = map_esp_chip(info.chip);
    let rev = info
        .revision
        .map(|(maj, min)| format!("v{maj}.{min}"))
        .unwrap_or_else(|| "unknown".into());
    let mac = info.mac_address;
    let flash_size_bytes = info.flash_size.size();

    Ok(ChipProbeInfo {
        port: port_name.to_string(),
        chip,
        chip_name: chip.display_name().to_string(),
        revision: rev,
        crystal_freq: format!("{:?}", info.crystal_frequency),
        flash_size_bytes,
        mac_address: mac,
        features: info.features,
    })
}

/// Flash a single `.bin` firmware image to a named slot (e.g. `ota_0`, `ota_1`, `ota_2`, `sd_slot_a`)
/// or explicit hex offset, with automatic chip-ID mismatch protection.
pub fn flash_binary<F: FnMut(FlashProgressEvent)>(
    port_name: &str,
    bin_path: &Path,
    slot_or_offset: &str,
    baud: u32,
    mut on_progress: F,
) -> Result<String, String> {
    let data = std::fs::read(bin_path).map_err(|e| format!("Cannot read {}: {e}", bin_path.display()))?;
    let img_info = inspect_firmware_binary(&data);

    on_progress(FlashProgressEvent {
        stage: "Connecting to ROM bootloader...".into(),
        current: 0,
        total: 100,
        pct: 2.0,
    });

    let mut flasher = connect_flasher(port_name, baud)?;
    let detected = map_esp_chip(flasher.chip());

    // Safety guard: never flash C6 firmware onto P4 or vice versa
    if img_info.valid && img_info.chip != TargetChip::Unknown && detected != TargetChip::Unknown && img_info.chip != detected {
        return Err(format!(
            "Chip mismatch blocked! Binary '{}' is built for {}, but connected board is {}.",
            img_info.project_name,
            img_info.chip.display_name(),
            detected.display_name()
        ));
    }

    let offset = if let Some(hex) = slot_or_offset.strip_prefix("0x").or_else(|| slot_or_offset.strip_prefix("0X")) {
        u32::from_str_radix(hex, 16).map_err(|_| format!("Invalid hex offset '{slot_or_offset}'"))?
    } else {
        slot_offset(detected, slot_or_offset)
            .ok_or_else(|| format!("Unknown slot '{slot_or_offset}' for {}", detected.display_name()))?
    };

    let mut cb = ClosureProgress {
        stage: format!("Flashing {} @ 0x{offset:X}", img_info.project_name),
        total: data.len(),
        cb: on_progress,
    };

    flasher
        .write_bin_to_flash(offset, &data, Some(&mut cb))
        .map_err(|e| format!("Flash write failed @ 0x{offset:X}: {e}"))?;

    Ok(format!(
        "Flashed {} ({} KB) to {} @ 0x{:X} (SHA-256: {}...)",
        if img_info.project_name.is_empty() { bin_path.display().to_string() } else { img_info.project_name },
        data.len() / 1024,
        detected.display_name(),
        offset,
        &img_info.sha256[..12]
    ))
}

/// Soft Recovery: erases ONLY `otadata` (`0xF000` on P4, `0x19000` on C6) so the ROM bootloader
/// reverts cleanly to factory `ota_0` while preserving user presets, NVS, and `fm1_stor`!
pub fn soft_recover_otadata(port_name: &str) -> Result<String, String> {
    let mut flasher = connect_flasher(port_name, 460_800)?;
    let detected = map_esp_chip(flasher.chip());
    let (off, sz) = detected.otadata_region();

    flasher
        .erase_region(off, sz)
        .map_err(|e| format!("Failed to erase otadata @ 0x{off:X}: {e}"))?;

    Ok(format!(
        "Soft recovery complete on {}! Erased otadata (0x{:X}, {} KB) — board will boot into ota_0 while preserving NVS & presets.",
        detected.display_name(),
        off,
        sz / 1024
    ))
}

fn read_flash_bytes(flasher: &mut Flasher, offset: u32, size: u32, tag: &str) -> Result<Vec<u8>, String> {
    let tmp: PathBuf = std::env::temp_dir().join(format!("p4tools_{tag}_{offset:x}.bin"));
    let _ = std::fs::remove_file(&tmp);
    flasher
        .read_flash(offset, size, 0x1000, 1, tmp.clone())
        .map_err(|e| format!("Failed to read flash {tag} @ 0x{offset:X}: {e}"))?;
    let bytes = std::fs::read(&tmp).map_err(|e| format!("Failed reading temp dump: {e}"))?;
    let _ = std::fs::remove_file(&tmp);
    Ok(bytes)
}

/// Offline NVS health inspector: reads raw NVS partition via ROM stub and parses used/free entries.
pub fn inspect_nvs_offline(port_name: &str) -> Result<NvsSummary, String> {
    let mut flasher = connect_flasher(port_name, 460_800)?;
    let detected = map_esp_chip(flasher.chip());
    let (off, sz) = match detected {
        TargetChip::Esp32P4 => (0x0000_9000u32, 0x0000_6000u32),
        TargetChip::Esp32C6 => (0x0000_9000u32, 0x0001_0000u32),
        TargetChip::Unknown => (0x0000_9000u32, 0x0000_6000u32),
    };
    let raw = read_flash_bytes(&mut flasher, off, sz, "nvs")?;
    Ok(parse_nvs_partition(&raw))
}

/// Back up board firmware & data partitions into a timestamped `.p4bak` ZIP archive with SHA-256 manifest.
pub fn backup_to_archive<F: FnMut(FlashProgressEvent)>(
    port_name: &str,
    out_zip_path: &Path,
    full_flash: bool,
    mut on_progress: F,
) -> Result<BackupManifest, String> {
    on_progress(FlashProgressEvent {
        stage: "Connecting for flash backup...".into(),
        current: 0,
        total: 100,
        pct: 1.0,
    });

    let mut flasher = connect_flasher(port_name, 460_800)?;
    let info = flasher
        .device_info()
        .map_err(|e| format!("device_info failed: {e}"))?;
    let detected = map_esp_chip(info.chip);
    let mac = info.mac_address;

    let targets: Vec<(String, u32, u32)> = if full_flash {
        vec![("full_flash".into(), 0x0, detected.flash_size_bytes())]
    } else {
        match detected {
            TargetChip::Esp32P4 => p4_partition_table()
                .into_iter()
                .filter(|p| matches!(p.name.as_str(), "nvs" | "otadata" | "ota_0" | "presets" | "fm1_stor"))
                .map(|p| (p.name, p.offset, p.size))
                .collect(),
            TargetChip::Esp32C6 => c6_partition_table()
                .into_iter()
                .filter(|p| matches!(p.name.as_str(), "nvs" | "otadata" | "ota_0"))
                .map(|p| (p.name, p.offset, p.size))
                .collect(),
            TargetChip::Unknown => vec![("ota_0".into(), 0x20000, 0x200000)],
        }
    };

    let file = File::create(out_zip_path).map_err(|e| format!("Cannot create {}: {e}", out_zip_path.display()))?;
    let mut zip = ZipWriter::new(file);
    let opts = SimpleFileOptions::default().compression_method(zip::CompressionMethod::Deflated);

    let total_bytes: usize = targets.iter().map(|t| t.2 as usize).sum();
    let mut done_bytes = 0usize;
    let mut metas = Vec::new();

    for (name, offset, size) in targets {
        on_progress(FlashProgressEvent {
            stage: format!("Reading {name} ({} KB @ 0x{offset:X})...", size / 1024),
            current: done_bytes,
            total: total_bytes.max(1),
            pct: (done_bytes as f32 / total_bytes.max(1) as f32) * 100.0,
        });

        let buf = read_flash_bytes(&mut flasher, offset, size, &name)?;

        let mut hasher = Sha256::new();
        hasher.update(&buf);
        let sha256 = hex::encode(hasher.finalize());
        let fname = format!("{name}.bin");

        zip.start_file(&fname, opts).map_err(|e| format!("ZIP write error: {e}"))?;
        zip.write_all(&buf).map_err(|e| format!("ZIP write error: {e}"))?;

        metas.push(BackupPartitionMeta {
            name,
            offset,
            size,
            filename: fname,
            sha256,
        });
        done_bytes += size as usize;
    }

    let manifest = BackupManifest {
        created_at: Utc::now().to_rfc3339(),
        chip: detected,
        mac_address: mac,
        full_flash,
        partitions: metas,
    };

    zip.start_file("manifest.json", opts)
        .map_err(|e| format!("ZIP manifest error: {e}"))?;
    let mjson = serde_json::to_string_pretty(&manifest).unwrap_or_default();
    zip.write_all(mjson.as_bytes())
        .map_err(|e| format!("ZIP manifest write error: {e}"))?;
    zip.finish().map_err(|e| format!("ZIP finish error: {e}"))?;

    on_progress(FlashProgressEvent {
        stage: "Backup complete!".into(),
        current: total_bytes,
        total: total_bytes.max(1),
        pct: 100.0,
    });

    Ok(manifest)
}
