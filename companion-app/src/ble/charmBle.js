// BLE GATT UUIDs matching A:\SpotifyCharm-BLE-App\firmware\src\main.cpp
export const CHARM_DEVICE_NAME = 'SpotifyCharm';
export const BLE_SERVICE_UUID = '4fafc201-1fb5-459e-8fcc-c5c9c331914b';
export const BLE_CMD_UUID = 'beb5483e-36e1-4688-b7f5-ea07361b26a8';
export const BLE_STATUS_UUID = 'cba1d466-344c-4be3-ab3f-189f80dd7518';

const encoder = new TextEncoder();
const decoder = new TextDecoder();

function sleep(ms) {
  return new Promise((resolve) => setTimeout(resolve, ms));
}

export function isWebBluetoothSupported() {
  return typeof navigator !== 'undefined' && 'bluetooth' in navigator;
}

export class CharmBleClient {
  constructor() {
    this.device = null;
    this.server = null;
    this.cmdChar = null;
    this.statusChar = null;
    this.onStatus = null;
    this.onDisconnect = null;
    this._writeQueue = Promise.resolve();
    this._rxBuf = '';
    this._boundNotify = this._handleNotify.bind(this);
    this._boundDisconnected = this._handleDisconnected.bind(this);
  }

  async connect() {
    if (!isWebBluetoothSupported()) {
      throw new Error('Web Bluetooth is not available in this browser. Open in Android Chrome (HTTPS or localhost).');
    }

    const device = await navigator.bluetooth.requestDevice({
      filters: [{ name: CHARM_DEVICE_NAME }],
      optionalServices: [BLE_SERVICE_UUID],
    });

    this.device = device;
    device.removeEventListener('gattserverdisconnected', this._boundDisconnected);
    device.addEventListener('gattserverdisconnected', this._boundDisconnected);

    // Retry once automatically if Android throws transient GATT Error 133
    let lastErr = null;
    for (let attempt = 0; attempt < 2; attempt++) {
      try {
        await this._openGatt(device);
        return device.name || CHARM_DEVICE_NAME;
      } catch (err) {
        lastErr = err;
        try {
          if (device.gatt?.connected) device.gatt.disconnect();
        } catch {
          // Ignore
        }
        await sleep(350);
      }
    }
    throw new Error(
      `${lastErr?.message || 'GATT connection failed'}. If another laptop/phone is paired, hold BOOT on the Charm for 2s to reset Bluetooth.`
    );
  }

  async _openGatt(device) {
    this.server = await device.gatt.connect();
    await sleep(250); // Give Android BLE stack time for service discovery

    const service = await this.server.getPrimaryService(BLE_SERVICE_UUID);
    this.cmdChar = await service.getCharacteristic(BLE_CMD_UUID);
    this.statusChar = await service.getCharacteristic(BLE_STATUS_UUID);

    this.statusChar.removeEventListener('characteristicvaluechanged', this._boundNotify);
    this.statusChar.addEventListener('characteristicvaluechanged', this._boundNotify);
    await this.statusChar.startNotifications();
    await sleep(150);

    try {
      const initialVal = await this.statusChar.readValue();
      this._parseAndEmit(initialVal);
    } catch {
      // Initial status will also arrive via notify
    }
  }

  async disconnect() {
    if (this.statusChar) {
      try {
        this.statusChar.removeEventListener('characteristicvaluechanged', this._boundNotify);
        await this.statusChar.stopNotifications();
      } catch {
        // Ignore cleanup errors on closed GATT links
      }
    }
    if (this.device) {
      this.device.removeEventListener('gattserverdisconnected', this._boundDisconnected);
      if (this.device.gatt?.connected) {
        this.device.gatt.disconnect();
      }
    }
    this._resetRefs();
  }

  sendCommand(payload) {
    this._writeQueue = this._writeQueue.then(async () => {
      if (!this.cmdChar || !this.device?.gatt?.connected) {
        throw new Error('Charm is not connected over Bluetooth.');
      }
      const bytes = encoder.encode(JSON.stringify(payload));
      if (typeof this.cmdChar.writeValueWithResponse === 'function') {
        await this.cmdChar.writeValueWithResponse(bytes);
      } else {
        await this.cmdChar.writeValue(bytes);
      }
      await sleep(40);
    });
    const next = this._writeQueue;
    this._writeQueue = next.catch(() => {});
    return next;
  }

  _handleNotify(event) {
    const dv = event.target.value;
    if (!dv) return;
    const chunk = decoder.decode(dv);
    if (!chunk) return;

    // Support both STX/ETX (\x02...\x03) chunked frames and single-packet JSON
    if (!chunk.includes('\x02') && !chunk.includes('\x03') && this._rxBuf.length === 0) {
      this._emitRawJson(chunk);
      return;
    }

    for (let i = 0; i < chunk.length; i++) {
      const ch = chunk[i];
      if (ch === '\x02') {
        this._rxBuf = '';
      } else if (ch === '\x03') {
        const frame = this._rxBuf;
        this._rxBuf = '';
        this._emitRawJson(frame);
      } else {
        this._rxBuf += ch;
        if (this._rxBuf.length > 4096) this._rxBuf = '';
      }
    }
  }

  _parseAndEmit(dataView) {
    if (!dataView) return;
    const raw = decoder.decode(dataView);
    this._emitRawJson(raw);
  }

  _emitRawJson(raw) {
    if (!raw) return;
    try {
      const parsed = JSON.parse(raw);
      if (this.onStatus) this.onStatus(parsed);
    } catch {
      // Ignore partial/malformed frame
    }
  }

  _handleDisconnected() {
    this._resetRefs();
    if (this.onDisconnect) this.onDisconnect();
  }

  _resetRefs() {
    this.server = null;
    this.cmdChar = null;
    this.statusChar = null;
    this._rxBuf = '';
  }
}
