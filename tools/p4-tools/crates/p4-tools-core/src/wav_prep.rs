use serde::{Deserialize, Serialize};
use std::path::Path;

/// Options for preprocessing a local WAV file before uploading to the P4-1 Synth microSD card.
#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct WavPrepOptions {
    pub target_sr: u32,
    pub normalize_peak: f32,
    pub remove_dc: bool,
    pub trim_silence: bool,
    pub trim_threshold: f32,
    pub mono_downmix: bool,
}

impl Default for WavPrepOptions {
    fn default() -> Self {
        Self {
            target_sr: 48_000,
            normalize_peak: 0.95,
            remove_dc: true,
            trim_silence: true,
            trim_threshold: 0.004,
            mono_downmix: false,
        }
    }
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct WavPrepReport {
    pub orig_sr: u32,
    pub orig_channels: u16,
    pub orig_bits: u16,
    pub orig_frames: usize,
    pub out_sr: u32,
    pub out_channels: u16,
    pub out_frames: usize,
    pub trimmed_frames: usize,
    pub peak_before: f32,
    pub peak_after: f32,
    pub duration_sec: f32,
    pub out_bytes: usize,
    /// 128-bin signed peak envelope [-127..+127] for instant UI waveform preview.
    pub preview_peaks: Vec<i8>,
}

fn hermite4(y0: f32, y1: f32, y2: f32, y3: f32, t: f32) -> f32 {
    let c0 = y1;
    let c1 = 0.5 * (y2 - y0);
    let c2 = y0 - 2.5 * y1 + 2.0 * y2 - 0.5 * y3;
    let c3 = 0.5 * (y3 - y0) + 1.5 * (y1 - y2);
    ((c3 * t + c2) * t + c1) * t + c0
}

fn resample_channel(src: &[f32], src_sr: u32, dst_sr: u32) -> Vec<f32> {
    if src.is_empty() || src_sr == 0 || dst_sr == 0 {
        return Vec::new();
    }
    if src_sr == dst_sr {
        return src.to_vec();
    }
    let out_len = ((src.len() as f64) * (dst_sr as f64) / (src_sr as f64)).round() as usize;
    let mut dst = Vec::with_capacity(out_len);
    let ratio = (src_sr as f64) / (dst_sr as f64);
    let n = src.len() as isize;
    for i in 0..out_len {
        let pos = (i as f64) * ratio;
        let idx = pos.floor() as isize;
        let t = (pos - idx as f64) as f32;
        let at = |k: isize| -> f32 {
            let ck = k.clamp(0, n - 1) as usize;
            src[ck]
        };
        dst.push(hermite4(at(idx - 1), at(idx), at(idx + 1), at(idx + 2), t));
    }
    dst
}

/// Parse 16-bit PCM, 24-bit PCM, or 32-bit IEEE float WAV bytes into de-interleaved f32 channels.
pub fn decode_wav(bytes: &[u8]) -> Result<(u32, u16, u16, Vec<Vec<f32>>), String> {
    if bytes.len() < 44 || &bytes[0..4] != b"RIFF" || &bytes[8..12] != b"WAVE" {
        return Err("Not a valid RIFF/WAVE file".into());
    }
    let mut pos = 12usize;
    let mut fmt_tag = 0u16;
    let mut channels = 0u16;
    let mut sample_rate = 0u32;
    let mut bits = 0u16;
    let mut data_slice: Option<&[u8]> = None;

    while pos + 8 <= bytes.len() {
        let id = &bytes[pos..pos + 4];
        let sz = u32::from_le_bytes([bytes[pos + 4], bytes[pos + 5], bytes[pos + 6], bytes[pos + 7]]) as usize;
        pos += 8;
        if pos + sz > bytes.len() {
            break;
        }
        if id == b"fmt " && sz >= 16 {
            fmt_tag = u16::from_le_bytes([bytes[pos], bytes[pos + 1]]);
            channels = u16::from_le_bytes([bytes[pos + 2], bytes[pos + 3]]);
            sample_rate = u32::from_le_bytes([bytes[pos + 4], bytes[pos + 5], bytes[pos + 6], bytes[pos + 7]]);
            bits = u16::from_le_bytes([bytes[pos + 14], bytes[pos + 15]]);
        } else if id == b"data" {
            data_slice = Some(&bytes[pos..pos + sz]);
        }
        pos += sz + (sz & 1);
    }

    let data = data_slice.ok_or_else(|| "WAV missing data chunk".to_string())?;
    if channels == 0 || channels > 2 || sample_rate == 0 {
        return Err(format!("Unsupported WAV geometry: {channels}ch @ {sample_rate} Hz"));
    }

    let bytes_per_samp = (bits / 8) as usize;
    let frame_bytes = bytes_per_samp * (channels as usize);
    if frame_bytes == 0 {
        return Err("Invalid WAV bit depth".into());
    }
    let nframes = data.len() / frame_bytes;
    let mut chs = vec![Vec::with_capacity(nframes); channels as usize];

    for f in 0..nframes {
        let base = f * frame_bytes;
        for c in 0..(channels as usize) {
            let p = base + c * bytes_per_samp;
            let val = match (fmt_tag, bits) {
                (1, 16) => {
                    let s = i16::from_le_bytes([data[p], data[p + 1]]);
                    (s as f32) / 32768.0
                }
                (1, 24) => {
                    let mut v = (data[p] as i32) | ((data[p + 1] as i32) << 8) | ((data[p + 2] as i32) << 16);
                    if (v & 0x80_0000) != 0 {
                        v |= !0xFF_FFFF;
                    }
                    (v as f32) / 8_388_608.0
                }
                (3, 32) => f32::from_le_bytes([data[p], data[p + 1], data[p + 2], data[p + 3]]),
                _ => return Err(format!("Unsupported WAV format tag={fmt_tag}, bits={bits}")),
            };
            chs[c].push(val);
        }
    }
    Ok((sample_rate, channels, bits, chs))
}

/// Encode de-interleaved f32 channels into a clean 16-bit PCM RIFF/WAVE byte buffer.
pub fn encode_wav_16(sample_rate: u32, chs: &[Vec<f32>]) -> Vec<u8> {
    let channels = chs.len() as u16;
    let nframes = chs.first().map(|v| v.len()).unwrap_or(0);
    let data_bytes = (nframes * (channels as usize) * 2) as u32;
    let mut out = Vec::with_capacity(44 + data_bytes as usize);
    out.extend_from_slice(b"RIFF");
    out.extend_from_slice(&(36u32 + data_bytes).to_le_bytes());
    out.extend_from_slice(b"WAVE");
    out.extend_from_slice(b"fmt ");
    out.extend_from_slice(&16u32.to_le_bytes());
    out.extend_from_slice(&1u16.to_le_bytes()); // PCM
    out.extend_from_slice(&channels.to_le_bytes());
    out.extend_from_slice(&sample_rate.to_le_bytes());
    let byte_rate = sample_rate * (channels as u32) * 2;
    out.extend_from_slice(&byte_rate.to_le_bytes());
    out.extend_from_slice(&(channels * 2).to_le_bytes());
    out.extend_from_slice(&16u16.to_le_bytes());
    out.extend_from_slice(b"data");
    out.extend_from_slice(&data_bytes.to_le_bytes());
    for i in 0..nframes {
        for ch in chs {
            let s = (ch[i].clamp(-1.0, 1.0) * 32767.0).round() as i16;
            out.extend_from_slice(&s.to_le_bytes());
        }
    }
    out
}

/// Preprocess a WAV file for P4-1 Synth (DC removal, silence trim, peak normalize, 48 kHz Hermite resample).
pub fn preprocess_wav_bytes(bytes: &[u8], opts: &WavPrepOptions) -> Result<(Vec<u8>, WavPrepReport), String> {
    let (orig_sr, orig_ch, orig_bits, mut chs) = decode_wav(bytes)?;
    let orig_frames = chs.first().map(|v| v.len()).unwrap_or(0);
    if orig_frames == 0 {
        return Err("WAV contains 0 frames".into());
    }

    // Optional mono downmix
    if opts.mono_downmix && chs.len() == 2 {
        let mono: Vec<f32> = chs[0].iter().zip(&chs[1]).map(|(l, r)| 0.5 * (l + r)).collect();
        chs = vec![mono];
    }

    // Measure peak before normalization
    let peak_before = chs
        .iter()
        .flat_map(|c| c.iter())
        .fold(0.0f32, |acc, &x| acc.max(x.abs()));

    // Auto-trim leading/trailing digital silence BEFORE DC removal so active-region DC bias
    // never lifts zero-padded silence above trim_threshold.
    let mut trimmed_frames = 0usize;
    if opts.trim_silence && opts.trim_threshold > 0.0 {
        let n = chs[0].len();
        let mut start = 0usize;
        while start < n && chs.iter().all(|c| c[start].abs() < opts.trim_threshold) {
            start += 1;
        }
        let mut end = n;
        while end > start && chs.iter().all(|c| c[end - 1].abs() < opts.trim_threshold) {
            end -= 1;
        }
        if end > start {
            trimmed_frames = n - (end - start);
            for ch in &mut chs {
                *ch = ch[start..end].to_vec();
            }
        }
    }

    // Remove DC bias per channel across the active audio region
    if opts.remove_dc {
        for ch in &mut chs {
            let mean = ch.iter().copied().sum::<f32>() / (ch.len() as f32);
            for s in ch.iter_mut() {
                *s -= mean;
            }
        }
    }

    // Resample to target_sr (48 kHz)
    let out_sr = if opts.target_sr > 0 { opts.target_sr } else { orig_sr };
    if out_sr != orig_sr {
        for ch in &mut chs {
            *ch = resample_channel(ch, orig_sr, out_sr);
        }
    }

    // Peak normalize
    let cur_peak = chs
        .iter()
        .flat_map(|c| c.iter())
        .fold(0.0f32, |acc, &x| acc.max(x.abs()));
    let mut peak_after = cur_peak;
    if opts.normalize_peak > 0.0 && cur_peak > 1e-6 {
        let g = opts.normalize_peak.clamp(0.1, 0.99) / cur_peak;
        for ch in &mut chs {
            for s in ch.iter_mut() {
                *s = (*s * g).clamp(-1.0, 1.0);
            }
        }
        peak_after = opts.normalize_peak.clamp(0.1, 0.99);
    }

    let out_frames = chs[0].len();
    let out_channels = chs.len() as u16;

    // Build 128-bin signed peak preview for UI
    let bins = 128usize;
    let mut preview_peaks = Vec::with_capacity(bins);
    for b in 0..bins {
        let i0 = (b * out_frames) / bins;
        let i1 = (((b + 1) * out_frames) / bins).max(i0 + 1).min(out_frames);
        let mut pk = 0.0f32;
        for i in i0..i1 {
            let v = chs[0][i];
            if v.abs() > pk.abs() {
                pk = v;
            }
        }
        preview_peaks.push((pk.clamp(-1.0, 1.0) * 127.0).round() as i8);
    }

    let encoded = encode_wav_16(out_sr, &chs);
    let report = WavPrepReport {
        orig_sr,
        orig_channels: orig_ch,
        orig_bits,
        orig_frames,
        out_sr,
        out_channels,
        out_frames,
        trimmed_frames,
        peak_before,
        peak_after,
        duration_sec: (out_frames as f32) / (out_sr as f32),
        out_bytes: encoded.len(),
        preview_peaks,
    };
    Ok((encoded, report))
}

pub fn preprocess_wav_file(in_path: &Path, out_path: &Path, opts: &WavPrepOptions) -> Result<WavPrepReport, String> {
    let raw = std::fs::read(in_path).map_err(|e| format!("Cannot read {}: {e}", in_path.display()))?;
    let (encoded, report) = preprocess_wav_bytes(&raw, opts)?;
    std::fs::write(out_path, &encoded).map_err(|e| format!("Cannot write {}: {e}", out_path.display()))?;
    Ok(report)
}

/// Validate a SoundFont 2 (.sf2) file header ("RIFF" + "sfbk").
pub fn validate_sf2_bytes(bytes: &[u8]) -> Result<usize, String> {
    if bytes.len() < 12 || &bytes[0..4] != b"RIFF" || &bytes[8..12] != b"sfbk" {
        return Err("Not a valid RIFF/sfbk SoundFont 2 (.sf2) file".into());
    }
    Ok(bytes.len())
}
