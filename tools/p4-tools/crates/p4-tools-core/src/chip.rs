use serde::{Deserialize, Serialize};
use sha2::{Digest, Sha256};

/// Target ESP32 chip on the P4-1 Synth board.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
#[serde(rename_all = "lowercase")]
pub enum TargetChip {
    Esp32P4,
    Esp32C6,
    Unknown,
}

impl TargetChip {
    pub fn from_esp_image_chip_id(id: u16) -> Self {
        match id {
            0x0012 => Self::Esp32P4,
            0x000D => Self::Esp32C6,
            _ => Self::Unknown,
        }
    }

    pub fn display_name(&self) -> &'static str {
        match self {
            Self::Esp32P4 => "ESP32-P4 (Main Synth)",
            Self::Esp32C6 => "ESP32-C6 (Wi-Fi / WebUI Radio)",
            Self::Unknown => "Unknown ESP32",
        }
    }

    pub fn flash_size_bytes(&self) -> u32 {
        match self {
            Self::Esp32P4 => 16 * 1024 * 1024,
            Self::Esp32C6 => 8 * 1024 * 1024,
            Self::Unknown => 4 * 1024 * 1024,
        }
    }

    pub fn bootloader_offset(&self) -> u32 {
        match self {
            Self::Esp32P4 => 0x2000,
            Self::Esp32C6 => 0x0000,
            Self::Unknown => 0x0000,
        }
    }

    pub fn otadata_region(&self) -> (u32, u32) {
        match self {
            Self::Esp32P4 => (0x0000_F000, 0x0000_2000),
            Self::Esp32C6 => (0x0001_9000, 0x0000_2000),
            Self::Unknown => (0x0000_F000, 0x0000_2000),
        }
    }
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct PartitionEntry {
    pub name: String,
    pub ptype: String,
    pub subtype: String,
    pub offset: u32,
    pub size: u32,
    pub role: String,
}

/// Canonical P4-1 Synth 16 MB ESP32-P4 partition layout (`firmware/p4-base/partitions.csv`).
pub fn p4_partition_table() -> Vec<PartitionEntry> {
    vec![
        PartitionEntry { name: "nvs".into(),       ptype: "data".into(), subtype: "nvs".into(),    offset: 0x0000_9000, size: 0x0000_6000, role: "Settings & Calibration".into() },
        PartitionEntry { name: "otadata".into(),   ptype: "data".into(), subtype: "ota".into(),    offset: 0x0000_F000, size: 0x0000_2000, role: "Active Boot Slot Pointer".into() },
        PartitionEntry { name: "phy_init".into(),  ptype: "data".into(), subtype: "phy".into(),    offset: 0x0001_1000, size: 0x0000_1000, role: "RF Calibration".into() },
        PartitionEntry { name: "ota_0".into(),     ptype: "app".into(),  subtype: "ota_0".into(),  offset: 0x0002_0000, size: 0x0030_0000, role: "Primary Synth Slot (Factory / P4-NOVA)".into() },
        PartitionEntry { name: "ota_1".into(),     ptype: "app".into(),  subtype: "ota_1".into(),  offset: 0x0032_0000, size: 0x0030_0000, role: "Synth Slot 1".into() },
        PartitionEntry { name: "ota_2".into(),     ptype: "app".into(),  subtype: "ota_2".into(),  offset: 0x0062_0000, size: 0x0030_0000, role: "Synth Slot 2".into() },
        PartitionEntry { name: "presets".into(),   ptype: "data".into(), subtype: "spiffs".into(), offset: 0x0092_0000, size: 0x0020_0000, role: "User Presets & Patches (2 MB)".into() },
        PartitionEntry { name: "fm1_stor".into(),  ptype: "data".into(), subtype: "0x99".into(),   offset: 0x00B2_0000, size: 0x0010_0000, role: "Layer 2 FM-1 Virtual NOR Flash (1 MB)".into() },
        PartitionEntry { name: "sd_slot_a".into(), ptype: "app".into(),  subtype: "ota_3".into(),  offset: 0x00C2_0000, size: 0x001F_0000, role: "Hidden microSD Staging Slot A".into() },
        PartitionEntry { name: "sd_slot_b".into(), ptype: "app".into(),  subtype: "ota_4".into(),  offset: 0x00E1_0000, size: 0x001F_0000, role: "Hidden microSD Staging Slot B".into() },
    ]
}

/// Canonical P4-1 Synth 8 MB ESP32-C6 partition layout (`firmware/c6-radio/partitions.csv`).
pub fn c6_partition_table() -> Vec<PartitionEntry> {
    vec![
        PartitionEntry { name: "nvs".into(),      ptype: "data".into(), subtype: "nvs".into(),    offset: 0x0000_9000, size: 0x0001_0000, role: "Wi-Fi Credentials & Radio Config".into() },
        PartitionEntry { name: "otadata".into(),  ptype: "data".into(), subtype: "ota".into(),    offset: 0x0001_9000, size: 0x0000_2000, role: "Active Radio Slot Pointer".into() },
        PartitionEntry { name: "phy_init".into(), ptype: "data".into(), subtype: "phy".into(),    offset: 0x0001_B000, size: 0x0000_1000, role: "Wi-Fi / BLE PHY Calibration".into() },
        PartitionEntry { name: "ota_0".into(),    ptype: "app".into(),  subtype: "ota_0".into(),  offset: 0x0002_0000, size: 0x0028_0000, role: "C6 Radio & WebUI Firmware Slot 0".into() },
        PartitionEntry { name: "ota_1".into(),    ptype: "app".into(),  subtype: "ota_1".into(),  offset: 0x002A_0000, size: 0x0028_0000, role: "C6 Radio & WebUI Firmware Slot 1".into() },
        PartitionEntry { name: "webui".into(),    ptype: "data".into(), subtype: "spiffs".into(), offset: 0x0052_0000, size: 0x002E_0000, role: "WebUI Asset Storage".into() },
    ]
}

pub fn slot_offset(chip: TargetChip, slot_name: &str) -> Option<u32> {
    let table = match chip {
        TargetChip::Esp32P4 => p4_partition_table(),
        TargetChip::Esp32C6 => c6_partition_table(),
        TargetChip::Unknown => return None,
    };
    table.into_iter().find(|p| p.name == slot_name).map(|p| p.offset)
}

/// Parsed ESP-IDF application binary header (`esp_image_header_t` + `esp_app_desc_t`).
#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct FirmwareImageInfo {
    pub valid: bool,
    pub chip: TargetChip,
    pub chip_id_raw: u16,
    pub project_name: String,
    pub version: String,
    pub compile_date: String,
    pub compile_time: String,
    pub idf_version: String,
    pub size_bytes: usize,
    pub sha256: String,
}

fn read_cstr(slice: &[u8]) -> String {
    let end = slice.iter().position(|&b| b == 0).unwrap_or(slice.len());
    String::from_utf8_lossy(&slice[..end]).trim().to_string()
}

/// Inspect a raw ESP-IDF `.bin` image to identify target chip, app name, version, and SHA-256.
/// Prevents flashing a C6 firmware onto P4 or vice versa.
pub fn inspect_firmware_binary(data: &[u8]) -> FirmwareImageInfo {
    let mut hasher = Sha256::new();
    hasher.update(data);
    let sha256 = hex::encode(hasher.finalize());

    let invalid = FirmwareImageInfo {
        valid: false,
        chip: TargetChip::Unknown,
        chip_id_raw: 0,
        project_name: String::new(),
        version: String::new(),
        compile_date: String::new(),
        compile_time: String::new(),
        idf_version: String::new(),
        size_bytes: data.len(),
        sha256: sha256.clone(),
    };

    // esp_image_header_t (24 bytes) + esp_image_segment_header_t (8 bytes) + esp_app_desc_t (256 bytes) = 288 bytes
    if data.len() < 288 || data[0] != 0xE9 {
        return invalid;
    }

    let chip_id_raw = u16::from_le_bytes([data[12], data[13]]);
    let chip = TargetChip::from_esp_image_chip_id(chip_id_raw);

    let desc = &data[32..288];
    let magic = u32::from_le_bytes([desc[0], desc[1], desc[2], desc[3]]);
    if magic != 0xABCD_5432 {
        return FirmwareImageInfo { chip, chip_id_raw, ..invalid };
    }

    let version = read_cstr(&desc[16..48]);
    let project_name = read_cstr(&desc[48..80]);
    let compile_time = read_cstr(&desc[80..96]);
    let compile_date = read_cstr(&desc[96..112]);
    let idf_version = read_cstr(&desc[112..144]);

    FirmwareImageInfo {
        valid: true,
        chip,
        chip_id_raw,
        project_name,
        version,
        compile_date,
        compile_time,
        idf_version,
        size_bytes: data.len(),
        sha256,
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn parses_valid_p4_app_desc() {
        let mut buf = vec![0u8; 320];
        buf[0] = 0xE9;
        buf[12..14].copy_from_slice(&0x0012u16.to_le_bytes()); // ESP32-P4
        buf[32..36].copy_from_slice(&0xABCD_5432u32.to_le_bytes());
        buf[48..54].copy_from_slice(b"v0.2.0");
        buf[80..93].copy_from_slice(b"p4_synth_base");
        let info = inspect_firmware_binary(&buf);
        assert!(info.valid);
        assert_eq!(info.chip, TargetChip::Esp32P4);
        assert_eq!(info.project_name, "p4_synth_base");
        assert_eq!(info.version, "v0.2.0");
    }
}
