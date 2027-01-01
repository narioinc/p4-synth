import React from 'react';
import Link from '@docusaurus/Link';

const BANNERS = [
  {
    id: 'fm1-port',
    theme: 'banner-cyan',
    badge: 'LAYER 2 • UNIVERSAL FM-1 PORTING',
    title: 'Port M-VAVE FM-1 Firmwares in One Command',
    desc: 'Cross-compile unmodified upstream FM-1 repos (SLOOP 3, SLOOP 1, JIANT FM, Skiff, FM-1 Open) straight onto the 400 MHz ESP32-P4 with automatic 32 MB PSRAM BSS relocation, 240×240 virtual display, and USB-MIDI.',
    code: 'python3 tools/p4-port/p4_port.py build <repo-url> --flash /dev/ttyACM0',
    pills: ['Zero Source Edits', 'SLOOP 3 & JIANT', '32 MB PSRAM Auto-BSS', 'USB-MIDI Host'],
    primary: { label: 'Porting Toolchain →', to: '/layer2/p4-port-cli' },
    secondary: { label: 'Layer 2 Architecture', to: '/layer2/overview' },
    icon: (
      <svg viewBox="0 0 48 48" fill="none" aria-hidden="true" className="p4-banner-svg">
        <rect x="6" y="10" width="36" height="28" rx="6" stroke="currentColor" strokeWidth="2.5" />
        <path d="M16 20l-4 4 4 4M32 20l4 4-4 4M26 17l-4 14" stroke="currentColor" strokeWidth="2.5" strokeLinecap="round" strokeLinejoin="round" />
      </svg>
    ),
  },
  {
    id: 'native-synths',
    theme: 'banner-violet',
    badge: '9 STANDALONE INSTRUMENTS • 1280×720 HD',
    title: 'Explore Native P4-One Synths',
    desc: 'Dual-core 48 kHz instruments built for the 7" DSI touchscreen, 10× EC11 encoders & dual slide faders — P4-NOVA (8-track groovebox + 48-FX rack), P4-Granular Pro (32-grain poly cloud), P4-PRISM, P4-CHOP, P4-DRUMS & more.',
    pills: ['P4-NOVA 48-FX', 'P4-Granular Pro', 'P4-PRISM 3D WT', 'P4-CHOP', 'Wireless OTA / SD'],
    primary: { label: 'Browse All Synths →', to: '/synths/overview' },
    secondary: { label: 'P4-Granular Pro', to: '/synths/p4-granular' },
    icon: (
      <svg viewBox="0 0 48 48" fill="none" aria-hidden="true" className="p4-banner-svg">
        <rect x="5" y="12" width="38" height="24" rx="5" stroke="currentColor" strokeWidth="2.5" />
        <path d="M11 24c2.5-7 5.5-7 8 0s5.5 7 8 0 5.5-7 10 0" stroke="currentColor" strokeWidth="2.5" strokeLinecap="round" />
        <circle cx="14" cy="18" r="2" fill="currentColor" />
        <circle cx="34" cy="18" r="2" fill="currentColor" />
      </svg>
    ),
  },
  {
    id: 'layer1-sdk',
    theme: 'banner-emerald',
    badge: 'LAYER 1 SDK • 48 KHZ • 1.33 MS DMA',
    title: 'Build Your Own Synth with Layer 1 SDK',
    desc: 'Hard-real-time Core 1 audio (ES8311 + PIE 128-bit SIMD), 32-grain stereo granular, 6-op FM, 32-partial additive, SoundFont .sf2, WSOLA time-stretch, unified touch/WebUI/encoder controls, and 11 opt-in board peripheral utils.',
    code: 'python3 tools/p4-new/p4_new.py my-new-synth',
    pills: ['PIE 128-bit SIMD', 'Full C/C++ API', 'M5Stack Tab5 Utils', 'Starter Scaffold'],
    primary: { label: 'Layer 1 SDK Docs →', to: '/layer1/overview' },
    secondary: { label: 'Starter & Examples', to: '/layer1/starter-and-examples' },
    icon: (
      <svg viewBox="0 0 48 48" fill="none" aria-hidden="true" className="p4-banner-svg">
        <path d="M24 6l16 9v18l-16 9-16-9V15l16-9z" stroke="currentColor" strokeWidth="2.5" strokeLinejoin="round" />
        <path d="M24 24l16-9M24 24v18M24 24L8 15" stroke="currentColor" strokeWidth="2.2" strokeLinejoin="round" />
      </svg>
    ),
  },
  {
    id: 'guitar-synth',
    theme: 'banner-amber',
    badge: 'NEW • UAC 1.0 / 2.0 USB AUDIO HOST',
    title: 'Try P4-STRATA: 56-Engine Live Guitar Synth',
    desc: 'Plug any class-compliant USB audio interface straight into the ESP32-P4 USB-A port — zero MIDI pickup required (~11 ms round-trip). Play 56 synth engines across 7 banks with Global Stereo Freeze, Tape Delay, FDN Reverb & a 16×16 Drum Sequencer.',
    pills: ['Zero MIDI Pickup', '56 Synth Engines', 'Global Stereo Freeze', '16×16 Drum Seq'],
    primary: { label: 'Explore P4-STRATA →', to: '/synths/p4-guitarsynth' },
    secondary: { label: 'Download Releases', href: 'https://github.com/narioinc/p4-synth/releases' },
    icon: (
      <svg viewBox="0 0 48 48" fill="none" aria-hidden="true" className="p4-banner-svg">
        <path d="M10 34c4-4 8-18 14-18s4 16 10 16c3 0 5-4 6-8" stroke="currentColor" strokeWidth="2.6" strokeLinecap="round" />
        <circle cx="10" cy="34" r="3" fill="currentColor" />
        <circle cx="40" cy="24" r="3" fill="currentColor" />
        <path d="M8 14h32M8 20h10M30 14v18" stroke="currentColor" strokeWidth="2" strokeLinecap="round" opacity="0.55" />
      </svg>
    ),
  },
];

export default function LandingBanners() {
  return (
    <section className="p4-banners-section" aria-label="Featured developer tracks">
      <div className="p4-banners-grid">
        {BANNERS.map((b) => (
          <div key={b.id} className={`p4-banner-card ${b.theme}`}>
            <div className="p4-banner-glow" />
            <div className="p4-banner-top">
              <span className="p4-banner-badge">{b.badge}</span>
              <div className="p4-banner-icon-wrap">{b.icon}</div>
            </div>

            <h2 className="p4-banner-title">{b.title}</h2>
            <p className="p4-banner-desc">{b.desc}</p>

            {b.code && (
              <div className="p4-banner-code">
                <code>{b.code}</code>
              </div>
            )}

            <div className="p4-banner-pills">
              {b.pills.map((pill) => (
                <span key={pill} className="p4-banner-pill">
                  {pill}
                </span>
              ))}
            </div>

            <div className="p4-banner-actions">
              <Link className="p4-banner-btn-primary" to={b.primary.to}>
                {b.primary.label}
              </Link>
              {b.secondary.href ? (
                <a
                  className="p4-banner-btn-secondary"
                  href={b.secondary.href}
                  target="_blank"
                  rel="noopener noreferrer"
                >
                  {b.secondary.label} ↗
                </a>
              ) : (
                <Link className="p4-banner-btn-secondary" to={b.secondary.to}>
                  {b.secondary.label}
                </Link>
              )}
            </div>
          </div>
        ))}
      </div>
    </section>
  );
}
