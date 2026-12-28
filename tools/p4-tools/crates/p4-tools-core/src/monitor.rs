use serde::{Deserialize, Serialize};
use std::io::Read;
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::Arc;
use std::time::Duration;

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct SerialLogLine {
    pub level: String, // "error" | "warn" | "info" | "crash" | "raw"
    pub text: String,
}

pub fn classify_log_line(line: &str) -> SerialLogLine {
    let low = line.to_lowercase();
    let level = if low.contains("guru meditation")
        || low.contains("assert failed")
        || low.contains("backtrace:")
        || low.contains("abort() was called")
        || low.contains("task_wdt")
    {
        "crash"
    } else if line.starts_with("E (") || low.contains("error:") {
        "error"
    } else if line.starts_with("W (") || low.contains("warn") {
        "warn"
    } else if line.starts_with("I (") {
        "info"
    } else {
        "raw"
    };
    SerialLogLine {
        level: level.to_string(),
        text: line.to_string(),
    }
}

/// Stream 115200-baud serial lines until `stop_flag` is set to true.
pub fn run_serial_monitor<F: FnMut(SerialLogLine)>(
    port_name: &str,
    stop_flag: Arc<AtomicBool>,
    mut on_line: F,
) -> Result<(), String> {
    let mut port = serialport::new(port_name, 115_200)
        .timeout(Duration::from_millis(80))
        .open()
        .map_err(|e| format!("Failed to open {port_name}: {e}"))?;

    let mut line_buf = String::new();
    let mut chunk = [0u8; 512];

    while !stop_flag.load(Ordering::Relaxed) {
        if let Ok(n) = port.read(&mut chunk) {
            if n > 0 {
                let s = String::from_utf8_lossy(&chunk[..n]);
                for ch in s.chars() {
                    if ch == '\n' {
                        let clean = line_buf.trim_end_matches('\r').to_string();
                        if !clean.is_empty() {
                            on_line(classify_log_line(&clean));
                        }
                        line_buf.clear();
                    } else if line_buf.len() < 1024 {
                        line_buf.push(ch);
                    }
                }
            }
        }
    }
    Ok(())
}
