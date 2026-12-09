# SpotifyCharm Studio — Wireless ESP32 Bag Charm & Companion App

**Created by [Tejas Raut](https://github.com/TejasRaut15k)**

A portable **Spotify Now Playing Bag Charm** powered by an **ESP32** and a **2.4" 240×320 SPI TFT** (`320×240` Landscape) paired with an **Offline-Capable Android Companion App** over Bluetooth Low Energy (**BLE**).

<p align="center">
  <img src="docs/images/display_photo.jpg" alt="SpotifyCharm Studio Now Playing on 2.4-inch 240x320 SPI TFT" width="520" />
</p>

<table>
  <tr>
    <td align="center" width="50%">
      <img src="docs/images/standby_clock.jpg" alt="Standby Clock Mode on 2.4-inch TFT" width="100%" /><br/>
      <sub><b>Standby Clock Mode (Idle / Offline)</b></sub>
    </td>
    <td align="center" width="50%">
      <img src="docs/images/display_heatwaves.jpg" alt="SpotifyCharm Studio Now Playing Album Art" width="100%" /><br/>
      <sub><b>Live Track Sync & Album Art</b></sub>
    </td>
  </tr>
</table>

## Live Companion App
- **Open on Android Chrome:** **[https://tejasraut15k.github.io/spotify-charm-studio/](https://tejasraut15k.github.io/spotify-charm-studio/)**
- Tap **Install** (or Chrome menu **⋮ → Install app**) to save it onto your phone home screen for **offline** use.

---

## What It Does
- **Standalone Wi-Fi Player:** Connects straight to your phone's hotspot or home Wi-Fi, fetches live Spotify track info and 300×300 album artwork, and renders an iOS-inspired dark interface on the `240×320` TFT.
- **Wireless Phone Control (BLE):** Control Play/Pause, Next, and Previous right from your phone with zero extra hardware buttons.
- **Hotspot Switcher:** Scan nearby Wi-Fi networks and save Primary/Secondary hotspots directly to ESP32 flash (`Preferences`) — switch phones or Wi-Fi anytime without a PC.
- **Theme Packs & Custom Theme Builder:** Pick from **7 built-in Theme Packs** (`iOS Dark`, `AMOLED Neon`, `Midnight Violet`, `Sunset Synth`, `Paper Light`, `Ocean Deep`, `Emerald Forest`) or design a **Custom Theme** (Background, Card, Text, Accent) that updates both the app and the Charm display live.
- **Standby Clock:** Automatically shows a clean `HH:MM AM/PM` clock and date whenever Spotify is idle or offline (synced via NTP and your phone's local timezone over BLE).
- **PIN Lock Protection:** Commands require a **4-digit Charm PIN** (default `1234`), and unauthenticated connections are kicked automatically after 15 seconds.

---

## How to Pair & Use (Zero-USB Daily Workflow)
1. **Power the Charm:** Plug your ESP32 into any powerbank, USB charger, or battery. After the creator splash screen, it starts broadcasting Bluetooth as **`SpotifyCharm`**.
2. **Open the App:** Launch **SpotifyCharm Studio** on your Android phone (or open the [website link](https://tejasraut15k.github.io/spotify-charm-studio/) in Chrome).
3. **Pair Over Bluetooth:**
   - Tap **Pair Charm** in the top-right corner and select **`SpotifyCharm`**.
   - The app automatically authenticates with your saved PIN (`1234` default) and syncs your phone's local time and current track/artwork.
4. **Switch Hotspots Anytime:**
   - Open the **Hotspot** tab → tap **Scan Nearby** (or type your network name) → enter the password → tap **Save to Slot 1 & Connect**.
5. **Customize & Secure:**
   - Use **Theme** to switch Theme Packs, build custom colors, adjust scroll/refresh speed, or toggle Standby Clock.
   - Use **Status** to view Wi-Fi RSSI, IP, Spotify API status, and change your 4-digit **Charm PIN**.
   - *Tip:* If another device stays connected, hold the Charm's **`BOOT`** button (`GPIO 0`) for **2 seconds** to kick connected devices and re-pair.

---

## Bill of Materials

| Component | Specification | Notes |
|---|---|---|
| Microcontroller | ESP32 Dev Module (`ESP32-WROOM-32`) | 4 MB Flash (`min_spiffs.csv` partition) |
| Display | 2.4" SPI TFT (`240×320`, `ST7789`, non-touch) | 8-pin SPI interface, configured in `320×240` landscape |
| Connecting Wires | Female-to-Female Dupont jumpers | 8 wires for display |
| Power Source | 5V Powerbank or 3.7V LiPo + TP4056 | Powers board via Micro-USB or `5V`/`GND` pins |
| Buttons | Built-in `BOOT` button (`GPIO 0`) | Optional external buttons for Next / Prev |

---

## Wiring & Pinout

| Display Pin | ESP32 Pin | Function |
|---|---|---|
| `VCC` | `3.3V` | Power (`3.3V` regulated) |
| `GND` | `GND` | Ground |
| `CS` | `GPIO 5` | Chip Select |
| `RESET / RST` | `GPIO 4` | Hardware Reset |
| `A0 / DC` | `GPIO 2` | Data / Command select |
| `SDA / MOSI` | `GPIO 23` | SPI Data out |
| `SCK / SCLK` | `GPIO 18` | SPI Clock |
| `LED / BLK` | `3.3V` | Backlight power |

### Hardware Controls

| Pin | Action | Behavior |
|---|---|---|
| `GPIO 0` (`BOOT`) | Short tap | Play / Pause |
| `GPIO 0` (`BOOT`) | Hold `2s` | Disconnect all BLE clients & restart pairing |
| `GPIO 13` | Press (optional) | Next Track |
| `GPIO 14` | Press (optional) | Previous Track |

---

## Build & Flash BLE Firmware (One-Time USB Step)

This repository includes the full ESP32 BLE firmware source (`src/main.cpp` + `platformio.ini`) and the Android Companion PWA source (`companion-app/src/`).

Run **`setup.bat`** on Windows (one-click app install + firmware flash + local launch), or build manually:

### 1. Build & Flash ESP32 BLE Firmware
Open the repository root directly in VS Code with **PlatformIO**, or run:
```bash
pio run -t upload
```
After flashing once, unplug from USB and manage Wi-Fi, Theme Packs, PIN, and Standby Clock wirelessly from the Android app.

### 2. Build Companion Web App (Optional Local Build)
```bash
cd companion-app
npm install
npm run build
```

---

## Hardware & Stability Design Notes
- **2.4" 240×320 Landscape & Color Calibration:** Built for `240×320` SPI TFT (`ST7789`) panels in locked `320×240` landscape (`setRotation(1)`) with `-DTFT_RGB_ORDER=TFT_BGR` and `TJpgDec.setSwapBytes(true)`.
- **Dual-Radio Stability:** Keeps `WiFi.setSleep(false)` and caps TX power (default `8.5 dBm`, tunable `2–11 dBm` in the app) alongside low-power `NimBLE` so `3.3V` stays steady without screen flicker.
- **Thread-Safe BLE & Chunked Sync:** BLE writes queue safely into the Arduino main loop, and status notifications frame/chunk cleanly for any Android BLE MTU size.

---

## Troubleshooting

| Issue | Cause | Solution |
|---|---|---|
| `GATT Operation failed` on Android | Laptop/phone holds old pairing | Remove `SpotifyCharm` from Windows Bluetooth settings or hold `BOOT` for `2s` on the Charm |
| `"Charm locked"` error | PIN mismatch | Enter the Charm PIN (default `1234`) when prompted |
| White screen / flickering | Weak 3.3V supply or USB cable | Use a good data/power cable and lower TX power in the **Theme** tab |
| `"No device connected"` | No active Spotify playback | Start playing a track on Spotify on your phone or desktop |

---

## Repository Structure

```text
spotify-charm-studio/
├── src/
│   └── main.cpp               # ESP32 BLE firmware: display engine, Theme Packs, Standby Clock, NimBLE & NVS
├── platformio.ini             # Root PlatformIO config (2.4" 240x320 ST7789, min_spiffs partition, NimBLE)
├── companion-app/             # Offline Android PWA (React + Vite + Web Bluetooth)
│   ├── src/App.jsx            # Splash, Remote, Hotspot Switcher, Theme Builder, Status/PIN
│   ├── src/ble/charmBle.js    # Chunked Web Bluetooth GATT client with retry queue
│   ├── src/main.jsx           # PWA entry + service worker registration
│   ├── src/styles.css         # Studio theme styling
│   ├── public/charm-icon.svg  # App & PWA icon
│   ├── index.html             # HTML entry
│   ├── package.json           # Node dependencies & build scripts
│   └── vite.config.js         # Vite + Workbox offline PWA config
├── docs/images/               # Hardware showcase photos (Now Playing & Standby Clock)
├── .github/workflows/         # Auto-deploys companion-app to GitHub Pages
└── setup.bat                  # Windows 1-click setup & flash script
```
