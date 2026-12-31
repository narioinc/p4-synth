use serde::{Deserialize, Serialize};
use std::io::Read;
use std::time::Duration;

const GITHUB_RELEASES_URL: &str = "https://api.github.com/repos/narioinc/p4-synth/releases?per_page=10";

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct ReleaseAsset {
    pub name: String,
    pub size: u64,
    pub download_url: String,
    pub installed_size: Option<u64>,
    pub status: String, // "new" | "update" | "up_to_date"
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct SynthReleaseInfo {
    pub tag: String,
    pub name: String,
    pub published_at: String,
    pub body: String,
    pub assets: Vec<ReleaseAsset>,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct DeviceSdFirmware {
    pub file: String,
    pub size: u64,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct WifiUploadResult {
    pub filename: String,
    pub bytes: usize,
    pub booted: bool,
    pub response: String,
}

#[derive(Deserialize)]
struct GhAsset {
    name: String,
    size: u64,
    browser_download_url: String,
}

#[derive(Deserialize)]
struct GhRelease {
    tag_name: String,
    name: Option<String>,
    published_at: Option<String>,
    body: Option<String>,
    assets: Vec<GhAsset>,
}

#[derive(Deserialize)]
struct SdFwListResp {
    firmwares: Vec<DeviceSdFirmware>,
}

fn http_agent() -> ureq::Agent {
    ureq::AgentBuilder::new()
        .timeout_connect(Duration::from_secs(8))
        .timeout_read(Duration::from_secs(90))
        .timeout_write(Duration::from_secs(90))
        .user_agent("p4-tools/0.2")
        .build()
}

/// Query installed microSD firmwares on the synth over Wi-Fi (`GET http://<host>/api/sd/firmwares`).
pub fn list_device_firmwares(host: &str) -> Result<Vec<DeviceSdFirmware>, String> {
    let url = format!("http://{}/api/sd/firmwares", host.trim_end_matches('/'));
    let resp = http_agent()
        .get(&url)
        .call()
        .map_err(|e| format!("GET {url} failed: {e}"))?;
    let parsed: SdFwListResp = resp
        .into_json()
        .map_err(|e| format!("Invalid JSON from {url}: {e}"))?;
    Ok(parsed.firmwares)
}

/// Parse a GitHub Releases API JSON array, pick the latest `synths-v*` release,
/// filter to `p4_*.bin` assets, and diff sizes against `installed` SD firmwares.
pub fn parse_synth_release_json(
    json_str: &str,
    installed: &[DeviceSdFirmware],
) -> Result<SynthReleaseInfo, String> {
    let releases: Vec<GhRelease> = serde_json::from_str(json_str)
        .map_err(|e| format!("Failed parsing GitHub Releases JSON: {e}"))?;

    let rel = releases
        .into_iter()
        .find(|r| r.tag_name.starts_with("synths-v"))
        .ok_or_else(|| "No synths-v* release found on GitHub".to_string())?;

    let mut assets = Vec::new();
    for a in rel.assets {
        if !a.name.ends_with(".bin") || !a.name.starts_with("p4_") {
            continue;
        }
        let inst = installed.iter().find(|f| f.file == a.name).map(|f| f.size);
        let status = match inst {
            None => "new",
            Some(sz) if sz == a.size => "up_to_date",
            Some(_) => "update",
        };
        assets.push(ReleaseAsset {
            name: a.name,
            size: a.size,
            download_url: a.browser_download_url,
            installed_size: inst,
            status: status.to_string(),
        });
    }

    Ok(SynthReleaseInfo {
        tag: rel.tag_name,
        name: rel.name.unwrap_or_default(),
        published_at: rel.published_at.unwrap_or_default(),
        body: rel.body.unwrap_or_default(),
        assets,
    })
}

/// Fetch the latest `synths-v*` GitHub Release and optionally compare against `host`'s installed SD firmwares.
pub fn fetch_latest_synth_release(host: Option<&str>) -> Result<SynthReleaseInfo, String> {
    let resp = http_agent()
        .get(GITHUB_RELEASES_URL)
        .set("Accept", "application/vnd.github+json")
        .call()
        .map_err(|e| format!("GitHub Releases API failed: {e}"))?;
    let json_str = resp
        .into_string()
        .map_err(|e| format!("Failed reading GitHub Releases body: {e}"))?;

    let installed = host
        .filter(|h| !h.trim().is_empty())
        .and_then(|h| list_device_firmwares(h).ok())
        .unwrap_or_default();

    parse_synth_release_json(&json_str, &installed)
}

/// Upload raw binary bytes (firmware, WAV sample, SF2, or .p4patch) to the synth over Wi-Fi.
pub fn upload_bytes_to_synth(
    host: &str,
    endpoint_query: &str,
    filename: &str,
    bytes: &[u8],
    boot_after: bool,
) -> Result<WifiUploadResult, String> {
    let url = format!("http://{}{}", host.trim_end_matches('/'), endpoint_query);
    let resp = http_agent()
        .post(&url)
        .set("Content-Type", "application/octet-stream")
        .send_bytes(bytes)
        .map_err(|e| format!("POST {url} failed: {e}"))?;
    let body = resp.into_string().unwrap_or_default();

    if boot_after {
        let boot_url = format!("http://{}/api/sd/boot", host.trim_end_matches('/'));
        let _ = http_agent()
            .post(&boot_url)
            .send_json(serde_json::json!({ "file": filename }));
    }

    Ok(WifiUploadResult {
        filename: filename.to_string(),
        bytes: bytes.len(),
        booted: boot_after,
        response: body,
    })
}

/// Download a `.bin` asset from GitHub Releases and push it straight to `/sdcard/firmwares/<name>` over Wi-Fi.
pub fn install_release_asset_wifi(
    host: &str,
    asset_name: &str,
    download_url: &str,
    boot_after: bool,
) -> Result<WifiUploadResult, String> {
    let resp = http_agent()
        .get(download_url)
        .call()
        .map_err(|e| format!("Download {download_url} failed: {e}"))?;
    let mut buf = Vec::with_capacity(1_024 * 1_024);
    resp.into_reader()
        .take(4 * 1024 * 1024)
        .read_to_end(&mut buf)
        .map_err(|e| format!("Failed reading asset stream: {e}"))?;
    if buf.is_empty() {
        return Err("Downloaded asset is empty".into());
    }
    let query = format!("/api/sd/upload?file={asset_name}");
    upload_bytes_to_synth(host, &query, asset_name, &buf, boot_after)
}
