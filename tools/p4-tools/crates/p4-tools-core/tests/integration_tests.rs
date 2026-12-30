use p4_tools_core::chip::{
    c6_partition_table, inspect_firmware_binary, p4_partition_table, slot_offset, TargetChip,
};

#[test]
fn p4_partitions_are_sorted_non_overlapping_and_within_16mb() {
    let table = p4_partition_table();
    assert!(table.len() >= 10);
    let mut prev_end = 0u32;
    for p in &table {
        assert!(p.size > 0, "partition {} has zero size", p.name);
        assert!(
            p.offset >= prev_end,
            "partition {} overlaps previous end 0x{:X} (offset 0x{:X})",
            p.name,
            prev_end,
            p.offset
        );
        prev_end = p.offset + p.size;
        assert!(
            prev_end <= TargetChip::Esp32P4.flash_size_bytes(),
            "partition {} exceeds 16 MB flash",
            p.name
        );
    }
    assert_eq!(slot_offset(TargetChip::Esp32P4, "ota_0"), Some(0x0002_0000));
    assert_eq!(slot_offset(TargetChip::Esp32P4, "sd_slot_a"), Some(0x00C2_0000));
    assert_eq!(slot_offset(TargetChip::Esp32P4, "sd_slot_b"), Some(0x00E1_0000));
    assert_eq!(slot_offset(TargetChip::Esp32P4, "nonexistent"), None);
}

#[test]
fn c6_partitions_are_sorted_non_overlapping_and_within_8mb() {
    let table = c6_partition_table();
    assert!(table.len() >= 6);
    let mut prev_end = 0u32;
    for p in &table {
        assert!(p.size > 0);
        assert!(p.offset >= prev_end);
        prev_end = p.offset + p.size;
        assert!(prev_end <= TargetChip::Esp32C6.flash_size_bytes());
    }
    assert_eq!(slot_offset(TargetChip::Esp32C6, "ota_0"), Some(0x0002_0000));
}

#[test]
fn inspect_firmware_binary_handles_c6_and_invalid_inputs() {
    // Truncated / garbage data must fail safely
    assert!(!inspect_firmware_binary(&[]).valid);
    assert!(!inspect_firmware_binary(&[0xE9; 64]).valid);

    // Valid C6 image header
    let mut buf = vec![0u8; 320];
    buf[0] = 0xE9;
    buf[12..14].copy_from_slice(&0x000Du16.to_le_bytes()); // ESP32-C6
    buf[32..36].copy_from_slice(&0xABCD_5432u32.to_le_bytes());
    buf[48..54].copy_from_slice(b"v0.3.0");
    buf[80..97].copy_from_slice(b"p4_synth_c6_radio");
    buf[144..150].copy_from_slice(b"v6.1.1");

    let info = inspect_firmware_binary(&buf);
    assert!(info.valid);
    assert_eq!(info.chip, TargetChip::Esp32C6);
    assert_eq!(info.project_name, "p4_synth_c6_radio");
    assert_eq!(info.version, "v0.3.0");
    assert_eq!(info.idf_version, "v6.1.1");
    assert_eq!(info.sha256.len(), 64);

    // Corrupted app_desc magic must be rejected
    buf[32] = 0x00;
    let bad = inspect_firmware_binary(&buf);
    assert!(!bad.valid);
    assert_eq!(bad.chip, TargetChip::Esp32C6);
}
