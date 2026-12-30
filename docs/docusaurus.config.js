// @ts-check
import {themes as prismThemes} from 'prism-react-renderer';

/** @type {import('@docusaurus/types').Config} */
const config = {
  title: 'P4-1 Synth',
  tagline: 'Ultra-low-latency ESP32-P4 Synthesizer SDK & Universal M-VAVE FM-1 Compatibility Layer',
  url: 'https://narioinc.github.io',
  baseUrl: '/p4-synth/',
  organizationName: 'narioinc',
  projectName: 'p4-synth',
  trailingSlash: false,
  onBrokenLinks: 'throw',
  markdown: {
    hooks: {
      onBrokenMarkdownLinks: 'warn',
    },
  },
  i18n: {
    defaultLocale: 'en',
    locales: ['en'],
  },
  presets: [
    [
      'classic',
      /** @type {import('@docusaurus/preset-classic').Options} */
      ({
        docs: {
          routeBasePath: '/',
          sidebarPath: './sidebars.js',
        },
        blog: false,
        theme: {
          customCss: './src/css/custom.css',
        },
      }),
    ],
  ],
  themes: [
    [
      '@easyops-cn/docusaurus-search-local',
      /** @type {import("@easyops-cn/docusaurus-search-local").PluginOptions} */
      ({
        hashed: true,
        indexBlog: false,
        docsRouteBasePath: '/',
        highlightSearchTermsOnTargetPage: true,
        explicitSearchResultPath: true,
      }),
    ],
  ],
  themeConfig:
    /** @type {import('@docusaurus/preset-classic').ThemeConfig} */
    ({
      image: 'img/p4-synth-poster.svg',
      navbar: {
        title: 'P4-1 Synth',
        items: [
          {
            type: 'docSidebar',
            sidebarId: 'guideSidebar',
            position: 'left',
            label: 'Guide',
          },
          {
            type: 'docSidebar',
            sidebarId: 'hardwareSidebar',
            position: 'left',
            label: 'Hardware & BOM',
          },
          {
            type: 'docSidebar',
            sidebarId: 'layer1Sidebar',
            position: 'left',
            label: 'Layer 1 SDK',
          },
          {
            type: 'docSidebar',
            sidebarId: 'layer2Sidebar',
            position: 'left',
            label: 'Layer 2 FM-1',
          },
          {
            type: 'docSidebar',
            sidebarId: 'synthsSidebar',
            position: 'left',
            label: 'Default Synths',
          },
          {
            type: 'docSidebar',
            sidebarId: 'p4ToolsSidebar',
            position: 'left',
            label: 'p4-tools',
          },
          {
            type: 'docSidebar',
            sidebarId: 'webApiSidebar',
            position: 'left',
            label: 'Web API',
          },
          {
            href: 'https://github.com/narioinc/p4-synth',
            label: 'GitHub',
            position: 'right',
          },
        ],
      },
      footer: {
        style: 'dark',
        copyright: `Copyright © ${new Date().getFullYear()} P4-1 Synth Project.`,
      },
      prism: {
        theme: prismThemes.github,
        darkTheme: prismThemes.dracula,
        additionalLanguages: ['bash', 'c', 'cpp', 'cmake', 'python'],
      },
    }),
};

export default config;
