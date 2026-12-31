use std::net::UdpSocket;
use std::process::Command;
use std::time::Duration;

fn cli_bin() -> Command {
    Command::new(env!("CARGO_BIN_EXE_p4-tools"))
}

#[test]
fn cli_help_and_version_succeed() {
    let help = cli_bin().arg("--help").output().expect("run --help");
    assert!(help.status.success());
    let stdout = String::from_utf8_lossy(&help.stdout);
    assert!(stdout.contains("inspect-bin"));
    assert!(stdout.contains("prep-wav"));
    assert!(stdout.contains("osc-note"));
    assert!(stdout.contains("releases"));

    let ver = cli_bin().arg("--version").output().expect("run --version");
    assert!(ver.status.success());
}

#[test]
fn cli_inspect_bin_parses_valid_firmware_and_fails_on_missing_file() {
    let tmp = std::env::temp_dir().join("p4_cli_test_fw.bin");
    let mut buf = vec![0u8; 320];
    buf[0] = 0xE9;
    buf[12..14].copy_from_slice(&0x0012u16.to_le_bytes()); // ESP32-P4
    buf[32..36].copy_from_slice(&0xABCD_5432u32.to_le_bytes());
    buf[48..54].copy_from_slice(b"v0.4.0");
    buf[80..87].copy_from_slice(b"p4_nova");
    buf[144..150].copy_from_slice(b"v6.1.1");
    std::fs::write(&tmp, &buf).unwrap();

    let out = cli_bin().args(["inspect-bin", tmp.to_str().unwrap()]).output().unwrap();
    let _ = std::fs::remove_file(&tmp);
    assert!(out.status.success(), "stderr: {}", String::from_utf8_lossy(&out.stderr));
    let json: serde_json::Value = serde_json::from_slice(&out.stdout).expect("valid JSON");
    assert_eq!(json["valid"], true);
    assert_eq!(json["project_name"], "p4_nova");
    assert_eq!(json["version"], "v0.4.0");

    let missing = cli_bin().args(["inspect-bin", "/nonexistent/p4_missing.bin"]).output().unwrap();
    assert!(!missing.status.success());
}

#[test]
fn cli_prep_wav_processes_file_end_to_end() {
    let in_wav = std::env::temp_dir().join("p4_cli_prep_in.wav");
    let out_wav = std::env::temp_dir().join("p4_cli_prep_out.wav");

    let left: Vec<f32> = (0..1000).map(|i| 0.3 * (i as f32 * 0.08).sin()).collect();
    let right: Vec<f32> = (0..1000).map(|i| 0.2 * (i as f32 * 0.08).sin()).collect();
    let raw = p4_tools_core::wav_prep::encode_wav_16(44_100, &[left, right]);
    std::fs::write(&in_wav, raw).unwrap();

    let out = cli_bin()
        .args([
            "prep-wav",
            in_wav.to_str().unwrap(),
            out_wav.to_str().unwrap(),
            "--sr",
            "48000",
            "--mono",
        ])
        .output()
        .unwrap();

    assert!(out.status.success(), "stderr: {}", String::from_utf8_lossy(&out.stderr));
    let json: serde_json::Value = serde_json::from_slice(&out.stdout).expect("valid JSON");
    assert_eq!(json["orig_sr"], 44_100);
    assert_eq!(json["out_sr"], 48_000);
    assert_eq!(json["orig_channels"], 2);
    assert_eq!(json["out_channels"], 1);
    assert!(out_wav.exists());

    let _ = std::fs::remove_file(&in_wav);
    let _ = std::fs::remove_file(&out_wav);
}

#[test]
fn cli_osc_note_and_osc_ctrl_deliver_valid_udp_packets() {
    let rx = UdpSocket::bind("127.0.0.1:0").unwrap();
    rx.set_read_timeout(Some(Duration::from_secs(2))).unwrap();
    let port = rx.local_addr().unwrap().port().to_string();

    let res = cli_bin()
        .args(["osc-note", "64", "0.75", "--host", "127.0.0.1", "--port", &port])
        .output()
        .unwrap();
    assert!(res.status.success(), "stderr: {}", String::from_utf8_lossy(&res.stderr));
    let mut buf = [0u8; 128];
    let (n, _) = rx.recv_from(&mut buf).unwrap();
    assert_eq!(&buf[..n], p4_tools_core::osc_bridge::encode_osc_float("/p4/note/64", 0.75).as_slice());

    let res = cli_bin()
        .args(["osc-ctrl", "12", "0.4", "--host", "127.0.0.1", "--port", &port])
        .output()
        .unwrap();
    assert!(res.status.success(), "stderr: {}", String::from_utf8_lossy(&res.stderr));
    let (n, _) = rx.recv_from(&mut buf).unwrap();
    assert_eq!(&buf[..n], p4_tools_core::osc_bridge::encode_osc_float("/p4/ctrl/12", 0.4).as_slice());
}
