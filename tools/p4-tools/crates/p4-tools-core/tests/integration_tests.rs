use std::io::{Read, Write};
use std::net::{TcpListener, UdpSocket};
use std::thread;
use std::time::Duration;

use p4_tools_core::chip::{
    c6_partition_table, inspect_firmware_binary, p4_partition_table, slot_offset, TargetChip,
};
use p4_tools_core::detect::{analyze_serial_log, classify_usb};
use p4_tools_core::nvs::parse_nvs_partition;
use p4_tools_core::osc_bridge::{
    encode_osc_float, encode_osc_int, send_osc_ctrl, send_osc_float, send_osc_note,
    DEFAULT_OSC_PORT,
};
use p4_tools_core::releases::{
    install_release_asset_wifi, list_device_firmwares, parse_synth_release_json,
    upload_bytes_to_synth, DeviceSdFirmware,
};
use p4_tools_core::wav_prep::{
    decode_wav, encode_wav_16, preprocess_wav_bytes, preprocess_wav_file, validate_sf2_bytes,
    WavPrepOptions,
};

// ---------------------------------------------------------------------------
// 1. Chip & Partition Table Tests
// ---------------------------------------------------------------------------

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
    assert_eq!(slot_offset(TargetChip::Unknown, "ota_0"), None);
}

#[test]
fn inspect_firmware_binary_handles_p4_c6_and_invalid_inputs() {
    // Truncated / garbage data must fail safely
    assert!(!inspect_firmware_binary(&[]).valid);
    assert!(!inspect_firmware_binary(&[0xE9; 64]).valid);
    assert!(!inspect_firmware_binary(&vec![0x00; 320]).valid);

    // Valid ESP32-P4 image header
    let mut p4_buf = vec![0u8; 320];
    p4_buf[0] = 0xE9;
    p4_buf[12..14].copy_from_slice(&0x0012u16.to_le_bytes()); // ESP32-P4
    p4_buf[32..36].copy_from_slice(&0xABCD_5432u32.to_le_bytes());
    p4_buf[48..54].copy_from_slice(b"v0.4.0");
    p4_buf[80..94].copy_from_slice(b"p4_guitarsynth");
    p4_buf[144..150].copy_from_slice(b"v6.1.1");

    let p4_info = inspect_firmware_binary(&p4_buf);
    assert!(p4_info.valid);
    assert_eq!(p4_info.chip, TargetChip::Esp32P4);
    assert_eq!(p4_info.project_name, "p4_guitarsynth");
    assert_eq!(p4_info.version, "v0.4.0");
    assert_eq!(p4_info.idf_version, "v6.1.1");
    assert_eq!(p4_info.size_bytes, 320);
    assert_eq!(p4_info.sha256.len(), 64);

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
    assert_ne!(info.sha256, p4_info.sha256);

    // Corrupted app_desc magic must be rejected
    buf[32] = 0x00;
    let bad = inspect_firmware_binary(&buf);
    assert!(!bad.valid);
    assert_eq!(bad.chip, TargetChip::Esp32C6);
}

// ---------------------------------------------------------------------------
// 2. NVS Partition Parser Tests
// ---------------------------------------------------------------------------

fn make_nvs_page(state: u32) -> Vec<u8> {
    let mut page = vec![0xFFu8; 4096];
    page[0..4].copy_from_slice(&state.to_le_bytes());
    page
}

fn set_nvs_entry_state(page: &mut [u8], idx: usize, bits: u8) {
    let byte_idx = 32 + idx / 4;
    let shift = (idx % 4) * 2;
    page[byte_idx] &= !(0x03 << shift);
    page[byte_idx] |= (bits & 0x03) << shift;
}

fn write_nvs_namespace(page: &mut [u8], idx: usize, ns_name: &str) {
    set_nvs_entry_state(page, idx, 0x02); // written
    let ent = &mut page[64 + idx * 32..64 + (idx + 1) * 32];
    ent.fill(0);
    ent[0] = 0; // ns_index == 0 -> namespace definition
    ent[1] = 0x01; // datatype U8
    let b = ns_name.as_bytes();
    let len = b.len().min(15);
    ent[8..8 + len].copy_from_slice(&b[..len]);
}

#[test]
fn nvs_parser_handles_empty_and_truncated_dumps() {
    let empty_summary = parse_nvs_partition(&[]);
    assert_eq!(empty_summary.total_pages, 0);
    assert_eq!(empty_summary.total_entries, 0);
    assert_eq!(empty_summary.used_entries, 0);
    assert!(empty_summary.namespaces.is_empty());

    let all_erased = vec![0xFFu8; 4096 * 4];
    let s = parse_nvs_partition(&all_erased);
    assert_eq!(s.total_pages, 4);
    assert_eq!(s.empty_pages, 4);
    assert_eq!(s.active_pages, 0);
    assert_eq!(s.full_pages, 0);
    assert_eq!(s.total_entries, 3 * 126); // 1 page reserved for compaction
    assert_eq!(s.free_entries, 3 * 126);
}

#[test]
fn nvs_parser_counts_pages_entries_and_deduplicates_namespaces() {
    let mut p0 = make_nvs_page(0xFFFF_FFFC); // full
    write_nvs_namespace(&mut p0, 0, "p4_hw_cal");
    write_nvs_namespace(&mut p0, 1, "wifi_cfg");
    set_nvs_entry_state(&mut p0, 2, 0x02); // regular written entry
    set_nvs_entry_state(&mut p0, 3, 0x00); // erased entry (must NOT count as used)

    let mut p1 = make_nvs_page(0xFFFF_FFFE); // active
    write_nvs_namespace(&mut p1, 0, "p4_hw_cal"); // duplicate namespace
    write_nvs_namespace(&mut p1, 1, "strata_rig");
    set_nvs_entry_state(&mut p1, 2, 0x02);

    let p2 = make_nvs_page(0xFFFF_FFFF); // empty
    let p3 = make_nvs_page(0xDEAD_BEEF); // corrupt/freeing (skipped)

    let mut raw = Vec::new();
    raw.extend_from_slice(&p0);
    raw.extend_from_slice(&p1);
    raw.extend_from_slice(&p2);
    raw.extend_from_slice(&p3);

    let s = parse_nvs_partition(&raw);
    assert_eq!(s.total_pages, 4);
    assert_eq!(s.full_pages, 1);
    assert_eq!(s.active_pages, 1);
    assert_eq!(s.empty_pages, 1);
    assert_eq!(s.used_entries, 6); // 3 on p0 + 3 on p1
    assert_eq!(s.total_entries, 3 * 126);
    assert_eq!(s.free_entries, 3 * 126 - 6);
    assert_eq!(s.namespaces, vec!["p4_hw_cal", "wifi_cfg", "strata_rig"]);
}

// ---------------------------------------------------------------------------
// 3. USB Device Classification & Serial Health Analysis Tests
// ---------------------------------------------------------------------------

#[test]
fn detect_classifies_p4_c6_bridges_and_unknown_usb_devices() {
    assert_eq!(classify_usb(0x1A86, 0x55D3, "USB Single Serial"), (TargetChip::Esp32P4, true));
    assert_eq!(classify_usb(0x1A86, 0x7523, "CH340"), (TargetChip::Esp32P4, true));
    assert_eq!(classify_usb(0x303A, 0x1001, "USB JTAG/serial debug unit"), (TargetChip::Esp32P4, true));
    assert_eq!(classify_usb(0x303A, 0x1001, "ESP32-C6 DevKit"), (TargetChip::Esp32C6, true));
    assert_eq!(classify_usb(0x10C4, 0xEA60, "CP2102"), (TargetChip::Unknown, true));
    assert_eq!(classify_usb(0x0403, 0x6001, "FT232R"), (TargetChip::Unknown, true));
    assert_eq!(classify_usb(0x4353, 0x4B4D, "SINCO SMC-PAD"), (TargetChip::Unknown, false));
}

#[test]
fn detect_analyzes_serial_logs_for_crashes_wdt_and_healthy_boots() {
    let (stuck, hint) = analyze_serial_log("Guru Meditation Error: Core 1 panic'ed (Load access fault)");
    assert!(stuck);
    assert!(hint.contains("Crash loop"));

    let (stuck, _) = analyze_serial_log("assert failed: xQueueGenericSend queue.c:832");
    assert!(stuck);

    let (stuck, hint) = analyze_serial_log("esp_image: invalid header: 0xffffffff");
    assert!(stuck);
    assert!(hint.contains("Corrupt firmware"));

    let (stuck, hint) = analyze_serial_log("E (12345) task_wdt: Task watchdog got triggered");
    assert!(stuck);
    assert!(hint.contains("Watchdog"));

    let (stuck, hint) = analyze_serial_log("I (500) p4_sdio_link: SDIO 4-bit ready\nI (520) p4_nova: booted");
    assert!(!stuck);
    assert!(hint.contains("Healthy"));

    let (stuck, hint) = analyze_serial_log("");
    assert!(!stuck);
    assert!(hint.contains("idle"));
}

// ---------------------------------------------------------------------------
// 4. WAV Preprocessing & SoundFont Validation Tests
// ---------------------------------------------------------------------------

#[test]
fn wav_prep_resamples_trims_and_normalizes_cleanly() {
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
    assert_eq!(rep.orig_channels, 1);
    assert_eq!(rep.out_channels, 1);
    assert!(rep.trimmed_frames >= 800, "expected leading/trailing silence trimmed");
    assert!(rep.peak_after > 0.90 && rep.peak_after <= 0.96);
    assert_eq!(rep.preview_peaks.len(), 128);
    assert!(out_wav.len() > 44 && &out_wav[0..4] == b"RIFF" && &out_wav[8..12] == b"WAVE");

    // Verify decoded output has near-zero DC offset
    let (dec_sr, dec_ch, dec_bits, dec_chs) = decode_wav(&out_wav).unwrap();
    assert_eq!(dec_sr, 48_000);
    assert_eq!(dec_ch, 1);
    assert_eq!(dec_bits, 16);
    let mean: f32 = dec_chs[0].iter().sum::<f32>() / dec_chs[0].len() as f32;
    assert!(mean.abs() < 0.01, "expected DC offset removed, got mean={mean}");

    // SF2 header validation
    assert!(validate_sf2_bytes(b"RIFF\x00\x00\x00\x00sfbk").is_ok());
    assert!(validate_sf2_bytes(b"RIFF\x00\x00\x00\x00WAVE").is_err());
    assert!(validate_sf2_bytes(b"short").is_err());
}

#[test]
fn wav_prep_handles_stereo_downmix_24bit_and_32bit_float_wavs() {
    // 1. Stereo -> Mono downmix
    let left: Vec<f32> = (0..480).map(|i| 0.5 * (i as f32 * 0.1).sin()).collect();
    let right: Vec<f32> = (0..480).map(|i| 0.3 * (i as f32 * 0.1).sin()).collect();
    let stereo_wav = encode_wav_16(48_000, &[left, right]);
    let opts = WavPrepOptions {
        mono_downmix: true,
        trim_silence: false,
        ..Default::default()
    };
    let (mono_out, rep) = preprocess_wav_bytes(&stereo_wav, &opts).unwrap();
    assert_eq!(rep.orig_channels, 2);
    assert_eq!(rep.out_channels, 1);
    assert_eq!(rep.out_frames, 480);
    let (_, ch, _, _) = decode_wav(&mono_out).unwrap();
    assert_eq!(ch, 1);

    // 2. 24-bit signed PCM WAV (positive & negative full-scale values)
    let mut wav24 = Vec::new();
    let data24: [u8; 6] = [
        0x00, 0x00, 0x40, // +0.5 (+4194304 / 8388608)
        0x00, 0x00, 0xC0, // -0.5 (-4194304 / 8388608)
    ];
    wav24.extend_from_slice(b"RIFF");
    wav24.extend_from_slice(&(36u32 + data24.len() as u32).to_le_bytes());
    wav24.extend_from_slice(b"WAVEfmt ");
    wav24.extend_from_slice(&16u32.to_le_bytes());
    wav24.extend_from_slice(&1u16.to_le_bytes()); // PCM
    wav24.extend_from_slice(&1u16.to_le_bytes()); // 1ch
    wav24.extend_from_slice(&48_000u32.to_le_bytes());
    wav24.extend_from_slice(&(48_000u32 * 3).to_le_bytes());
    wav24.extend_from_slice(&3u16.to_le_bytes());
    wav24.extend_from_slice(&24u16.to_le_bytes());
    wav24.extend_from_slice(b"data");
    wav24.extend_from_slice(&(data24.len() as u32).to_le_bytes());
    wav24.extend_from_slice(&data24);
    let (sr, ch, bits, chs) = decode_wav(&wav24).expect("24-bit WAV decode failed");
    assert_eq!((sr, ch, bits), (48_000, 1, 24));
    assert!((chs[0][0] - 0.5).abs() < 1e-4);
    assert!((chs[0][1] + 0.5).abs() < 1e-4);

    // 3. 32-bit IEEE float WAV
    let mut wav32 = Vec::new();
    let floats = [0.25f32, -0.75f32];
    let data32_len = (floats.len() * 4) as u32;
    wav32.extend_from_slice(b"RIFF");
    wav32.extend_from_slice(&(36u32 + data32_len).to_le_bytes());
    wav32.extend_from_slice(b"WAVEfmt ");
    wav32.extend_from_slice(&16u32.to_le_bytes());
    wav32.extend_from_slice(&3u16.to_le_bytes()); // IEEE float
    wav32.extend_from_slice(&1u16.to_le_bytes());
    wav32.extend_from_slice(&48_000u32.to_le_bytes());
    wav32.extend_from_slice(&(48_000u32 * 4).to_le_bytes());
    wav32.extend_from_slice(&4u16.to_le_bytes());
    wav32.extend_from_slice(&32u16.to_le_bytes());
    wav32.extend_from_slice(b"data");
    wav32.extend_from_slice(&data32_len.to_le_bytes());
    for f in floats {
        wav32.extend_from_slice(&f.to_le_bytes());
    }
    let (sr, ch, bits, chs) = decode_wav(&wav32).expect("32-bit float WAV decode failed");
    assert_eq!((sr, ch, bits), (48_000, 1, 32));
    assert!((chs[0][0] - 0.25).abs() < 1e-6);
    assert!((chs[0][1] + 0.75).abs() < 1e-6);
}

#[test]
fn wav_prep_rejects_corrupt_inputs_and_handles_all_silence_and_file_io() {
    assert!(decode_wav(b"not a wav").is_err());
    assert!(decode_wav(b"RIFF\x24\x00\x00\x00WAVEfmt \x10\x00\x00\x00\x01\x00\x01\x00\x80\xBB\x00\x00\x00\x77\x01\x00\x02\x00\x10\x00").is_err());

    // All-silent WAV must not crash or divide by zero
    let silent = encode_wav_16(48_000, &[vec![0.0f32; 256]]);
    let (_, rep) = preprocess_wav_bytes(&silent, &WavPrepOptions::default()).unwrap();
    assert_eq!(rep.peak_before, 0.0);
    assert_eq!(rep.peak_after, 0.0);
    assert_eq!(rep.out_frames, 256);

    // File-based round trip
    let tmp = std::env::temp_dir();
    let in_path = tmp.join("p4_tools_test_in.wav");
    let out_path = tmp.join("p4_tools_test_out.wav");
    let sine: Vec<f32> = (0..1000).map(|i| 0.4 * (i as f32 * 0.05).sin()).collect();
    std::fs::write(&in_path, encode_wav_16(44_100, &[sine])).unwrap();
    let rep = preprocess_wav_file(&in_path, &out_path, &WavPrepOptions::default()).unwrap();
    assert_eq!(rep.out_sr, 48_000);
    assert!(out_path.exists());
    let _ = std::fs::remove_file(&in_path);
    let _ = std::fs::remove_file(&out_path);
}

// ---------------------------------------------------------------------------
// 5. OSC Bridge Encoding & Loopback UDP Tests
// ---------------------------------------------------------------------------

#[test]
fn osc_bridge_encodes_4byte_aligned_osc_packets_for_all_lengths() {
    assert_eq!(DEFAULT_OSC_PORT, 9000);
    for addr in ["/a", "/ab", "/abc", "/abcd", "/p4/note/60", "/p4/ctrl/123"] {
        let pf = encode_osc_float(addr, 0.75);
        assert_eq!(pf.len() % 4, 0, "unaligned float packet for {addr}");
        assert!(pf.starts_with(addr.as_bytes()));
        assert_eq!(pf[addr.len()], 0);
        assert_eq!(&pf[pf.len() - 8..pf.len() - 4], b",f\0\0");
        let v = f32::from_be_bytes(pf[pf.len() - 4..].try_into().unwrap());
        assert!((v - 0.75).abs() < 1e-6);

        let pi = encode_osc_int(addr, -42);
        assert_eq!(pi.len() % 4, 0, "unaligned int packet for {addr}");
        assert_eq!(&pi[pi.len() - 8..pi.len() - 4], b",i\0\0");
        let iv = i32::from_be_bytes(pi[pi.len() - 4..].try_into().unwrap());
        assert_eq!(iv, -42);
    }
}

#[test]
fn osc_bridge_sends_and_clamps_packets_over_loopback_udp() {
    let rx = UdpSocket::bind("127.0.0.1:0").expect("bind loopback UDP");
    rx.set_read_timeout(Some(Duration::from_secs(2))).unwrap();
    let port = rx.local_addr().unwrap().port();

    // 1. send_osc_float
    let n = send_osc_float("127.0.0.1", port, "/p4/filter", 0.5).unwrap();
    let mut buf = [0u8; 128];
    let (got, _) = rx.recv_from(&mut buf).unwrap();
    assert_eq!(got, n);
    assert_eq!(&buf[..got], encode_osc_float("/p4/filter", 0.5).as_slice());

    // 2. send_osc_note masks to 7-bit (0x80 | 60 -> 60) and clamps vel > 1.0 -> 1.0
    send_osc_note("127.0.0.1", port, 0x80 | 60, 2.5).unwrap();
    let (got, _) = rx.recv_from(&mut buf).unwrap();
    assert_eq!(&buf[..got], encode_osc_float("/p4/note/60", 1.0).as_slice());

    // 3. send_osc_ctrl clamps negative value to 0.0
    send_osc_ctrl("127.0.0.1", port, 7, -0.5).unwrap();
    let (got, _) = rx.recv_from(&mut buf).unwrap();
    assert_eq!(&buf[..got], encode_osc_float("/p4/ctrl/7", 0.0).as_slice());
}

// ---------------------------------------------------------------------------
// 6. GitHub Releases Parsing & Mock HTTP Wi-Fi Upload Tests
// ---------------------------------------------------------------------------

#[test]
fn releases_parser_filters_assets_and_diffs_installed_sizes() {
    let gh_json = r#"[
        {
            "tag_name": "p4-tools-v0.1.0",
            "name": "P4 Tools",
            "published_at": "2026-12-01T00:00:00Z",
            "body": "Desktop tool release",
            "assets": [{"name": "p4-tools.AppImage", "size": 999999, "browser_download_url": "https://example.test/app"}]
        },
        {
            "tag_name": "synths-v0.4.0",
            "name": "Synths v0.4.0",
            "published_at": "2026-12-30T10:00:00Z",
            "body": "Adds P4-STRATA",
            "assets": [
                {"name": "p4_nova.bin", "size": 500000, "browser_download_url": "https://example.test/p4_nova.bin"},
                {"name": "p4_drums.bin", "size": 420000, "browser_download_url": "https://example.test/p4_drums.bin"},
                {"name": "p4_guitarsynth.bin", "size": 758000, "browser_download_url": "https://example.test/p4_guitarsynth.bin"},
                {"name": "SHA256SUMS.txt", "size": 512, "browser_download_url": "https://example.test/SHA256SUMS.txt"},
                {"name": "bootloader.bin", "size": 24000, "browser_download_url": "https://example.test/bootloader.bin"}
            ]
        }
    ]"#;

    let installed = vec![
        DeviceSdFirmware { file: "p4_nova.bin".into(), size: 500000 },
        DeviceSdFirmware { file: "p4_drums.bin".into(), size: 410000 },
    ];

    let rel = parse_synth_release_json(gh_json, &installed).unwrap();
    assert_eq!(rel.tag, "synths-v0.4.0");
    assert_eq!(rel.assets.len(), 3); // non-p4_*.bin excluded

    let nova = rel.assets.iter().find(|a| a.name == "p4_nova.bin").unwrap();
    assert_eq!(nova.status, "up_to_date");
    assert_eq!(nova.installed_size, Some(500000));

    let drums = rel.assets.iter().find(|a| a.name == "p4_drums.bin").unwrap();
    assert_eq!(drums.status, "update");
    assert_eq!(drums.installed_size, Some(410000));

    let strata = rel.assets.iter().find(|a| a.name == "p4_guitarsynth.bin").unwrap();
    assert_eq!(strata.status, "new");
    assert_eq!(strata.installed_size, None);

    // Error cases
    assert!(parse_synth_release_json("not json", &[]).is_err());
    assert!(parse_synth_release_json(r#"[{"tag_name":"other-v1","assets":[]}]"#, &[]).is_err());
}

fn spawn_mock_http_server(responses: Vec<(String, String)>) -> (String, thread::JoinHandle<Vec<String>>) {
    let listener = TcpListener::bind("127.0.0.1:0").expect("bind mock HTTP server");
    let addr = format!("127.0.0.1:{}", listener.local_addr().unwrap().port());
    let handle = thread::spawn(move || {
        let mut seen_requests = Vec::new();
        for (status, body) in responses {
            let (mut stream, _) = listener.accept().expect("accept client");
            stream.set_read_timeout(Some(Duration::from_secs(2))).unwrap();
            let mut req_buf = vec![0u8; 4096];
            let n = stream.read(&mut req_buf).unwrap_or(0);
            let req_text = String::from_utf8_lossy(&req_buf[..n]).to_string();
            let first_line = req_text.lines().next().unwrap_or("").to_string();
            seen_requests.push(first_line);
            let resp = format!(
                "HTTP/1.1 {status}\r\nContent-Length: {}\r\nConnection: close\r\n\r\n{body}",
                body.len()
            );
            let _ = stream.write_all(resp.as_bytes());
            let _ = stream.flush();
        }
        seen_requests
    });
    (addr, handle)
}

#[test]
fn releases_wifi_list_upload_and_install_work_against_mock_http() {
    // 1. list_device_firmwares
    let (host, h) = spawn_mock_http_server(vec![(
        "200 OK".into(),
        r#"{"firmwares":[{"file":"p4_nova.bin","size":123456}]}"#.into(),
    )]);
    let fws = list_device_firmwares(&host).unwrap();
    assert_eq!(fws.len(), 1);
    assert_eq!(fws[0].file, "p4_nova.bin");
    assert_eq!(fws[0].size, 123456);
    let reqs = h.join().unwrap();
    assert!(reqs[0].starts_with("GET /api/sd/firmwares "));

    // 2. upload_bytes_to_synth with boot_after = true (hits upload + boot endpoints)
    let (host, h) = spawn_mock_http_server(vec![
        ("200 OK".into(), r#"{"ok":true}"#.into()),
        ("200 OK".into(), r#"{"booting":"p4_strata.bin"}"#.into()),
    ]);
    let res = upload_bytes_to_synth(
        &host,
        "/api/sd/upload?file=p4_strata.bin",
        "p4_strata.bin",
        b"FAKE_BIN_PAYLOAD",
        true,
    )
    .unwrap();
    assert_eq!(res.bytes, 16);
    assert!(res.booted);
    let reqs = h.join().unwrap();
    assert!(reqs[0].starts_with("POST /api/sd/upload?file=p4_strata.bin "));
    assert!(reqs[1].starts_with("POST /api/sd/boot "));

    // 3. install_release_asset_wifi downloads from mock CDN and uploads to mock synth
    let (cdn_host, h_cdn) = spawn_mock_http_server(vec![("200 OK".into(), "SYNTH_BIN_DATA".into())]);
    let (synth_host, h_synth) = spawn_mock_http_server(vec![("200 OK".into(), r#"{"ok":true}"#.into())]);
    let dl_url = format!("http://{cdn_host}/p4_test.bin");
    let res = install_release_asset_wifi(&synth_host, "p4_test.bin", &dl_url, false).unwrap();
    assert_eq!(res.filename, "p4_test.bin");
    assert_eq!(res.bytes, 14);
    assert!(!res.booted);
    h_cdn.join().unwrap();
    h_synth.join().unwrap();

    // 4. Empty downloaded asset must be rejected
    let (empty_cdn, h_empty) = spawn_mock_http_server(vec![("200 OK".into(), String::new())]);
    let err = install_release_asset_wifi(&synth_host, "p4_empty.bin", &format!("http://{empty_cdn}/empty.bin"), false);
    assert!(err.is_err());
    h_empty.join().unwrap();
}
