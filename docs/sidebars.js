/** @type {import('@docusaurus/plugin-content-docs').SidebarsConfig} */
const sidebars = {
  guideSidebar: [
    'intro',
    {
      type: 'category',
      label: 'Setup & Transport',
      collapsed: false,
      items: [
        'hardware-setup',
        'transport-and-webui',
      ],
    },
    'building',
  ],

  hardwareSidebar: [
    'hardware/overview',
    'hardware/bom',
    {
      type: 'category',
      label: 'Wiring Diagrams & Pinouts',
      collapsed: false,
      items: [
        'hardware/wiring-p4-one',
        'hardware/wiring-p4-one-lite',
      ],
    },
    {
      type: 'category',
      label: 'Modular PCB Kit',
      collapsed: false,
      items: [
        'hardware/pcb-overview',
        'hardware/pcb-bom',
        'hardware/pcb-connectors',
      ],
    },
  ],

  synthsSidebar: [
    'synths/overview',
    {
      type: 'category',
      label: 'P4-NOVA (Flagship Default)',
      collapsed: false,
      items: [
        'p4-nova/overview',
      ],
    },
    {
      type: 'category',
      label: 'Reference Example Synths',
      collapsed: false,
      items: [
        'synths/p4-granular',
        'synths/p4-fm8',
        'synths/p4-studio',
        'synths/p4-groovebox',
        'synths/p4-chop',
        'synths/p4-drums',
        'synths/p4-prism',
        'synths/p4-guitarsynth',
        'synths/build-and-ota',
        'synths/wasm-web-preview',
      ],
    },
  ],

  p4ToolsSidebar: [
    'p4-tools/overview',
    {
      type: 'category',
      label: 'Desktop App Features',
      collapsed: false,
      items: [
        'p4-tools/dashboard-health',
        'p4-tools/flash-recover',
        'p4-tools/backup-restore',
        'p4-tools/storage-sdcard',
        'p4-tools/serial-monitor',
      ],
    },
    {
      type: 'category',
      label: 'Developer & CLI Guides',
      collapsed: false,
      items: [
        'p4-tools/build-and-run',
        'p4-tools/cli-reference',
      ],
    },
  ],

  webApiSidebar: [
    'web-api/overview',
    {
      type: 'category',
      label: 'HTTP REST Endpoints',
      collapsed: false,
      items: [
        'web-api/system-and-wifi',
        'web-api/ota-and-slots',
        'web-api/sdcard-firmwares',
      ],
    },
    {
      type: 'category',
      label: 'Real-Time & Network MIDI',
      collapsed: false,
      items: [
        'web-api/websocket',
        'web-api/udp-osc-midi',
      ],
    },
  ],

  layer1Sidebar: [
    'layer1/overview',
    {
      type: 'category',
      label: 'Audio & DSP Core (Core 1)',
      collapsed: false,
      items: [
        'layer1/audio-engine',
        'layer1/ringbuf-events',
        'layer1/dsp-poly',
        'layer1/fx-rack',
        'layer1/advanced-synthesis',
        'layer1/sampler-drums-tuning',
        'layer1/convolver-pitch-graph',
        'layer1/granular-fm-additive-sf2',
        'layer1/automation-morph-generative-mpe',
        'layer1/mixer-usb-link-panel-ui-prof',
        'layer1/sample-slicer-stretch-edit',
        'layer1/wavetable-engine-and-ui',
        'layer1/usb-audio-guitar',
        'layer1/pitch-detect-and-physical',
      ],
    },
    {
      type: 'category',
      label: 'Controls, Display & Touch',
      collapsed: false,
      items: [
        'layer1/controls-widgets',
        'layer1/controls-hardware',
        'layer1/peripheral-utils',
        'layer1/display-graphics',
        'layer1/touch-input',
      ],
    },
    {
      type: 'category',
      label: 'MIDI, Storage & System',
      collapsed: false,
      items: [
        'layer1/usb-midi',
        'layer1/midi-surface-perf',
        'layer1/sequencer-recorder-netmidi',
        'layer1/sdcard-storage',
        'layer1/sdio-link',
        'layer1/multi-slot-ota',
        'layer1/battery-telemetry',
        'layer1/starter-and-examples',
      ],
    },
  ],

  layer2Sidebar: [
    'layer2/overview',
    {
      type: 'category',
      label: 'Virtual Machine & Adapters',
      collapsed: false,
      items: [
        'layer2/fm1-virt-api',
        'layer2/adapters-felucca',
        'layer2/adapters-sloop3-open',
      ],
    },
    {
      type: 'category',
      label: 'Porting Toolchain',
      collapsed: false,
      items: [
        'layer2/p4-port-cli',
      ],
    },
  ],
};

export default sidebars;
