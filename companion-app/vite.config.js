import { defineConfig } from 'vite';
import react from '@vitejs/plugin-react';
import { VitePWA } from 'vite-plugin-pwa';

export default defineConfig({
  base: './',
  plugins: [
    react(),
    VitePWA({
      registerType: 'autoUpdate',
      includeAssets: ['charm-icon.svg'],
      manifest: {
        name: 'SpotifyCharm Studio',
        short_name: 'SpotifyCharm',
        description: 'Offline BLE remote, Wi-Fi hotspot switcher, Theme Packs & Standby Clock for your ESP32 Spotify Charm',
        theme_color: '#121216',
        background_color: '#121216',
        display: 'standalone',
        orientation: 'portrait',
        start_url: './',
        scope: './',
        icons: [
          {
            src: 'charm-icon.svg',
            sizes: 'any',
            type: 'image/svg+xml',
            purpose: 'any maskable',
          },
        ],
      },
      workbox: {
        globPatterns: ['**/*.{js,css,html,svg,png,ico,webmanifest}'],
      },
    }),
  ],
});
