/** @type {import('@docusaurus/plugin-content-docs').SidebarsConfig} */
const sidebars = {
  mainSidebar: [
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
      label: 'Layer 1 Native SDK',
      collapsed: false,
      items: [
        'layer1/overview',
        'layer1/audio-engine',
        'layer1/ringbuf-events',
        'layer1/dsp-poly',
        'layer1/controls-widgets',
        'layer1/controls-hardware',
        'layer1/display-graphics',
        'layer1/touch-input',
        'layer1/usb-midi',
        'layer1/sdcard-storage',
        'layer1/sdio-link',
        'layer1/multi-slot-ota',
        'layer1/starter-and-examples',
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
    {
      type: 'category',
      label: 'Layer 2 FM-1 Porting',
      collapsed: false,
      items: [
        'layer2/overview',
        'layer2/fm1-virt-api',
        'layer2/adapters-felucca',
        'layer2/adapters-sloop3-open',
        'layer2/p4-port-cli',
      ],
    },
    'building',
    'roadmap',
  ],
};

export default sidebars;
