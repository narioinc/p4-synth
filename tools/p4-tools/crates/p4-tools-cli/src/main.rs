use clap::{Parser, Subcommand};
use p4_tools_core::{chip, detect, diag, flasher, monitor, osc_bridge, releases, wav_prep};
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
    /// Fetch latest GitHub synths-v* release and compare against installed Wi-Fi synth firmwares
    Releases {
        #[arg(long, default_value = "p4-synth.local")]
        host: String,
    },
    /// Download a synth firmware from the latest GitHub release and upload to microSD over Wi-Fi
    UpdateSynth {
        asset: String,
        #[arg(long, default_value = "p4-synth.local")]
        host: String,
        #[arg(long)]
        boot: bool,
    },
    /// Preprocess a WAV sample for P4-1 Synth (48 kHz Hermite resample, DC removal, trim & normalize)
    PrepWav {
        input: PathBuf,
        output: PathBuf,
        #[arg(long, default_value_t = 48_000)]
        sr: u32,
        #[arg(long)]
        mono: bool,
        #[arg(long)]
        no_trim: bool,
    },
    /// Send a wireless OSC MIDI note (/p4/note/<n>) over Wi-Fi UDP
    OscNote {
        note: u8,
        #[arg(default_value_t = 0.85)]
        vel: f32,
        #[arg(long, default_value = "p4-synth.local")]
        host: String,
        #[arg(long, default_value_t = 9000)]
        port: u16,
    },
    /// Send a wireless OSC control value (/p4/ctrl/<id>) over Wi-Fi UDP
    OscCtrl {
        ctrl_id: u16,
        value: f32,
        #[arg(long, default_value = "p4-synth.local")]
        host: String,
        #[arg(long, default_value_t = 9000)]
        port: u16,
    },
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
        Cmd::Releases { host } => releases::fetch_latest_synth_release(Some(&host)).map(|r| {
            println!("{}", serde_json::to_string_pretty(&r).unwrap());
        }),
        Cmd::UpdateSynth { asset, host, boot } => {
            let rel = releases::fetch_latest_synth_release(None);
            rel.and_then(|r| {
                let target = r
                    .assets
                    .into_iter()
                    .find(|a| a.name == asset || a.name.trim_end_matches(".bin") == asset)
                    .ok_or_else(|| format!("Asset '{asset}' not found in release {}", r.tag))?;
                releases::install_release_asset_wifi(&host, &target.name, &target.download_url, boot)
            })
            .map(|res| println!("{}", serde_json::to_string_pretty(&res).unwrap()))
        }
        Cmd::PrepWav { input, output, sr, mono, no_trim } => {
            let opts = wav_prep::WavPrepOptions {
                target_sr: sr,
                mono_downmix: mono,
                trim_silence: !no_trim,
                ..Default::default()
            };
            wav_prep::preprocess_wav_file(&input, &output, &opts).map(|rep| {
                println!("{}", serde_json::to_string_pretty(&rep).unwrap());
            })
        }
        Cmd::OscNote { note, vel, host, port } => {
            osc_bridge::send_osc_note(&host, port, note, vel).map(|n| {
                println!("Sent OSC /p4/note/{note} = {vel:.2} ({n} B -> {host}:{port})");
            })
        }
        Cmd::OscCtrl { ctrl_id, value, host, port } => {
            osc_bridge::send_osc_ctrl(&host, port, ctrl_id, value).map(|n| {
                println!("Sent OSC /p4/ctrl/{ctrl_id} = {value:.3} ({n} B -> {host}:{port})");
            })
        }
    };

    if let Err(e) = res {
        eprintln!("Error: {e}");
        std::process::exit(1);
    }
}
