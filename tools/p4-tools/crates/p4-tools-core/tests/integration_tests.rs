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

#[test]
fn wav_prep_resamples_trims_and_normalizes_cleanly() {
    use p4_tools_core::wav_prep::{encode_wav_16, preprocess_wav_bytes, validate_sf2_bytes, WavPrepOptions};

    // Synthesize a 44.1 kHz quiet sine with leading/trailing silence + DC offset
    let mut pcm = vec![0.0f32; 4410];
    for i in 441..3969 {
        let t = (i as f32) / 44100.0;
        pcm[i] = 0.05 + 0.20 * (2.0 * std::f32::consts::PI * 440.0 * t).sin();
    }
    let raw_wav = encode_wav_16(44_100, &[pcm]);
    let opts = WavPrepOptions::default();
    let (out_wav, rep) = preprocess_wav_bytes(&raw_wav, &opts).expect("preprocess_wav_bytes failed");

    assert_eq!(rep.orig_sr, 44_100);
    assert_eq!(rep.out_sr, 48_000);
    assert!(rep.trimmed_frames >= 800, "expected leading/trailing silence trimmed");
    assert!(rep.peak_after > 0.90 && rep.peak_after <= 0.96);
    assert_eq!(rep.preview_peaks.len(), 128);
    assert!(out_wav.len() > 44 && &out_wav[0..4] == b"RIFF" && &out_wav[8..12] == b"WAVE");

    // SF2 header validation
    assert!(validate_sf2_bytes(b"RIFF\x00\x00\x00\x00sfbk").is_ok());
    assert!(validate_sf2_bytes(b"RIFF\x00\x00\x00\x00WAVE").is_err());
}

#[test]
fn osc_bridge_encodes_4byte_aligned_osc_packets() {
    use p4_tools_core::osc_bridge::{encode_osc_float, encode_osc_int};

    let pf = encode_osc_float("/p4/note/60", 0.75);
    assert_eq!(pf.len() % 4, 0);
    assert!(pf.starts_with(b"/p4/note/60\0"));
    assert_eq!(&pf[pf.len() - 8..pf.len() - 4], b",f\0\0");
    let v = f32::from_be_bytes(pf[pf.len() - 4..].try_into().unwrap());
    assert!((v - 0.75).abs() < 1e-6);

    let pi = encode_osc_int("/p4/bpm", 128);
    assert_eq!(pi.len() % 4, 0);
    assert_eq!(&pi[pi.len() - 8..pi.len() - 4], b",i\0\0");
    let iv = i32::from_be_bytes(pi[pi.len() - 4..].try_into().unwrap());
    assert_eq!(iv, 128);
}
