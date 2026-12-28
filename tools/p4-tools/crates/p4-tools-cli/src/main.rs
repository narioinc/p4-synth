use clap::{Parser, Subcommand};
use p4_tools_core::{chip, detect, diag, flasher, monitor};
use std::path::PathBuf;
use std::sync::atomic::AtomicBool;
use std::sync::Arc;

#[derive(Parser)]
#[command(name = "p4-tools", version, about = "P4-1 Synth Recovery, Flashing, Backup & Hardware Diagnostics")]
struct Cli {
    #[command(subcommand)]
    cmd: Cmd,
}

#[derive(Subcommand)]
enum Cmd {
    /// Scan USB serial ports and highlight P4-1 Synth devices
    Detect,
    /// Probe connected chip identity, MAC, revision & flash size via ROM bootloader
    Probe { port: String },
    /// Query live runtime diagnostics (DSP CPU, RAM, NVS, microSD, OTA slots)
    Diag { port: String },
    /// List contents of the P4-1 Synth microSD card over USB serial
    SdLs {
        port: String,
        #[arg(default_value = "/")]
        path: String,
    },
    /// Inspect a local .bin firmware file (chip ID, project name, version, SHA-256)
    InspectBin { file: PathBuf },
    /// Flash a .bin firmware to a named slot (ota_0, ota_1, ota_2, sd_slot_a) or hex offset
    Flash {
        port: String,
        file: PathBuf,
        #[arg(long, default_value = "ota_0")]
        slot: String,
        #[arg(long, default_value_t = 460_800)]
        baud: u32,
    },
    /// Soft recovery: erase otadata only so board reverts to factory ota_0 (keeps NVS & presets)
    Recover { port: String },
    /// Back up firmware & data partitions into a .p4bak ZIP archive
    Backup {
        port: String,
        out: PathBuf,
        #[arg(long)]
        full: bool,
    },
    /// Stream live 115200-baud serial console logs with crash highlighting
    Monitor { port: String },
}

fn main() {
    let cli = Cli::parse();
    let res: Result<(), String> = match cli.cmd {
        Cmd::Detect => {
            let devs = detect::scan_ports();
            println!("{}", serde_json::to_string_pretty(&devs).unwrap());
            Ok(())
        }
        Cmd::Probe { port } => flasher::probe_chip(&port).map(|info| {
            println!("{}", serde_json::to_string_pretty(&info).unwrap());
        }),
        Cmd::Diag { port } => diag::query_live_diag(&port).map(|d| {
            println!("{}", serde_json::to_string_pretty(&d).unwrap());
        }),
        Cmd::SdLs { port, path } => diag::query_sd_dir(&port, &path).map(|ls| {
            println!("{}", serde_json::to_string_pretty(&ls).unwrap());
        }),
        Cmd::InspectBin { file } => std::fs::read(&file)
            .map_err(|e| e.to_string())
            .map(|b| {
                let info = chip::inspect_firmware_binary(&b);
                println!("{}", serde_json::to_string_pretty(&info).unwrap());
            }),
        Cmd::Flash { port, file, slot, baud } => flasher::flash_binary(&port, &file, &slot, baud, |ev| {
            eprint!("\r[ {:5.1}% ] {:48}", ev.pct, ev.stage);
        })
        .map(|msg| {
            eprintln!();
            println!("{msg}");
        }),
        Cmd::Recover { port } => flasher::soft_recover_otadata(&port).map(|msg| println!("{msg}")),
        Cmd::Backup { port, out, full } => flasher::backup_to_archive(&port, &out, full, |ev| {
            eprint!("\r[ {:5.1}% ] {:48}", ev.pct, ev.stage);
        })
        .map(|m| {
            eprintln!();
            println!("{}", serde_json::to_string_pretty(&m).unwrap());
        }),
        Cmd::Monitor { port } => {
            let stop = Arc::new(AtomicBool::new(false));
            monitor::run_serial_monitor(&port, stop, |line| {
                println!("[{:5}] {}", line.level, line.text);
            })
        }
    };

    if let Err(e) = res {
        eprintln!("Error: {e}");
        std::process::exit(1);
    }
}
