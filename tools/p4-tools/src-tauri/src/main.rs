#![cfg_attr(not(debug_assertions), windows_subsystem = "windows")]

use p4_tools_core::{chip, detect, diag, flasher, monitor, nvs};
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
        ])
        .run(tauri::generate_context!())
        .expect("error while running p4-tools");
}
