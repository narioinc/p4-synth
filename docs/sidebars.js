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
        'layer1-sdk',
        'layer1-dsp-audio',
        'layer1-controls-display',
      ],
    },
    {
      type: 'category',
      label: 'Layer 2 FM-1 Porting',
      collapsed: false,
      items: [
        'layer2-fm1',
        'porting-guide',
      ],
    },
    'building',
    'roadmap',
  ],
};

export default sidebars;
