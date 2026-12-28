use serde::{Deserialize, Serialize};

/// Summary of an ESP-IDF NVS partition parsed directly from raw flash bytes (no running firmware needed).
#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct NvsSummary {
    pub total_pages: usize,
    pub active_pages: usize,
    pub full_pages: usize,
    pub empty_pages: usize,
    pub total_entries: usize,
    pub used_entries: usize,
    pub free_entries: usize,
    pub namespaces: Vec<String>,
}

const NVS_PAGE_SIZE: usize = 4096;
const NVS_ENTRIES_PER_PAGE: usize = 126;

/// Parse a raw ESP-IDF NVS partition dump (`0x9000`) to compute exact entry usage and namespaces.
pub fn parse_nvs_partition(raw: &[u8]) -> NvsSummary {
    let total_pages = raw.len() / NVS_PAGE_SIZE;
    let mut active_pages = 0usize;
    let mut full_pages = 0usize;
    let mut empty_pages = 0usize;
    let mut used_entries = 0usize;
    let mut namespaces = Vec::new();

    for page_idx in 0..total_pages {
        let page = &raw[page_idx * NVS_PAGE_SIZE..(page_idx + 1) * NVS_PAGE_SIZE];
        let state = u32::from_le_bytes([page[0], page[1], page[2], page[3]]);
        match state {
            0xFFFF_FFFF => {
                empty_pages += 1;
                continue;
            }
            0xFFFF_FFFE => active_pages += 1,
            0xFFFF_FFFC => full_pages += 1,
            _ => continue, // freeing / corrupt
        }

        // Entry state bitmap sits at bytes 32..64 (2 bits per entry: 0b10 = written, 0b11 = empty, 0b00 = erased)
        let bitmap = &page[32..64];
        for i in 0..NVS_ENTRIES_PER_PAGE {
            let byte = bitmap[i / 4];
            let bits = (byte >> ((i % 4) * 2)) & 0x03;
            if bits == 0x02 {
                used_entries += 1;
                // Entry table starts at byte 64, 32 bytes per entry. Namespace definitions have ns_index == 0 and datatype == 0x01.
                let ent = &page[64 + i * 32..64 + (i + 1) * 32];
                if ent[0] == 0 && ent[1] == 0x01 {
                    let key_slice = &ent[8..24];
                    let end = key_slice.iter().position(|&b| b == 0).unwrap_or(key_slice.len());
                    let ns = String::from_utf8_lossy(&key_slice[..end]).trim().to_string();
                    if !ns.is_empty() && !namespaces.contains(&ns) {
                        namespaces.push(ns);
                    }
                }
            }
        }
    }

    // Reserve 1 page for NVS compaction overhead (matching ESP-IDF nvs_get_stats)
    let usable_pages = total_pages.saturating_sub(1);
    let total_entries = usable_pages * NVS_ENTRIES_PER_PAGE;
    let free_entries = total_entries.saturating_sub(used_entries);

    NvsSummary {
        total_pages,
        active_pages,
        full_pages,
        empty_pages,
        total_entries,
        used_entries,
        free_entries,
        namespaces,
    }
}
