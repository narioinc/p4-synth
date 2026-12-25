/** @type {import('@docusaurus/plugin-content-docs').SidebarsConfig} */
const sidebars = {
  guideSidebar: [
    'intro',
    {
      type: 'category',
      label: 'Hardware & Architecture',
      collapsed: false,
      items: [
        'hardware-setup',
        'architecture',
        'transport-and-webui',
        'display-and-knob-sync-optimizations',
        'system-and-dsp-optimizations',
      ],
    },
    'building',
    'roadmap',
  ],

  synthsSidebar: [
    'synths/overview',
    {
      type: 'category',
      label: 'P4-NOVA (Flagship Default)',
      collapsed: false,
      items: [
        'p4-nova/overview',
        'p4-nova/architecture-internals',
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
      ],
    },
    {
      type: 'category',
      label: 'Controls, Display & Touch',
      collapsed: false,
      items: [
        'layer1/controls-widgets',
        'layer1/controls-hardware',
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
