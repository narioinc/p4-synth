use std::net::UdpSocket;

/// Default UDP port on the ESP32-C6 bridge forwarded to Layer 1 `p4_net_midi_parse_osc()`.
pub const DEFAULT_OSC_PORT: u16 = 9000;

fn pad4(buf: &mut Vec<u8>) {
    while (buf.len() & 3) != 0 {
        buf.push(0);
    }
}

/// Encode an OSC 1.0 packet with a single 32-bit IEEE float argument (big-endian).
pub fn encode_osc_float(address: &str, value: f32) -> Vec<u8> {
    let mut buf = Vec::with_capacity(address.len() + 16);
    buf.extend_from_slice(address.as_bytes());
    buf.push(0);
    pad4(&mut buf);
    buf.extend_from_slice(b",f\0\0");
    buf.extend_from_slice(&value.to_be_bytes());
    buf
}

/// Encode an OSC 1.0 packet with a single 32-bit signed integer argument (big-endian).
pub fn encode_osc_int(address: &str, value: i32) -> Vec<u8> {
    let mut buf = Vec::with_capacity(address.len() + 16);
    buf.extend_from_slice(address.as_bytes());
    buf.push(0);
    pad4(&mut buf);
    buf.extend_from_slice(b",i\0\0");
    buf.extend_from_slice(&value.to_be_bytes());
    buf
}

/// Send an OSC float message over UDP to `<host>:<port>` (e.g., `p4-synth.local:9000`).
pub fn send_osc_float(host: &str, port: u16, address: &str, value: f32) -> Result<usize, String> {
    let pkt = encode_osc_float(address, value);
    let sock = UdpSocket::bind("0.0.0.0:0").map_err(|e| format!("UDP bind failed: {e}"))?;
    let target = format!("{host}:{port}");
    sock.send_to(&pkt, &target)
        .map_err(|e| format!("UDP send to {target} failed: {e}"))
}

/// Send a wireless MIDI note via Layer 1's built-in `/p4/note/<midi_note>` OSC route.
pub fn send_osc_note(host: &str, port: u16, midi_note: u8, velocity_norm: f32) -> Result<usize, String> {
    let addr = format!("/p4/note/{}", midi_note & 0x7F);
    send_osc_float(host, port, &addr, velocity_norm.clamp(0.0, 1.0))
}

/// Send a wireless control update via Layer 1's built-in `/p4/ctrl/<id>` OSC route.
pub fn send_osc_ctrl(host: &str, port: u16, ctrl_id: u16, value_norm: f32) -> Result<usize, String> {
    let addr = format!("/p4/ctrl/{ctrl_id}");
    send_osc_float(host, port, &addr, value_norm.clamp(0.0, 1.0))
}
