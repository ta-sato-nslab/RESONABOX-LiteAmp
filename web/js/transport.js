// トランスポート層: USB MIDI (Web MIDI API) / Bluetooth MIDI (Chrome Web Bluetooth API) / Demo 仮想実機
import {
  LITEAMP_SYSEX_HEAD,
  DEFAULT_SLOT_COLORS,
  decodeLiteAmpSysEx,
  pack7,
  unpack7,
} from './liteamp-midi.js';
import { crc32, IR_SAMPLES, TARGET_SR } from './dsp-models.js';
import { t } from './i18n.js';

export const BLE_MIDI_SERVICE = '03b80e5a-ede8-4b33-a751-6ce34ec4c700';
export const BLE_MIDI_CHAR = '7772e5db-3868-4112-a1a9-f2669d106bf3';

// ---------------------------------------------------------------------------
// BLE-MIDI エンコーダ / デコーダ (MIDI over BLE 1.0 仕様準拠)
// ---------------------------------------------------------------------------
export function encodeBleMidiPackets(midiBytes, maxPayload = 20, nowMs = Date.now()) {
  const ts = nowMs & 0x1fff;
  const hdr = 0x80 | ((ts >> 7) & 0x3f);
  const tsLow = 0x80 | (ts & 0x7f);

  if (midiBytes[0] !== 0xf0) {
    return [Uint8Array.from([hdr, tsLow, ...midiBytes])];
  }

  // SysEx: 先頭 0xF0 と末尾 0xF7 を切り出し、分割パケット化
  const packets = [];
  const inner = midiBytes.subarray(1, midiBytes[midiBytes.length - 1] === 0xf7 ? midiBytes.length - 1 : midiBytes.length);
  let pos = 0;
  let first = true;

  while (pos < inner.length || first) {
    const pkt = [hdr];
    if (first) {
      pkt.push(tsLow, 0xf0);
      first = false;
    }
    const room = maxPayload - pkt.length;
    if (inner.length - pos <= room - 2) {
      // 残りデータ + 終端 (tsLow, 0xF7) がこのパケットに収まる
      while (pos < inner.length) pkt.push(inner[pos++]);
      pkt.push(tsLow, 0xf7);
      packets.push(Uint8Array.from(pkt));
      break;
    } else {
      const take = Math.min(room, inner.length - pos);
      for (let i = 0; i < take; i++) pkt.push(inner[pos++]);
      packets.push(Uint8Array.from(pkt));
    }
  }
  return packets;
}

export class BleMidiParser {
  constructor(onMessage) {
    this.onMessage = onMessage;
    this.inSysex = false;
    this.sysexBuf = [];
    this.runningStatus = 0;
    this.msgBuf = [];
    this.expectedLen = 0;
  }

  static dataLenForStatus(st) {
    const hi = st & 0xf0;
    if (hi === 0xc0 || hi === 0xd0) return 2;
    if (hi >= 0x80 && hi <= 0xe0) return 3;
    if (st === 0xf1 || st === 0xf3) return 2;
    if (st === 0xf2) return 3;
    return 1;
  }

  feed(packet) {
    if (!packet || packet.length < 2) return;
    let i = 1; // byte 0 はヘッダバイト (10xxxxxx)

    while (i < packet.length) {
      const b = packet[i++];
      if (this.inSysex) {
        if ((b & 0x80) === 0) {
          this.sysexBuf.push(b);
          continue;
        }
        // bit7=1: タイムスタンプまたは 0xF7 / リアルタイム
        if (b >= 0xf8) continue; // System Real-Time は無視して継続
        // 次バイトを確認
        if (i < packet.length && packet[i] === 0xf7) {
          this.sysexBuf.push(0xf7);
          this.inSysex = false;
          this.onMessage(Uint8Array.from(this.sysexBuf));
          this.sysexBuf = [];
          i++;
          continue;
        }
        if (b === 0xf7) {
          this.sysexBuf.push(0xf7);
          this.inSysex = false;
          this.onMessage(Uint8Array.from(this.sysexBuf));
          this.sysexBuf = [];
          continue;
        }
        // 別の新規メッセージが割り込んだ場合は SysEx を破棄して新規扱いへ落ちる
        this.inSysex = false;
        this.sysexBuf = [];
      }

      if (b & 0x80) {
        // 新規タイムスタンプの可能性: 次バイトがステータスならこれはタイムスタンプ
        if (i < packet.length && (packet[i] & 0x80)) {
          const st = packet[i++];
          if (st >= 0xf8) continue;
          if (st === 0xf0) {
            this.inSysex = true;
            this.sysexBuf = [0xf0];
            this.runningStatus = 0;
            continue;
          }
          if (st === 0xf7) continue;
          this.runningStatus = st;
          this.expectedLen = BleMidiParser.dataLenForStatus(st);
          this.msgBuf = [st];
          if (this.expectedLen === 1) {
            this.onMessage(Uint8Array.from(this.msgBuf));
            this.msgBuf = [];
          }
        } else if (this.runningStatus) {
          // タイムスタンプの直後にデータバイト (Running Status)
          this.msgBuf = [this.runningStatus];
          this.expectedLen = BleMidiParser.dataLenForStatus(this.runningStatus);
        }
      } else {
        // データバイト
        if (this.msgBuf.length === 0 && this.runningStatus) {
          this.msgBuf = [this.runningStatus];
          this.expectedLen = BleMidiParser.dataLenForStatus(this.runningStatus);
        }
        if (this.msgBuf.length > 0) {
          this.msgBuf.push(b);
          if (this.msgBuf.length >= this.expectedLen) {
            this.onMessage(Uint8Array.from(this.msgBuf));
            this.msgBuf = [];
          }
        }
      }
    }
  }
}

// ---------------------------------------------------------------------------
// 1. USB / OS MIDI (Web MIDI API)
// ---------------------------------------------------------------------------
export async function listWebMidiPorts() {
  if (!navigator.requestMIDIAccess) {
    throw new Error(t('err.webMidiUnsupported'));
  }
  const access = await navigator.requestMIDIAccess({ sysex: true });
  const inputs = [...access.inputs.values()].filter((p) => p.state !== 'disconnected');
  const outputs = [...access.outputs.values()].filter((p) => p.state !== 'disconnected');
  return { access, inputs, outputs };
}

export async function openWebMidiTransport({ inputId, outputId, onMessage, onDisconnect } = {}) {
  const { access, inputs, outputs } = await listWebMidiPorts();
  const findPort = (list, id) => (id ? list.find((p) => p.id === id) : list.find((p) => /resona\s*box/i.test(p.name)) || list[0]);
  const input = findPort(inputs, inputId);
  const output = findPort(outputs, outputId);
  if (!input || !output) {
    throw new Error(t('err.noMidiPort'));
  }
  await Promise.all([input.open?.(), output.open?.()].filter(Boolean));
  input.onmidimessage = (ev) => onMessage?.(new Uint8Array(ev.data));
  access.onstatechange = (ev) => {
    if ((ev.port === input || ev.port === output) && ev.port.state === 'disconnected') {
      onDisconnect?.();
    }
  };
  return {
    kind: 'usb',
    label: `USB MIDI (${output.name})`,
    chunkSize: 600,
    timeoutScale: 1,
    send: async (bytes) => {
      output.send(bytes);
    },
    close: () => {
      input.onmidimessage = null;
      access.onstatechange = null;
    },
  };
}

// ---------------------------------------------------------------------------
// 2. Chrome Bluetooth MIDI (Web Bluetooth API)
// ---------------------------------------------------------------------------
export async function openBleMidiTransport({ onMessage, onDisconnect } = {}) {
  if (!navigator.bluetooth) {
    throw new Error(t('err.bleUnsupported'));
  }
  const device = await navigator.bluetooth.requestDevice({
    filters: [{ services: [BLE_MIDI_SERVICE] }],
    optionalServices: [BLE_MIDI_SERVICE],
  });
  const server = await device.gatt.connect();
  const service = await server.getPrimaryService(BLE_MIDI_SERVICE);
  const ch = await service.getCharacteristic(BLE_MIDI_CHAR);

  const parser = new BleMidiParser((msg) => onMessage?.(msg));
  const onNotify = (ev) => {
    const dv = ev.target.value;
    parser.feed(new Uint8Array(dv.buffer, dv.byteOffset, dv.byteLength));
  };
  await ch.startNotifications();
  ch.addEventListener('characteristicvaluechanged', onNotify);
  const onGattDisc = () => onDisconnect?.();
  device.addEventListener('gattserverdisconnected', onGattDisc);

  let sendChain = Promise.resolve();
  const canWoR = !!ch.properties?.writeWithoutResponse && typeof ch.writeValueWithoutResponse === 'function';

  const send = (bytes) => {
    const job = async () => {
      const pkts = encodeBleMidiPackets(bytes, 20);
      for (let i = 0; i < pkts.length; i++) {
        if (canWoR) {
          await ch.writeValueWithoutResponse(pkts[i]);
          if (pkts.length > 1) await new Promise((r) => setTimeout(r, 7));
        } else {
          await ch.writeValue(pkts[i]);
        }
      }
    };
    const p = sendChain.then(job, job);
    sendChain = p.catch(() => {});
    return p;
  };

  return {
    kind: 'ble',
    label: `Bluetooth MIDI (${device.name || 'Resona Box'})`,
    chunkSize: 160,
    timeoutScale: 2.5,
    send,
    close: () => {
      ch.removeEventListener('characteristicvaluechanged', onNotify);
      device.removeEventListener('gattserverdisconnected', onGattDisc);
      ch.stopNotifications?.().catch(() => {});
      if (device.gatt.connected) device.gatt.disconnect();
    },
  };
}

// ---------------------------------------------------------------------------
// 3. デモ用仮想実機 (実機無しで全機能テスト可能)
// ---------------------------------------------------------------------------
export function openDemoTransport({ onMessage } = {}) {
  const synthIr = (decay, resonanceHz) => {
    const f = new Float32Array(IR_SAMPLES);
    for (let i = 0; i < IR_SAMPLES; i++) {
      f[i] = Math.exp(-i / decay) * (0.45 * Math.cos(2 * Math.PI * (resonanceHz / TARGET_SR) * i) + 0.25 * Math.sin(i * 0.23));
    }
    return new Uint8Array(f.buffer);
  };
  const synthNa2l = (seed) => {
    const out = new Uint8Array(32 + 1871 * 4);
    const dv = new DataView(out.buffer);
    for (let i = 0; i < 1871; i++) dv.setFloat32(32 + i * 4, Math.sin(i * 0.13 + seed) * 0.15, true);
    out.set([0x4e, 0x41, 0x32, 0x4c]);
    dv.setUint16(4, 1, true); dv.setUint16(6, 32, true);
    dv.setUint32(8, 48000, true); dv.setUint32(12, 1871, true); dv.setUint32(16, 1871 * 4, true);
    dv.setUint32(20, crc32(out.subarray(32)), true); dv.setUint32(24, 1, true);
    return out;
  };

  const slots = { 11: new Array(30).fill(null), 12: new Array(30).fill(null) };
  const demoAmpNames = ['BuzzHigain', 'GreatBasspre', 'JetDrive', 'JuiceFuzz', 'JuiceHigain', 'SonicDrive', 'VirtualFuzz'];
  demoAmpNames.forEach((name, idx) => { slots[11][23 + idx] = { name, bytes: synthNa2l(idx + 1) }; });
  ['Rock', 'Straight', 'Vintage'].forEach((n, idx) => { slots[12][27 + idx] = { name: n, bytes: synthIr(65 + idx * 12, 110 + idx * 35) }; });
  slots[11][0] = { name: 'FND-TwinDemo', bytes: synthNa2l(99) };
  slots[12][0] = { name: '2x12 Demo', bytes: synthIr(70, 140) };

  const state = {
    activeCh: 0, muted: false, configBypass: false, eqEnabled: false, midiThru: false, sharedPre: true, graphReady: true,
    cabSlot: 28, cabEnabled: true, blockFrames: 64, matchPhase: 0, matchTargetCh: 1, activePreset: 0,
    ch: [
      { amp: 28, ampEnabled: true, gateTenths: 0, inputTenths: -80, outPermille: 830, colorPct: 0, delayPct: 15 },
      { amp: 28, ampEnabled: true, gateTenths: 220, inputTenths: 60, outPermille: 800, colorPct: 25, delayPct: 35 },
    ],
    eq: [120, 0, 4000, 0, 350, 0, 10, 1800, 0, 10],
    chColor: [0, 0],
    namColor: [...DEFAULT_SLOT_COLORS],
    global: { volume: 100, bypass: false, inputGain: 0, loopback: false, usbVolume: 100, btEnable: true, btVolume: 100, midiChannel: 0, blockFrames: 64 },
    globalEq: { enabled: false, bands: [0, 0, 0, 0, 0], level: 0 },
  };
  const presets = Array.from({ length: 16 }, (_, i) => ({
    valid: i === 0,
    cabSlot: state.cabSlot,
    cabEnabled: state.cabEnabled,
    activeCh: state.activeCh,
    name: i === 0 ? 'INIT' : `PRESET ${String(i + 1).padStart(2, '0')}`,
    ch: state.ch.map((c) => ({ ...c })),
  }));
  let upload = null;

  const buildSnapshot = () => {
    const raw = new Uint8Array(91);
    const dv = new DataView(raw.buffer);
    raw[0] = 3;
    raw[1] = (state.activeCh & 1) | (state.muted ? 2 : 0) | (state.configBypass ? 4 : 0) | (state.eqEnabled ? 8 : 0) | 0x30 | (state.midiThru ? 0x80 : 0);
    raw[2] = state.cabSlot;
    const bfIdx = state.blockFrames <= 64 ? 0 : (state.blockFrames <= 128 ? 1 : 2);
    raw[3] = bfIdx | (state.cabEnabled ? 0x04 : 0) | (state.ch[0].ampEnabled ? 0x08 : 0) | (state.ch[1].ampEnabled ? 0x10 : 0);
    raw[4] = 4; raw[5] = 5; raw[6] = 74;
    raw[7] = (state.matchPhase & 0x0f) | ((state.matchTargetCh & 1) << 4);
    for (let c = 0; c < 2; c++) {
      const o = 8 + c * 10;
      raw[o] = state.ch[c].amp;
      dv.setUint16(o + 1, state.ch[c].gateTenths, true);
      dv.setInt16(o + 3, state.ch[c].inputTenths, true);
      dv.setUint16(o + 5, state.ch[c].outPermille, true);
      raw[o + 7] = state.ch[c].colorPct + 100;
      raw[o + 8] = state.ch[c].delayPct;
      raw[o + 9] = c === 0 ? (state.activePreset & 0x0f) : 0;
    }
    dv.setUint16(28, 0xffff, true);
    for (let i = 0; i < 10; i++) dv.setInt16(30 + i * 2, state.eq[i], true);
    let namMask = 0, irMask = 0;
    for (let i = 0; i < 30; i++) {
      if (slots[11][i]) namMask |= (1 << i);
      if (slots[12][i]) irMask |= (1 << i);
    }
    dv.setUint32(50, namMask >>> 0, true);
    dv.setUint32(54, irMask >>> 0, true);
    raw[58] = state.chColor[0];
    raw[59] = state.chColor[1];
    raw[60] = state.global.volume;
    raw[61] = state.global.bypass ? 1 : 0;
    raw[62] = state.global.inputGain + 20;
    raw[63] = state.global.loopback ? 1 : 0;
    raw[64] = state.global.usbVolume;
    raw[65] = state.global.btEnable ? 1 : 0;
    raw[66] = state.global.btVolume;
    raw[67] = state.global.midiChannel;
    raw[68] = state.global.blockFrames <= 64 ? 0 : (state.global.blockFrames <= 128 ? 1 : 2);
    raw[69] = state.globalEq.enabled ? 1 : 0;
    state.globalEq.bands.forEach((v, i) => { raw[70 + i] = v + 30; });
    raw[75] = state.globalEq.level + 24;
    for (let i = 0; i < 15; i++) {
      const lo = state.namColor[i * 2] % 5;
      const hi = state.namColor[i * 2 + 1] % 5;
      raw[76 + i] = (lo & 0x0f) | ((hi & 0x0f) << 4);
    }
    return Uint8Array.from([...LITEAMP_SYSEX_HEAD, 0x11, ...pack7(raw), 0xf7]);
  };

  const buildPresetList = () => {
    const raw = new Uint8Array(257);
    raw[0] = state.activePreset & 0x0f;
    presets.forEach((p, i) => {
      const off = 1 + i * 16;
      raw[off] = (p.valid ? 1 : 0) | (p.cabEnabled ? 2 : 0) | (p.ch[0].ampEnabled ? 4 : 0) | (p.ch[1].ampEnabled ? 8 : 0);
      raw[off + 1] = (p.activeCh & 1) | ((p.ch[1].amp & 0x1f) << 1);
      raw[off + 2] = p.cabSlot;
      raw[off + 3] = p.ch[0].amp;
      const clean = String(p.name ?? '').slice(0, 12);
      for (let j = 0; j < clean.length; j++) raw[off + 4 + j] = clean.charCodeAt(j) & 0x7f;
    });
    return Uint8Array.from([...LITEAMP_SYSEX_HEAD, 0x12, ...pack7(raw), 0xf7]);
  };

  const savePresetSlot = (idx, nameBytes = null) => {
    const i = idx & 0x0f;
    const p = presets[i];
    p.valid = true;
    p.cabSlot = state.cabSlot;
    p.cabEnabled = state.cabEnabled;
    p.activeCh = state.activeCh & 1;
    p.ch = state.ch.map((c) => ({ ...c }));
    if (nameBytes && nameBytes.length > 0) {
      const txt = Array.from(nameBytes, (b) => (b >= 0x20 && b <= 0x7e ? String.fromCharCode(b) : '')).join('').trimEnd().slice(0, 12);
      if (txt) p.name = txt;
      else if (!p.name) p.name = `PRESET ${String(i + 1).padStart(2, '0')}`;
    } else if (!p.name) {
      p.name = `PRESET ${String(i + 1).padStart(2, '0')}`;
    }
    state.activePreset = i;
  };

  const loadPresetSlot = (idx) => {
    const i = idx & 0x0f;
    const p = presets[i];
    if (!p.valid) return false;
    state.ch = p.ch.map((c) => ({ ...c }));
    state.cabSlot = p.cabSlot;
    state.cabEnabled = p.cabEnabled;
    state.activeCh = p.activeCh & 1;
    state.activePreset = i;
    return true;
  };

  const emit = (bytes) => queueMicrotask(() => onMessage?.(bytes));
  const le16 = (n) => [n & 0xff, (n >> 8) & 0xff];
  const le32 = (n) => [n & 0xff, (n >> 8) & 0xff, (n >> 16) & 0xff, (n >> 24) & 0xff];
  const u32 = (b, o) => (b[o] | (b[o + 1] << 8) | (b[o + 2] << 16) | (b[o + 3] << 24)) >>> 0;
  const u16 = (b, o) => b[o] | (b[o + 1] << 8);
  const enc = (s) => new TextEncoder().encode(s);

  const handleBridge = (bytes) => {
    const body = unpack7(bytes.subarray(5, bytes.length - 1));
    const seq = u16(body, 1), op = u16(body, 3), len = u16(body, 5), pl = body.subarray(7, 7 + len);
    const reply = (status, payload) => {
      const raw = Uint8Array.from([2, ...le16(seq), ...le16(op), status, ...le16(payload.length), ...payload]);
      emit(Uint8Array.from([0xf0, 0x7d, 0x4e, 0x43, 0x71, ...pack7(raw), 0xf7]));
    };
    if (op === 0x01) {
      const str = (t) => { const b = enc(t); return [b.length, ...b]; };
      return reply(0, Uint8Array.from([1, 1, ...str('1.06 (demo)'), ...str('org.nslab.liteamp-box'), ...str('LiteAmp'), ...str('1.2.1'), ...str('')]));
    }
    if (op === 0xa3) {
      const sub = pl[0], d = pl.subarray(1);
      if (sub === 25) {
        const kind = d[0], start = d[1], count = Math.min(d[2], 30 - start);
        const rows = [];
        for (let i = 0; i < count; i++) {
          const item = slots[kind][start + i];
          const r = new Uint8Array(28);
          r[0] = item ? 1 : 0;
          if (item) {
            r.set(le32(item.bytes.length), 4); r.set(le32(crc32(item.bytes)), 8);
            r.set(enc(item.name).subarray(0, 15), 12);
          }
          rows.push(...r);
        }
        return reply(0, Uint8Array.from([...le32(30), ...le32(start), ...le32(count), ...rows]));
      }
      if (sub === 10) {
        const rows = [];
        let pid = 1;
        for (const kind of [11, 12]) {
          const bank = kind === 11 ? 'NAM' : 'IR';
          slots[kind].forEach((it, idx) => {
            if (!it) return;
            const r = new Uint8Array(36);
            r[0] = pid++; r[1] = kind;
            r.set(le32(it.bytes.length), 4); r.set(le32(crc32(it.bytes)), 8);
            r.set(enc(`${bank} ${String(idx).padStart(2, '0')}`), 12);
            rows.push(...r);
          });
        }
        const start = u32(d, 0), cnt = u32(d, 4), total = rows.length / 36;
        const slice = rows.slice(start * 36, (start + cnt) * 36);
        return reply(0, Uint8Array.from([...le32(total), ...le32(start), ...le32(slice.length / 36), ...slice]));
      }
      if (sub === 11) {
        const id = d[0], off = u32(d, 1);
        let target = null, pid = 1;
        for (const kind of [11, 12]) slots[kind].forEach((it) => { if (it) { if (pid === id) target = it; pid++; } });
        const part = target.bytes.subarray(off, off + 600);
        return reply(0, Uint8Array.from([...le32(crc32(target.bytes)), ...le32(target.bytes.length), ...le32(off), ...part]));
      }
      if (sub === 3) {
        const kind = d[0], slot = d[1], size = u32(d, 4);
        const nameBytes = d.subarray(16, 40);
        const zero = nameBytes.indexOf(0);
        const name = new TextDecoder().decode(zero < 0 ? nameBytes : nameBytes.subarray(0, zero));
        upload = { kind, slot, name, bytes: new Uint8Array(size) };
        return reply(0, Uint8Array.from(le32(77)));
      }
      if (sub === 4 && upload) {
        const off = u32(d, 4), chunk = d.subarray(8);
        upload.bytes.set(chunk, off);
        return reply(0, Uint8Array.from(le32(off + chunk.length)));
      }
      if (sub === 5 && upload) {
        slots[upload.kind][upload.slot] = { name: upload.name, bytes: upload.bytes };
        const res = [upload.slot, upload.kind, 0, 0, ...le32(upload.bytes.length), ...le32(crc32(upload.bytes))];
        upload = null;
        return reply(0, Uint8Array.from(res));
      }
    }
  };

  return {
    kind: 'demo',
    get label() { return t('demo.label'); },
    chunkSize: 600,
    timeoutScale: 1,
    send: async (bytes) => {
      if (bytes[0] === 0xf0 && bytes[1] === 0x7d && bytes[2] === 0x4e && bytes[3] === 0x43) {
        handleBridge(bytes);
        return;
      }
      if (bytes[0] === 0xf0 && bytes[1] === 0x7d && bytes[2] === 0x4c && bytes[3] === 0x41) {
        const cmd = bytes[4], pl = bytes.subarray(5, bytes.length - 1);
        if (cmd === 0x02) {
          // deprecated
        } else if (cmd === 0x03) {
          const id = pl[0], raw14 = (pl[1] & 0x7f) | ((pl[2] & 0x7f) << 7);
          const val = (raw14 & 0x2000) ? (raw14 - 16384) : raw14;
          const setCh = (c, i) => {
            if (i === 0) {
              if (val >= 30) state.ch[c].ampEnabled = false;
              else { state.ch[c].amp = val; state.ch[c].ampEnabled = true; }
            }
            if (i === 1) state.ch[c].gateTenths = val;
            if (i === 2) state.ch[c].inputTenths = val;
            if (i === 3) state.ch[c].outPermille = val;
            if (i === 4) state.ch[c].colorPct = val;
            if (i === 5) state.ch[c].delayPct = val;
          };
          if (id < 6) setCh(0, id);
          else if (id < 12) setCh(1, id - 6);
          else if (id === 12) {
            if (val >= 30) state.cabEnabled = false;
            else { state.cabSlot = val; state.cabEnabled = true; }
          } else if (id === 13) state.activeCh = val ? 1 : 0;
          else if (id === 14) state.muted = val !== 0;
          else if (id === 16) state.eqEnabled = val !== 0;
          else if (id >= 17 && id < 27) state.eq[id - 17] = val;
          else if (id >= 27 && id <= 35) {
            const keys = ['volume', 'bypass', 'inputGain', 'loopback', 'usbVolume', 'btEnable', 'btVolume', 'midiChannel', 'blockFrames'];
            const k = keys[id - 27];
            state.global[k] = (k === 'bypass' || k === 'loopback' || k === 'btEnable') ? (val !== 0) : val;
            if (k === 'blockFrames') state.blockFrames = val;
          } else if (id === 36) {
            state.midiThru = val !== 0;
          } else if (id === 37 || id === 38) {
            state.ch[id === 37 ? 0 : 1].ampEnabled = val !== 0;
          } else if (id === 39) {
            state.cabEnabled = val !== 0;
          } else if (id === 40 || id === 41) {
            state.chColor[id - 40] = Math.max(0, Math.min(5, val));
          }
        } else if (cmd === 0x0a) {
          if (pl[0] === 0x7f) {
            state.namColor = [...DEFAULT_SLOT_COLORS];
          } else if (pl.length >= 2 && pl[0] < 30) {
            state.namColor[pl[0]] = pl[1] % 5;
          }
        } else if (cmd === 0x04) {
          const dec = unpack7(pl);
          state.globalEq.enabled = dec[0] !== 0;
          for (let i = 0; i < 5; i++) state.globalEq.bands[i] = dec[1 + i] - 30;
          state.globalEq.level = dec[6] - 24;
        } else if (cmd === 0x06) {
          emit(buildPresetList());
          return;
        } else if (cmd === 0x07 && pl.length >= 1) {
          savePresetSlot(pl[0], pl.subarray(1));
          emit(buildSnapshot());
          emit(buildPresetList());
          return;
        } else if (cmd === 0x08 && pl.length >= 1) {
          loadPresetSlot(pl[0]);
          emit(buildSnapshot());
          emit(buildPresetList());
          return;
        } else if (cmd === 0x09 && pl.length >= 1) {
          const i = pl[0] & 0x0f;
          presets[i].valid = false;
          presets[i].name = `PRESET ${String(i + 1).padStart(2, '0')}`;
          emit(buildPresetList());
          return;
        }
        emit(buildSnapshot());
        return;
      }
      if ((bytes[0] & 0xf0) === 0xb0 && bytes[1] === 17) {
        loadPresetSlot(bytes[2]);
        emit(buildSnapshot());
      } else if ((bytes[0] & 0xf0) === 0xb0 && bytes[1] === 18) {
        savePresetSlot(bytes[2]);
        emit(buildSnapshot());
      } else if ((bytes[0] & 0xf0) === 0xb0 && bytes[1] === 15) {
        const src = bytes[2] < 64 ? 0 : 1;
        state.ch[src ^ 1] = { ...state.ch[src] };
        emit(buildSnapshot());
      } else if ((bytes[0] & 0xf0) === 0xb0 && bytes[1] === 16) {
        const v = bytes[2];
        if (v === 0) { state.matchPhase = 6; emit(buildSnapshot()); }
        else if (v === 1) { state.matchPhase = 0; emit(buildSnapshot()); }
        else if (v >= 2) {
          state.matchTargetCh = (v === 2 || (v >= 64 && v <= 95)) ? 1 : 0;
          state.matchPhase = 1; state.activeCh = 0; emit(buildSnapshot());
          setTimeout(() => { if (state.matchPhase === 1) { state.matchPhase = 2; emit(buildSnapshot()); } }, 250);
          setTimeout(() => { if (state.matchPhase === 2) { state.matchPhase = 3; state.activeCh = 1; emit(buildSnapshot()); } }, 700);
          setTimeout(() => { if (state.matchPhase === 3) { state.matchPhase = 4; emit(buildSnapshot()); } }, 950);
          setTimeout(() => { if (state.matchPhase === 4) { state.matchPhase = 5; emit(buildSnapshot()); } }, 1400);
        }
      } else if ((bytes[0] & 0xf0) === 0xb0 && bytes[1] === 19) {
        state.midiThru = bytes[2] >= 64;
        emit(buildSnapshot());
      } else if ((bytes[0] & 0xf0) === 0xb0 && bytes[1] === 102) {
        emit(buildSnapshot());
      }
    },
    close: () => {},
  };
}
