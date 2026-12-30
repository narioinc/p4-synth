#![cfg_attr(not(debug_assertions), windows_subsystem = "windows")]

use p4_tools_core::{chip, detect, diag, flasher, monitor, nvs, osc_bridge, releases, wav_prep};
use std::path::PathBuf;
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::{Arc, Mutex};
use tauri::{Emitter, State};

struct MonitorState {
    stop_flag: Mutex<Option<Arc<AtomicBool>>>,
}

#[tauri::command]
fn scan_ports() -> Vec<detect::DetectedDevice> {
    detect::scan_ports()
}

#[tauri::command]
fn passive_health(port: String) -> (bool, String, String) {
    detect::passive_health_check(&port, 600)
}

#[tauri::command]
fn probe_chip(port: String) -> Result<flasher::ChipProbeInfo, String> {
    flasher::probe_chip(&port)
}

#[tauri::command]
fn query_live_diag(port: String) -> Result<diag::LiveDiagReport, String> {
    diag::query_live_diag(&port)
}

#[tauri::command]
fn query_sd_dir(port: String, path: String) -> Result<diag::SdDirListing, String> {
    diag::query_sd_dir(&port, &path)
}

#[tauri::command]
fn soft_reboot(port: String) -> Result<(), String> {
    diag::send_soft_reboot(&port)
}

#[tauri::command]
fn inspect_bin(path: String) -> Result<chip::FirmwareImageInfo, String> {
    let data = std::fs::read(&path).map_err(|e| format!("Cannot read {path}: {e}"))?;
    Ok(chip::inspect_firmware_binary(&data))
}

#[tauri::command]
fn get_partition_map(chip_name: String) -> Vec<chip::PartitionEntry> {
    if chip_name == "esp32c6" {
        chip::c6_partition_table()
    } else {
        chip::p4_partition_table()
    }
}

#[tauri::command]
fn flash_firmware(
    app: tauri::AppHandle,
    port: String,
    path: String,
    slot: String,
    baud: u32,
) -> Result<String, String> {
    let pb = PathBuf::from(&path);
    flasher::flash_binary(&port, &pb, &slot, baud, |ev| {
        let _ = app.emit("flash-progress", ev);
    })
}

#[tauri::command]
fn soft_recover(port: String) -> Result<String, String> {
    flasher::soft_recover_otadata(&port)
}

#[tauri::command]
fn inspect_nvs_offline(port: String) -> Result<nvs::NvsSummary, String> {
    flasher::inspect_nvs_offline(&port)
}

#[tauri::command]
fn backup_firmware(
    app: tauri::AppHandle,
    port: String,
    out_path: String,
    full_flash: bool,
) -> Result<flasher::BackupManifest, String> {
    let pb = PathBuf::from(&out_path);
    flasher::backup_to_archive(&port, &pb, full_flash, |ev| {
        let _ = app.emit("flash-progress", ev);
    })
}

#[tauri::command]
fn start_monitor(app: tauri::AppHandle, state: State<'_, MonitorState>, port: String) -> Result<(), String> {
    let mut guard = state.stop_flag.lock().unwrap();
    if let Some(prev) = guard.take() {
        prev.store(true, Ordering::Relaxed);
    }
    let stop = Arc::new(AtomicBool::new(false));
    *guard = Some(stop.clone());
    std::thread::spawn(move || {
        let _ = monitor::run_serial_monitor(&port, stop, |line| {
            let _ = app.emit("serial-line", line);
        });
    });
    Ok(())
}

#[tauri::command]
fn stop_monitor(state: State<'_, MonitorState>) {
    let mut guard = state.stop_flag.lock().unwrap();
    if let Some(prev) = guard.take() {
        prev.store(true, Ordering::Relaxed);
    }
}

#[tauri::command]
fn fetch_synth_release(host: String) -> Result<releases::SynthReleaseInfo, String> {
    let h = if host.trim().is_empty() { None } else { Some(host.as_str()) };
    releases::fetch_latest_synth_release(h)
}

#[tauri::command]
fn install_release_wifi(
    host: String,
    asset_name: String,
    download_url: String,
    boot_after: bool,
) -> Result<releases::WifiUploadResult, String> {
    releases::install_release_asset_wifi(&host, &asset_name, &download_url, boot_after)
}

#[tauri::command]
fn prep_wav_preview(path: String, mono_downmix: bool, trim_silence: bool) -> Result<wav_prep::WavPrepReport, String> {
    let raw = std::fs::read(&path).map_err(|e| format!("Cannot read {path}: {e}"))?;
    let opts = wav_prep::WavPrepOptions {
        mono_downmix,
        trim_silence,
        ..Default::default()
    };
    let (_, report) = wav_prep::preprocess_wav_bytes(&raw, &opts)?;
    Ok(report)
}

#[tauri::command]
fn prep_and_save_wav(
    in_path: String,
    out_path: String,
    mono_downmix: bool,
    trim_silence: bool,
) -> Result<wav_prep::WavPrepReport, String> {
    let opts = wav_prep::WavPrepOptions {
        mono_downmix,
        trim_silence,
        ..Default::default()
    };
    wav_prep::preprocess_wav_file(&PathBuf::from(&in_path), &PathBuf::from(&out_path), &opts)
}

#[tauri::command]
fn send_osc_note(host: String, port: u16, note: u8, velocity: f32) -> Result<usize, String> {
    osc_bridge::send_osc_note(&host, port, note, velocity)
}

#[tauri::command]
fn send_osc_ctrl(host: String, port: u16, ctrl_id: u16, value: f32) -> Result<usize, String> {
    osc_bridge::send_osc_ctrl(&host, port, ctrl_id, value)
}

#[tauri::command]
fn send_osc_raw(host: String, port: u16, address: String, value: f32) -> Result<usize, String> {
    osc_bridge::send_osc_float(&host, port, &address, value)
}

fn main() {
    tauri::Builder::default()
        .plugin(tauri_plugin_dialog::init())
        .manage(MonitorState {
            stop_flag: Mutex::new(None),
        })
        .invoke_handler(tauri::generate_handler![
            scan_ports,
            passive_health,
            probe_chip,
            query_live_diag,
            query_sd_dir,
            soft_reboot,
            inspect_bin,
            get_partition_map,
            flash_firmware,
            soft_recover,
            inspect_nvs_offline,
            backup_firmware,
            start_monitor,
            stop_monitor,
            fetch_synth_release,
            install_release_wifi,
            prep_wav_preview,
            prep_and_save_wav,
            send_osc_note,
            send_osc_ctrl,
            send_osc_raw,
        ])
        .run(tauri::generate_context!())
        .expect("error while running p4-tools");
}
