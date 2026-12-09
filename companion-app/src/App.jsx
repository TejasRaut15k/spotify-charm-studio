import React, { useEffect, useMemo, useRef, useState } from 'react';
import {
  Activity,
  Bluetooth,
  BluetoothConnected,
  Clock,
  Download,
  ExternalLink,
  Eye,
  EyeOff,
  Github,
  Lock,
  Music2,
  Palette,
  Pause,
  Play,
  RefreshCw,
  RotateCcw,
  SkipBack,
  SkipForward,
  Sliders,
  Wifi,
} from 'lucide-react';
import { CharmBleClient, isWebBluetoothSupported } from './ble/charmBle';

const CREATOR_NAME = 'Tejas Raut';
const GITHUB_APP_REPO = 'https://github.com/TejasRaut15k/spotify-charm-studio';
const GITHUB_CHARM_REPO = 'https://github.com/TejasRaut15k/spotify-back-charm';

const SWATCHES = [
  { name: 'Spotify Green', hex: '#1DB954' },
  { name: 'Electric Cyan', hex: '#06B6D4' },
  { name: 'Violet', hex: '#C084FC' },
  { name: 'Sunset Coral', hex: '#F97316' },
  { name: 'Rose', hex: '#F43F5E' },
  { name: 'Silver', hex: '#E5E5EA' },
];

const THEME_PACKS = [
  { id: 0, name: 'iOS Dark', bg: '#202024', card: '#2C2C30', text: '#F5F5F7', accent: '#1DB954', scrollMs: 350, pollMs: 2000, abar: true },
  { id: 1, name: 'AMOLED Neon', bg: '#000000', card: '#141418', text: '#FFFFFF', accent: '#06B6D4', scrollMs: 260, pollMs: 1500, abar: true },
  { id: 2, name: 'Midnight Violet', bg: '#120F24', card: '#1E1938', text: '#F5F3FF', accent: '#C084FC', scrollMs: 320, pollMs: 2000, abar: true },
  { id: 3, name: 'Sunset Synth', bg: '#1C1214', card: '#2B1B1E', text: '#FFF7ED', accent: '#F97316', scrollMs: 360, pollMs: 2000, abar: true },
  { id: 4, name: 'Paper Light', bg: '#F3F4F6', card: '#E5E7EB', text: '#111827', accent: '#16A34A', scrollMs: 350, pollMs: 2500, abar: true },
  { id: 5, name: 'Ocean Deep', bg: '#0B172A', card: '#132440', text: '#F0F9FF', accent: '#38BDF8', scrollMs: 300, pollMs: 2000, abar: true },
  { id: 6, name: 'Emerald Forest', bg: '#091914', card: '#102B22', text: '#ECFDF5', accent: '#34D399', scrollMs: 340, pollMs: 2000, abar: true },
  { id: 7, name: 'Custom Theme', bg: '#18181F', card: '#23232D', text: '#F5F5F7', accent: '#1DB954', scrollMs: 350, pollMs: 2000, abar: true },
];

const DEFAULT_STATE = {
  title: 'Blinding Lights',
  artist: 'The Weeknd',
  album: 'After Hours',
  art: 'ab67616d00001e028863bc11d2aa12b54f5aeb36',
  playing: false,
  prog: 64,
  dur: 200,
  wifi: false,
  ssid: '',
  rssi: 0,
  ip: '',
  http: 0,
  noDev: false,
  theme: 0,
  accent: '#1DB954',
  scrollMs: 350,
  pollMs: 2000,
  txDbm: 8,
  abar: true,
  clockIdle: true,
  clockOn: false,
  s1: '',
  s2: '',
};

const HOTSPOT_HISTORY_KEY = 'charm_hotspot_history_v1';
const CHARM_PIN_KEY = 'charm_pin_v1';

function resolveArtUrl(art) {
  if (!art) return '';
  if (art.startsWith('http://') || art.startsWith('https://')) return art;
  return `https://i.scdn.co/image/${art}`;
}

function formatClock(sec) {
  const safe = Math.max(0, Math.floor(sec || 0));
  const m = Math.floor(safe / 60);
  const s = safe % 60;
  return `${m}:${String(s).padStart(2, '0')}`;
}

function explainHttp(code) {
  if (!code) return 'Waiting for first poll';
  if (code === 200) return '200 OK — Track synced';
  if (code === 204) return '204 Idle — Standby active';
  if (code === 404) return '404 — Open Spotify on phone';
  if (code === 401) return '401 — Refreshing token';
  if (code === 403) return '403 — Requires Spotify Premium';
  if (code === 411) return '411 — Missing Content-Length';
  return `HTTP ${code}`;
}

export default function App() {
  const bleRef = useRef(null);
  if (!bleRef.current) bleRef.current = new CharmBleClient();

  const [showSplash, setShowSplash] = useState(true);
  const [tab, setTab] = useState('remote');
  const [connected, setConnected] = useState(false);
  const [demoMode, setDemoMode] = useState(false);
  const [connecting, setConnecting] = useState(false);
  const [errorMsg, setErrorMsg] = useState('');
  const [toast, setToast] = useState('');

  const [charm, setCharm] = useState(DEFAULT_STATE);

  // Wi-Fi form state
  const [wifiSlot, setWifiSlot] = useState(1);
  const [wifiSsid, setWifiSsid] = useState('');
  const [wifiPass, setWifiPass] = useState('');
  const [showPass, setShowPass] = useState(false);
  const [scanningWifi, setScanningWifi] = useState(false);
  const [scannedNetworks, setScannedNetworks] = useState([]);
  const [savedHotspots, setSavedHotspots] = useState(() => {
    try {
      return JSON.parse(localStorage.getItem(HOTSPOT_HISTORY_KEY) || '[]');
    } catch {
      return [];
    }
  });

  // Theme & tuning state
  const [themeId, setThemeId] = useState(0);
  const [accent, setAccent] = useState('#1DB954');
  const [customBg, setCustomBg] = useState('#18181F');
  const [customCard, setCustomCard] = useState('#23232D');
  const [customTxt, setCustomTxt] = useState('#F5F5F7');
  const [scrollMs, setScrollMs] = useState(350);
  const [pollMs, setPollMs] = useState(2000);
  const [txDbm, setTxDbm] = useState(8);
  const [accentBar, setAccentBar] = useState(true);
  const [clockIdle, setClockIdle] = useState(true);
  const [installPrompt, setInstallPrompt] = useState(null);

  // Security PIN state
  const [charmPin, setCharmPin] = useState(() => localStorage.getItem(CHARM_PIN_KEY) || '1234');
  const [pinInput, setPinInput] = useState(() => localStorage.getItem(CHARM_PIN_KEY) || '1234');
  const [newPinInput, setNewPinInput] = useState('');
  const [authError, setAuthError] = useState(false);
  const [artLoadFailed, setArtLoadFailed] = useState(false);

  const showToast = (msg) => {
    setToast(msg);
    setTimeout(() => setToast(''), 2400);
  };

  // Auto-hide creator splash after 1.6s
  useEffect(() => {
    const t = setTimeout(() => setShowSplash(false), 1600);
    return () => clearTimeout(t);
  }, []);

  // Capture Chrome PWA install prompt
  useEffect(() => {
    const handler = (e) => {
      e.preventDefault();
      setInstallPrompt(e);
    };
    window.addEventListener('beforeinstallprompt', handler);
    return () => window.removeEventListener('beforeinstallprompt', handler);
  }, []);

  // Apply live Theme Pack or Custom Theme colors
  useEffect(() => {
    const pack = THEME_PACKS[themeId] || THEME_PACKS[0];
    const isCustom = themeId === 7;
    const isLight = themeId === 4;
    document.documentElement.style.setProperty('--accent', accent);
    document.documentElement.style.setProperty('--bg', isCustom ? customBg : isLight ? '#E5E7EB' : '#0F0F13');
    document.documentElement.style.setProperty('--surface', isCustom ? customBg : isLight ? '#FFFFFF' : pack.bg);
    document.documentElement.style.setProperty('--surface-2', isCustom ? customCard : pack.card);
    document.documentElement.style.setProperty('--text', isCustom ? customTxt : pack.text);
    document.documentElement.style.setProperty('--muted', isLight ? '#4B5563' : '#9898A6');
  }, [accent, themeId, customBg, customCard, customTxt]);

  // Smooth local progress ticker
  useEffect(() => {
    if (!charm.playing) return undefined;
    const id = setInterval(() => {
      setCharm((prev) => ({
        ...prev,
        prog: prev.prog < prev.dur ? prev.prog + 1 : prev.prog,
      }));
    }, 1000);
    return () => clearInterval(id);
  }, [charm.playing]);

  // Wire BLE callbacks once
  useEffect(() => {
    const client = bleRef.current;
    client.onStatus = (data) => {
      if (data.authErr) {
        setAuthError(true);
        setErrorMsg('Charm locked: enter the correct 4-digit PIN.');
        return;
      }
      if (Array.isArray(data.scan)) {
        setScannedNetworks(data.scan);
        setScanningWifi(false);
        showToast(`Found ${data.scan.length} Wi-Fi networks`);
        return;
      }
      if (data.boot) return;
      setAuthError(false);
      setCharm((prev) => ({ ...prev, ...data }));
      if (typeof data.theme === 'number') setThemeId(data.theme);
      if (data.accent) setAccent(data.accent);
      if (data.bg) setCustomBg(data.bg);
      if (data.card) setCustomCard(data.card);
      if (data.txt) setCustomTxt(data.txt);
      if (typeof data.scrollMs === 'number') setScrollMs(data.scrollMs);
      if (typeof data.pollMs === 'number') setPollMs(data.pollMs);
      if (typeof data.txDbm === 'number') setTxDbm(data.txDbm);
      if (typeof data.abar === 'boolean') setAccentBar(data.abar);
      if (typeof data.clockIdle === 'boolean') setClockIdle(data.clockIdle);
    };
    client.onDisconnect = () => {
      setConnected(false);
      showToast('Charm disconnected');
    };
    return () => {
      client.disconnect();
    };
  }, []);

  const artUrl = useMemo(() => resolveArtUrl(charm.art), [charm.art]);

  useEffect(() => {
    setArtLoadFailed(false);
  }, [artUrl]);

  const canSend = connected || demoMode;
  const pct = useMemo(() => {
    if (!charm.dur) return 0;
    return Math.min(100, Math.round((charm.prog / charm.dur) * 100));
  }, [charm.prog, charm.dur]);

  async function handleConnect() {
    setErrorMsg('');
    if (connected) {
      await bleRef.current.disconnect();
      setConnected(false);
      return;
    }
    setConnecting(true);
    try {
      await bleRef.current.connect();
      setDemoMode(false);
      setConnected(true);
      setAuthError(false);
      await bleRef.current.sendCommand({ op: 'auth', pin: charmPin });
      const epoch = Math.floor(Date.now() / 1000);
      const tz = -new Date().getTimezoneOffset() * 60;
      await bleRef.current.sendCommand({ op: 'time', pin: charmPin, epoch, tz });
      showToast('Connected & synced');
    } catch (err) {
      setErrorMsg(err?.message || 'Could not pair with SpotifyCharm');
    } finally {
      setConnecting(false);
    }
  }

  async function sendOp(payload, okText) {
    setErrorMsg('');
    if (demoMode) {
      if (payload.op === 'toggle') {
        setCharm((p) => ({ ...p, playing: !p.playing }));
      } else if (payload.op === 'next') {
        setCharm((p) => ({ ...p, title: 'Starboy', artist: 'The Weeknd', album: 'Starboy', prog: 0 }));
      } else if (payload.op === 'prev') {
        setCharm((p) => ({ ...p, title: 'Save Your Tears', artist: 'The Weeknd', album: 'After Hours', prog: 0 }));
      } else if (payload.op === 'wifi') {
        setCharm((p) => ({
          ...p,
          wifi: true,
          ssid: payload.ssid,
          rssi: -52,
          ip: '192.168.43.105',
          [payload.slot === 2 ? 's2' : 's1']: payload.ssid,
        }));
      } else if (payload.op === 'tune') {
        setCharm((p) => ({ ...p, ...payload }));
      }
      if (okText) showToast(okText);
      return;
    }
    try {
      await bleRef.current.sendCommand({ ...payload, pin: charmPin });
      if (okText) showToast(okText);
    } catch (err) {
      setErrorMsg(err?.message || 'Command failed');
    }
  }

  async function handleSaveWifi(e) {
    e.preventDefault();
    const cleanSsid = wifiSsid.trim();
    if (!cleanSsid) {
      setErrorMsg('Enter your hotspot or Wi-Fi name first.');
      return;
    }
    const nextHist = [
      { ssid: cleanSsid, pass: wifiPass },
      ...savedHotspots.filter((h) => h.ssid !== cleanSsid),
    ].slice(0, 5);
    setSavedHotspots(nextHist);
    localStorage.setItem(HOTSPOT_HISTORY_KEY, JSON.stringify(nextHist));

    await sendOp(
      { op: 'wifi', slot: wifiSlot, ssid: cleanSsid, pass: wifiPass },
      `Sent Slot ${wifiSlot}: ${cleanSsid}`
    );
  }

  async function applyTuning(overrides = {}) {
    const nextTheme = overrides.theme ?? themeId;
    const next = {
      op: 'tune',
      theme: nextTheme,
      accent: overrides.accent ?? accent,
      scrollMs: overrides.scrollMs ?? scrollMs,
      pollMs: overrides.pollMs ?? pollMs,
      txDbm: overrides.txDbm ?? txDbm,
      abar: overrides.abar ?? accentBar,
      clockIdle: overrides.clockIdle ?? clockIdle,
    };
    if (nextTheme === 7) {
      next.bg = overrides.bg ?? customBg;
      next.card = overrides.card ?? customCard;
      next.txt = overrides.txt ?? customTxt;
    }
    await sendOp(next, 'Saved tuning to Charm');
  }

  async function handleInstallApp() {
    if (!installPrompt) return;
    installPrompt.prompt();
    const res = await installPrompt.userChoice;
    if (res?.outcome === 'accepted') {
      setInstallPrompt(null);
      showToast('App installed!');
    }
  }

  return (
    <div className="app-shell">
      {/* Animated Creator Splash Screen */}
      {showSplash && (
        <div className="splash-screen" onClick={() => setShowSplash(false)}>
          <img src="./charm-icon.svg" alt="SpotifyCharm logo" className="splash-logo" />
          <h2 className="splash-title">SpotifyCharm Studio</h2>
          <p className="splash-author">
            Created by <strong>{CREATOR_NAME}</strong>
          </p>
          <a
            href={GITHUB_APP_REPO}
            target="_blank"
            rel="noreferrer"
            className="splash-link"
            onClick={(e) => e.stopPropagation()}
          >
            <Github size={14} />
            github.com/TejasRaut15k/spotify-charm-studio
          </a>
        </div>
      )}

      {/* Top Bar */}
      <header className="topbar">
        <div className="brand">
          <img src="./charm-icon.svg" alt="SpotifyCharm" className="brand-icon" />
          <div style={{ minWidth: 0 }}>
            <h1>SpotifyCharm</h1>
            <small>
              {connected
                ? `BLE Linked • ${charm.wifi ? charm.ssid : 'No Wi-Fi'}`
                : demoMode
                  ? 'Demo Mode • UI Preview'
                  : `by ${CREATOR_NAME}`}
            </small>
          </div>
        </div>

        <div style={{ display: 'flex', gap: 8, alignItems: 'center' }}>
          {installPrompt && (
            <button className="btn-secondary" onClick={handleInstallApp} title="Install Offline App">
              <Download size={15} />
              Install
            </button>
          )}
          <button
            className={`conn-btn ${connected ? 'connected' : ''}`}
            onClick={handleConnect}
            disabled={connecting}
          >
            {connected ? <BluetoothConnected size={16} /> : <Bluetooth size={16} />}
            {connecting ? 'Pairing...' : connected ? 'Connected' : 'Pair Charm'}
          </button>
        </div>
      </header>

      {/* Browser Notice / Demo Switcher */}
      {!connected && (
        <div className={`banner ${!isWebBluetoothSupported() ? 'warn' : ''}`}>
          <span>
            {isWebBluetoothSupported()
              ? 'Power on your Charm & tap Pair Charm, or preview UI:'
              : 'Web Bluetooth requires Android Chrome (HTTPS or localhost).'}
          </span>
          <button
            className="btn-secondary"
            onClick={() => {
              setDemoMode((v) => !v);
              showToast(demoMode ? 'Exited Demo Mode' : 'Demo Mode enabled');
            }}
          >
            {demoMode ? 'Stop Demo' : 'Try Demo'}
          </button>
        </div>
      )}

      {errorMsg && (
        <div className="banner error">
          <span>{errorMsg}</span>
        </div>
      )}

      {connected && authError && (
        <section className="card">
          <div className="card-title">
            <span><Lock size={14} style={{ verticalAlign: 'middle', marginRight: 6 }} />Unlock Charm</span>
            <span>PIN Required</span>
          </div>
          <div className="input-row">
            <input
              type="password"
              inputMode="numeric"
              value={pinInput}
              onChange={(e) => setPinInput(e.target.value)}
              placeholder="Enter 4-digit PIN (default 1234)"
            />
          </div>
          <button
            type="button"
            className="btn-primary"
            onClick={async () => {
              const p = pinInput.trim();
              setCharmPin(p);
              localStorage.setItem(CHARM_PIN_KEY, p);
              setErrorMsg('');
              await bleRef.current.sendCommand({ op: 'auth', pin: p });
              const epoch = Math.floor(Date.now() / 1000);
              const tz = -new Date().getTimezoneOffset() * 60;
              await bleRef.current.sendCommand({ op: 'time', pin: p, epoch, tz });
            }}
          >
            Unlock Charm
          </button>
        </section>
      )}

      {/* TAB 1: REMOTE */}
      {tab === 'remote' && (
        <section className="charm-player-card">
          {artUrl && !artLoadFailed && (
            <div className="player-ambient" style={{ backgroundImage: `url(${artUrl})` }} />
          )}

          <div className="player-content">
            <div className="card-title">
              <span className="live-pill">
                {charm.playing ? (
                  <span className="eq-bars" aria-hidden="true">
                    <span /><span /><span />
                  </span>
                ) : (
                  <span className="live-dot" />
                )}
                {charm.clockOn ? 'Standby Clock' : charm.playing ? 'Playing' : 'Now Playing'}
              </span>
              <div style={{ display: 'flex', alignItems: 'center', gap: 6 }}>
                <button
                  type="button"
                  className="icon-btn"
                  disabled={!canSend}
                  onClick={() => {
                    const nextShow = !charm.clockOn;
                    if (demoMode) setCharm((p) => ({ ...p, clockOn: nextShow }));
                    sendOp({ op: 'clock', show: nextShow }, nextShow ? 'Clock view' : 'Player view');
                  }}
                  title="Toggle Standby Clock"
                >
                  <Clock size={15} />
                </button>
                <span>{charm.wifi ? `${charm.rssi} dBm` : 'Offline'}</span>
                <button
                  type="button"
                  className="icon-btn"
                  disabled={!canSend}
                  onClick={() => sendOp({ op: 'sync' }, 'Syncing Spotify...')}
                  title="Force Spotify Sync"
                >
                  <RefreshCw size={15} />
                </button>
              </div>
            </div>

            <div className="hero-art-wrap">
              <div className="hero-art-box">
                {artUrl && !artLoadFailed ? (
                  <img
                    className="hero-art-img"
                    src={artUrl}
                    alt={`${charm.title} cover`}
                    onError={() => setArtLoadFailed(true)}
                  />
                ) : (
                  <div className={`vinyl-disc ${charm.playing ? 'spin' : ''}`} />
                )}
              </div>
            </div>

            <div className="track-meta">
              <h2>{charm.title || 'Not Playing'}</h2>
              <p>{charm.artist || 'Waiting'}</p>
              {charm.album && <span className="track-album">{charm.album}</span>}
            </div>

            <div>
              <div className="progress-track">
                <div className="progress-fill" style={{ width: `${pct}%` }} />
              </div>
              <div className="progress-times">
                <span>{formatClock(charm.prog)}</span>
                <span>-{formatClock((charm.dur || 0) - (charm.prog || 0))}</span>
              </div>
            </div>

            {charm.noDev && (
              <div className="banner warn">
                <span>No active Spotify device — open Spotify on your phone to wake playback.</span>
              </div>
            )}

            <div className="transport-row">
              <button
                className="ctrl-btn"
                disabled={!canSend}
                onClick={() => sendOp({ op: 'prev' }, 'Previous track')}
                aria-label="Previous track"
              >
                <SkipBack size={22} />
              </button>

              <button
                className="ctrl-btn primary"
                disabled={!canSend}
                onClick={() => sendOp({ op: 'toggle' }, charm.playing ? 'Paused' : 'Playing')}
                aria-label="Play or Pause"
              >
                {charm.playing ? <Pause size={28} /> : <Play size={28} style={{ marginLeft: 3 }} />}
              </button>

              <button
                className="ctrl-btn"
                disabled={!canSend}
                onClick={() => sendOp({ op: 'next' }, 'Next track')}
                aria-label="Next track"
              >
                <SkipForward size={22} />
              </button>
            </div>
          </div>
        </section>
      )}

      {/* TAB 2: WI-FI HOTSPOT SWITCHER */}
      {tab === 'wifi' && (
        <section className="card">
          <div className="card-title">
            <span>Hotspot & Wi-Fi Switcher</span>
            <button
              type="button"
              className="btn-secondary"
              disabled={!canSend || scanningWifi}
              onClick={async () => {
                if (demoMode) {
                  setScannedNetworks(['Hotspot_Network', 'Local_WiFi']);
                  showToast('Demo scan complete');
                  return;
                }
                setScanningWifi(true);
                await sendOp({ op: 'scan_wifi' }, 'Scanning nearby Wi-Fi...');
                setTimeout(() => setScanningWifi(false), 6000);
              }}
            >
              <Wifi size={14} />
              {scanningWifi ? 'Scanning...' : 'Scan Nearby'}
            </button>
          </div>

          {scannedNetworks.length > 0 && (
            <div className="field">
              <label>Nearby Networks (Tap to Select)</label>
              <div className="chips">
                {scannedNetworks.map((ssid) => (
                  <button
                    key={ssid}
                    type="button"
                    className="chip"
                    onClick={() => setWifiSsid(ssid)}
                  >
                    {ssid}
                  </button>
                ))}
              </div>
            </div>
          )}

          <div className="slot-tabs">
            <button
              type="button"
              className={`slot-pill ${wifiSlot === 1 ? 'active' : ''}`}
              onClick={() => setWifiSlot(1)}
            >
              Slot 1 • Primary Network
              <span>{charm.s1 || 'Not configured'}</span>
            </button>
            <button
              type="button"
              className={`slot-pill ${wifiSlot === 2 ? 'active' : ''}`}
              onClick={() => setWifiSlot(2)}
            >
              Slot 2 • Secondary Network
              <span>{charm.s2 || 'Not configured'}</span>
            </button>
          </div>

          <form onSubmit={handleSaveWifi} style={{ display: 'flex', flexDirection: 'column', gap: 12 }}>
            <div className="field">
              <label>Wi-Fi / Hotspot Name (SSID)</label>
              <div className="input-row">
                <input
                  value={wifiSsid}
                  onChange={(e) => setWifiSsid(e.target.value)}
                  placeholder="Enter Wi-Fi or Hotspot name"
                />
              </div>
            </div>

            <div className="field">
              <label>Password</label>
              <div className="input-row">
                <input
                  type={showPass ? 'text' : 'password'}
                  value={wifiPass}
                  onChange={(e) => setWifiPass(e.target.value)}
                  placeholder="Enter network password"
                />
                <button
                  type="button"
                  className="icon-btn"
                  onClick={() => setShowPass((v) => !v)}
                  aria-label="Toggle password visibility"
                >
                  {showPass ? <EyeOff size={18} /> : <Eye size={18} />}
                </button>
              </div>
            </div>

            <button className="btn-primary" type="submit" disabled={!canSend}>
              <Wifi size={18} />
              Save to Slot {wifiSlot} & Connect
            </button>
          </form>

          {savedHotspots.length > 0 && (
            <div className="field">
              <label>Previously Used on This Phone</label>
              <div className="chips">
                {savedHotspots.map((item) => (
                  <button
                    key={item.ssid}
                    type="button"
                    className="chip"
                    onClick={() => {
                      setWifiSsid(item.ssid);
                      setWifiPass(item.pass || '');
                    }}
                  >
                    {item.ssid}
                  </button>
                ))}
              </div>
            </div>
          )}

          <button
            type="button"
            className="btn-secondary"
            disabled={!canSend}
            onClick={() => sendOp({ op: 'reset_wifi' }, 'Cleared saved Wi-Fi slots')}
          >
            <RotateCcw size={15} />
            Clear Saved Wi-Fi Slots
          </button>
        </section>
      )}

      {/* TAB 3: LIVE TUNER */}
      {tab === 'tune' && (
        <section className="card">
          <div className="card-title">
            <span>Theme Packs & Live Tuner</span>
            <span>Saved to Flash</span>
          </div>

          <div className="field">
            <label>Choose Theme Pack (Updates Full Charm Display)</label>
            <div className="theme-grid">
              {THEME_PACKS.map((p) => (
                <button
                  key={p.id}
                  type="button"
                  className={`theme-card ${themeId === p.id ? 'active' : ''}`}
                  style={{ background: p.bg, color: p.text }}
                  onClick={() => {
                    setThemeId(p.id);
                    if (p.id !== 7) {
                      setAccent(p.accent);
                      setScrollMs(p.scrollMs);
                      setPollMs(p.pollMs);
                      setAccentBar(p.abar);
                    }
                    if (canSend) {
                      applyTuning(
                        p.id === 7
                          ? { theme: 7, bg: customBg, card: customCard, txt: customTxt, accent }
                          : { theme: p.id, accent: p.accent, scrollMs: p.scrollMs, pollMs: p.pollMs, abar: p.abar }
                      );
                    }
                  }}
                >
                  <span>{p.name}</span>
                  <span className="theme-dots">
                    <span className="theme-dot" style={{ background: p.card }} />
                    <span className="theme-dot" style={{ background: p.accent }} />
                  </span>
                </button>
              ))}
            </div>
          </div>

          {themeId === 7 && (
            <div className="field">
              <label><Palette size={13} style={{ verticalAlign: 'middle', marginRight: 5 }} />Custom Theme Builder</label>
              <div className="custom-color-grid">
                <label className="color-picker-tile">
                  <span>Background</span>
                  <input type="color" value={customBg} onChange={(e) => setCustomBg(e.target.value.toUpperCase())} />
                </label>
                <label className="color-picker-tile">
                  <span>Card</span>
                  <input type="color" value={customCard} onChange={(e) => setCustomCard(e.target.value.toUpperCase())} />
                </label>
                <label className="color-picker-tile">
                  <span>Text</span>
                  <input type="color" value={customTxt} onChange={(e) => setCustomTxt(e.target.value.toUpperCase())} />
                </label>
                <label className="color-picker-tile">
                  <span>Accent</span>
                  <input type="color" value={accent} onChange={(e) => setAccent(e.target.value.toUpperCase())} />
                </label>
              </div>
            </div>
          )}

          <div className="field">
            <label>Quick Accent Override</label>
            <div className="swatches">
              {SWATCHES.map((s) => (
                <button
                  key={s.hex}
                  type="button"
                  className={`swatch ${accent.toUpperCase() === s.hex ? 'active' : ''}`}
                  style={{ background: s.hex }}
                  title={s.name}
                  onClick={() => {
                    setAccent(s.hex);
                    if (canSend) applyTuning({ accent: s.hex });
                  }}
                />
              ))}
              <input
                type="color"
                value={accent}
                onChange={(e) => setAccent(e.target.value.toUpperCase())}
                style={{ width: 34, height: 34, border: 'none', background: 'transparent' }}
                title="Custom Accent"
              />
            </div>
          </div>

          <div className="toggle-row">
            <span>Colorize Progress Bar on TFT</span>
            <input
              type="checkbox"
              checked={accentBar}
              onChange={(e) => {
                setAccentBar(e.target.checked);
                if (canSend) applyTuning({ abar: e.target.checked });
              }}
              style={{ width: 20, height: 20, accentColor: accent }}
            />
          </div>

          <div className="toggle-row">
            <span>Show Standby Clock when Idle</span>
            <input
              type="checkbox"
              checked={clockIdle}
              onChange={(e) => {
                setClockIdle(e.target.checked);
                if (canSend) applyTuning({ clockIdle: e.target.checked });
              }}
              style={{ width: 20, height: 20, accentColor: accent }}
            />
          </div>

          <div className="slider-row">
            <div className="slider-head">
              <span>Title Marquee Speed</span>
              <strong>{scrollMs} ms</strong>
            </div>
            <input
              type="range"
              min={120}
              max={800}
              step={20}
              value={scrollMs}
              onChange={(e) => setScrollMs(Number(e.target.value))}
            />
          </div>

          <div className="slider-row">
            <div className="slider-head">
              <span>Spotify Refresh Rate</span>
              <strong>{(pollMs / 1000).toFixed(1)} s</strong>
            </div>
            <input
              type="range"
              min={1000}
              max={5000}
              step={250}
              value={pollMs}
              onChange={(e) => setPollMs(Number(e.target.value))}
            />
          </div>

          <div className="slider-row">
            <div className="slider-head">
              <span>Wi-Fi TX Power (3.3V Stability)</span>
              <strong>{txDbm} dBm</strong>
            </div>
            <input
              type="range"
              min={2}
              max={11}
              step={1}
              value={txDbm}
              onChange={(e) => setTxDbm(Number(e.target.value))}
            />
          </div>

          <button className="btn-primary" disabled={!canSend} onClick={() => applyTuning()}>
            <Sliders size={18} />
            Apply & Save Theme to Charm
          </button>
        </section>
      )}

      {/* TAB 4: STATUS, SECURITY & CREATOR */}
      {tab === 'status' && (
        <section className="card">
          <div className="card-title">
            <span>Charm Diagnostics</span>
            <button
              className="btn-secondary"
              disabled={!canSend}
              onClick={() => sendOp({ op: 'status' }, 'Refreshed status')}
            >
              <RefreshCw size={14} /> Refresh
            </button>
          </div>

          <div className="stat-grid">
            <div className="stat-box">
              <small>Wi-Fi Network</small>
              <strong>{charm.wifi ? charm.ssid : 'Disconnected'}</strong>
            </div>
            <div className="stat-box">
              <small>Signal / IP</small>
              <strong>{charm.wifi ? `${charm.rssi} dBm • ${charm.ip}` : '—'}</strong>
            </div>
            <div className="stat-box">
              <small>Spotify API</small>
              <strong>{explainHttp(charm.http)}</strong>
            </div>
            <div className="stat-box">
              <small>Display Mode</small>
              <strong>240×320 Landscape (1)</strong>
            </div>
            <div className="stat-box">
              <small>Slot 1 (Primary)</small>
              <strong>{charm.s1 || 'Not configured'}</strong>
            </div>
            <div className="stat-box">
              <small>Slot 2 (Secondary)</small>
              <strong>{charm.s2 || 'Not configured'}</strong>
            </div>
          </div>

          <div className="field" style={{ marginTop: 4 }}>
            <label>Charm Security PIN (blocks unauthorized devices)</label>
            <div style={{ display: 'flex', gap: 8 }}>
              <div className="input-row" style={{ flex: 1 }}>
                <input
                  type="password"
                  inputMode="numeric"
                  value={newPinInput}
                  onChange={(e) => setNewPinInput(e.target.value)}
                  placeholder={`Current: ${charmPin} — new 4-6 digits`}
                />
              </div>
              <button
                type="button"
                className="btn-secondary"
                disabled={!canSend || newPinInput.trim().length < 4}
                onClick={async () => {
                  const nextP = newPinInput.trim();
                  await sendOp({ op: 'set_pin', newPin: nextP }, 'Charm PIN updated');
                  setCharmPin(nextP);
                  setPinInput(nextP);
                  localStorage.setItem(CHARM_PIN_KEY, nextP);
                  setNewPinInput('');
                }}
              >
                <Lock size={14} /> Set PIN
              </button>
            </div>
            <small style={{ color: 'var(--muted)', fontSize: '0.74rem' }}>
              Hold the Charm&apos;s BOOT button for 2s anytime to kick connected devices &amp; re-pair.
            </small>
          </div>

          <div className="creator-card">
            <div>
              <strong style={{ display: 'block', fontSize: '0.9rem' }}>Created by {CREATOR_NAME}</strong>
              <small style={{ color: 'var(--muted)', fontSize: '0.75rem' }}>
                SpotifyCharm Studio • Open Source
              </small>
            </div>
            <div style={{ display: 'flex', gap: 8 }}>
              <a href={GITHUB_APP_REPO} target="_blank" rel="noreferrer" className="btn-secondary">
                <Github size={14} /> App
              </a>
              <a href={GITHUB_CHARM_REPO} target="_blank" rel="noreferrer" className="btn-secondary">
                <ExternalLink size={14} /> Charm
              </a>
            </div>
          </div>
        </section>
      )}

      {toast && <div className="toast">{toast}</div>}

      {/* Bottom Tab Bar */}
      <nav className="bottom-nav">
        <button className={`nav-item ${tab === 'remote' ? 'active' : ''}`} onClick={() => setTab('remote')}>
          <Music2 size={20} />
          Remote
        </button>
        <button className={`nav-item ${tab === 'wifi' ? 'active' : ''}`} onClick={() => setTab('wifi')}>
          <Wifi size={20} />
          Hotspot
        </button>
        <button className={`nav-item ${tab === 'tune' ? 'active' : ''}`} onClick={() => setTab('tune')}>
          <Sliders size={20} />
          Theme
        </button>
        <button className={`nav-item ${tab === 'status' ? 'active' : ''}`} onClick={() => setTab('status')}>
          <Activity size={20} />
          Status
        </button>
      </nav>
    </div>
  );
}
