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
      ],
    },
    {
      type: 'category',
      label: 'P4-NOVA Default Synth',
      collapsed: false,
      items: [
        'p4-nova/overview',
        'p4-nova/architecture-internals',
      ],
    },
    'building',
    'roadmap',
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
