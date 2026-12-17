// LiteAmp Box App MIDI CC / PC 定義 & カスタム SysEx (F0 7D 4C 41) プロトコル

export const LITEAMP_SYSEX_HEAD = [0xf0, 0x7d, 0x4c, 0x41]; // 7D 'L' 'A'

export const SLOT_COLOR_PALETTE = [
  { id: 0, key: 'red',    name: 'RED',    hex: '#FF4055' },
  { id: 1, key: 'blue',   name: 'BLUE',   hex: '#3F9CFF' },
  { id: 2, key: 'green',  name: 'GREEN',  hex: '#28E08C' },
  { id: 3, key: 'yellow', name: 'YELLOW', hex: '#FFDC3A' },
  { id: 4, key: 'purple', name: 'PURPLE', hex: '#B86BFF' },
];

export const ACCENT_CHOICES = [
  { id: 0, key: 'auto', name: 'AUTO', hex: null },
  ...SLOT_COLOR_PALETTE.map((c) => ({ id: c.id + 1, key: c.key, name: c.name, hex: c.hex })),
];

export const DEFAULT_SLOT_COLORS = [
  0, 2, 4, 1, 3,
  4, 1, 0, 3, 2,
  1, 3, 2, 4, 0,
  3, 0, 4, 2, 1,
  2, 4, 1, 0, 3,
  1, 3, 0, 2, 4,
];

export function effectiveAmpId(cp) {
  return cp?.ampEnabled ? Math.max(0, Math.min(29, cp.amp ?? 28)) : 30;
}

export function isSameAmpChB(state) {
  if (!state) return false;
  return (state.activeCh & 1) === 1 &&
    (state.chColor?.[1] ?? 0) === 0 &&
    effectiveAmpId(state.ch?.[0]) === effectiveAmpId(state.ch?.[1]);
}

export function resolveChannelColor(state, ch = state?.activeCh ?? 0) {
  const c = ch & 1;
  const explicit = state?.chColor?.[c] ?? 0;
  if (explicit >= 1 && explicit <= 5) {
    return SLOT_COLOR_PALETTE[explicit - 1];
  }
  if (c === 1 && effectiveAmpId(state?.ch?.[0]) === effectiveAmpId(state?.ch?.[1])) {
    return { id: -1, key: 'white', name: 'WHITE', hex: '#FFFFFF' };
  }
  const slot = Math.max(0, Math.min(29, state?.ch?.[c]?.amp ?? 28));
  const ci = (state?.namColor?.[slot] ?? DEFAULT_SLOT_COLORS[slot]) % 5;
  return SLOT_COLOR_PALETTE[ci];
}

export const EQ_FIELDS = [
  { key: 'lowHz',   band: 'LOW',   label: 'Low Freq',   unit: 'Hz', min: 20,   max: 500,   def: 120,  cc: 51, exactId: 17, log: true },
  { key: 'lowDb',   band: 'LOW',   label: 'Low Gain',   unit: 'dB', min: -24,  max: 24,    def: 0,    cc: 52, exactId: 18, scale: 0.5 },
  { key: 'highHz',  band: 'HIGH',  label: 'High Freq',  unit: 'Hz', min: 1000, max: 16000, def: 4000, cc: 53, exactId: 19, log: true },
  { key: 'highDb',  band: 'HIGH',  label: 'High Gain',  unit: 'dB', min: -24,  max: 24,    def: 0,    cc: 54, exactId: 20, scale: 0.5 },
  { key: 'mid1Hz',  band: 'MID 1', label: 'Mid 1 Freq', unit: 'Hz', min: 40,   max: 12000, def: 350,  cc: 55, exactId: 21, log: true },
  { key: 'mid1Db',  band: 'MID 1', label: 'Mid 1 Gain', unit: 'dB', min: -24,  max: 24,    def: 0,    cc: 56, exactId: 22, scale: 0.5 },
  { key: 'mid1Q',   band: 'MID 1', label: 'Mid 1 Q',    unit: '',   min: 3,    max: 80,    def: 10,   cc: 57, exactId: 23, scale: 0.1 },
  { key: 'mid2Hz',  band: 'MID 2', label: 'Mid 2 Freq', unit: 'Hz', min: 40,   max: 12000, def: 1800, cc: 58, exactId: 24, log: true },
  { key: 'mid2Db',  band: 'MID 2', label: 'Mid 2 Gain', unit: 'dB', min: -24,  max: 24,    def: 0,    cc: 59, exactId: 25, scale: 0.5 },
  { key: 'mid2Q',   band: 'MID 2', label: 'Mid 2 Q',    unit: '',   min: 3,    max: 80,    def: 10,   cc: 60, exactId: 26, scale: 0.1 },
];

export const CC = Object.freeze({
  ACTIVE_CH: 10,
  CAB: 11,
  MUTE: 12,
  CONFIG_BYPASS: 13,
  SAVE: 14,
  COPY_TONE: 15,
  GAIN_MATCH: 16,
  PRESET_LOAD: 17,
  PRESET_SAVE: 18,
  MIDI_THRU: 19,
  // Active CH (20..26), CAB ON/OFF (27), CH Color (28..29), CH A (30..36), CH B (40..46)
  CH_ACTIVE_BASE: 20,
  AMP_EN_ACTIVE: 26,
  CAB_EN: 27,
  CH_A_COLOR: 28,
  CH_B_COLOR: 29,
  CH_A_BASE: 30,
  AMP_EN_A: 36,
  CH_B_BASE: 40,
  AMP_EN_B: 46,
  EQ_ENABLE: 50,
  EQ_FIELD_BASE: 51,
  // Legacy aliases
  CH_SWITCH_LEGACY: 80,
  MUTE_TOGGLE_LEGACY: 81,
  // Global settings (90..98)
  GLOBAL_VOLUME: 90,
  GLOBAL_BYPASS: 91,
  GLOBAL_INPUT_GAIN: 92,
  GLOBAL_LOOPBACK: 93,
  GLOBAL_USB_VOL: 94,
  GLOBAL_BT_ENABLE: 95,
  GLOBAL_BT_VOL: 96,
  GLOBAL_MIDI_CH: 97,
  GLOBAL_BLOCK_FRAMES: 98,
  DUMP_STATE: 102,
});

export function pack7(raw) {
  const out = [];
  for (let g = 0; g < raw.length; g += 7) {
    const end = Math.min(g + 7, raw.length);
    let prefix = 0;
    for (let b = 0; b < end - g; b++) {
      if (raw[g + b] & 0x80) prefix |= (1 << b);
    }
    out.push(prefix);
    for (let b = 0; b < end - g; b++) out.push(raw[g + b] & 0x7f);
  }
  return Uint8Array.from(out);
}

export function unpack7(data) {
  const out = [];
  let i = 0;
  while (i < data.length) {
    const prefix = data[i++];
    for (let b = 0; b < 7 && i < data.length; b++) {
      out.push(data[i++] | (((prefix >> b) & 1) << 7));
    }
  }
  return Uint8Array.from(out);
}

export const MATCH_PHASES = [
  '待機中',
  'CH A を準備してください...',
  'CH A 計測中（フレーズを演奏）',
  'CH B へ切替中...',
  'CH B 計測中（同じフレーズを演奏）',
  '計測完了',
  '計測失敗（入力/出力を確認）',
];

export function dbToOutputPermille(db) {
  if (!Number.isFinite(db) || db <= -95.5) return 0;
  if (db >= 24.0) return 1000;
  let x;
  if (db < -24.0) {
    const amp = Math.pow(10, db / 20);
    const amp24 = Math.pow(10, -24 / 20);
    x = 0.20 * (amp / amp24);
  } else if (db <= 0.0) {
    x = 0.20 + (db + 24.0) / 40.0;
  } else {
    x = 0.80 + db / 120.0;
  }
  return Math.max(0, Math.min(1000, Math.round(x * 1000)));
}

export function outputPermilleToDb(permille) {
  if (permille <= 0) return -96.0;
  if (permille >= 1000) return 24.0;
  const x = permille * 0.001;
  if (x <= 0.20) {
    const amp = Math.pow(10, -24 / 20) * (x / 0.20);
    return amp <= 1.6e-5 ? -96.0 : Math.max(-96.0, 20 * Math.log10(amp));
  }
  if (x <= 0.80) return -24.0 + (x - 0.20) * 40.0;
  return (x - 0.80) * 120.0;
}

export function dbToOutputNorm(db) {
  return Math.round(dbToOutputPermille(db) * 0.1);
}

export function outputNormToDb(normPct) {
  return outputPermilleToDb(normPct * 10);
}

export function stepChannelParam(spec, curVal, dir) {
  const d = dir >= 0 ? 1 : -1;
  const cur = Number(curVal ?? spec.def);
  let step = spec.step ?? 1;
  if (spec.key === 'outPermille') {
    step = (cur >= 800 && (cur > 800 || d > 0)) ? 1 : 3;
  }
  return Math.max(spec.min, Math.min(spec.max, Math.round(cur + d * step)));
}

function mapCcToChannelParam(chObj, subIdx, val) {
  const v = Math.max(0, Math.min(127, val | 0));
  if (subIdx === 0) {
    if (v >= 30) {
      chObj.ampEnabled = false;
    } else {
      chObj.amp = v;
      chObj.ampEnabled = true;
    }
  } else if (subIdx === 1) chObj.gateTenths = v === 0 ? 0 : Math.round((v * 800) / 127);
  else if (subIdx === 2) chObj.inputTenths = v === 85 ? 0 : Math.round((v * 360) / 127) - 240;
  else if (subIdx === 3) chObj.outPermille = v === 102 ? 800 : Math.round((v * 1000) / 127);
  else if (subIdx === 4) chObj.colorPct = v === 64 ? 0 : Math.round((v * 200) / 127) - 100;
  else if (subIdx === 5) chObj.delayPct = Math.round((v * 100) / 127);
}

export function applyIncomingStandardMidi(state, bytes) {
  if (!state || !bytes || bytes.length < 2 || bytes[0] === 0xf0) return false;
  const status = bytes[0] & 0xf0;
  const d1 = bytes[1] & 0x7f;
  const d2 = bytes.length >= 3 ? (bytes[2] & 0x7f) : 0;

  if (status === 0xc0) {
    if (d1 <= 1) {
      state.activeCh = d1;
      return true;
    }
    if (d1 >= 2 && d1 <= 31) {
      state.ch[state.activeCh & 1].amp = d1 - 2;
      state.ch[state.activeCh & 1].ampEnabled = true;
      return true;
    }
    if (d1 === 32) {
      state.ch[state.activeCh & 1].ampEnabled = false;
      return true;
    }
    return false;
  }
  if (status !== 0xb0 || bytes.length < 3) return false;

  if (d1 === 10 || d1 === 64 || d1 === 80) state.activeCh = d2 >= 64 ? 1 : 0;
  else if (d1 === 11) {
    if (d2 >= 30) state.cabEnabled = false;
    else { state.cabSlot = d2; state.cabEnabled = true; }
  } else if (d1 === 12) state.muted = d2 >= 64;
  else if (d1 === 13) state.configBypass = d2 >= 64;
  else if (d1 === 15) {
    const src = d2 < 64 ? 0 : 1;
    state.ch[src ^ 1] = { ...state.ch[src] };
  } else if (d1 === 17 || d1 === 18) state.activePreset = d2 & 0x0f;
  else if (d1 === 19) state.midiThru = d2 >= 64;
  else if (d1 === 26) state.ch[state.activeCh & 1].ampEnabled = d2 >= 64;
  else if (d1 === 27) state.cabEnabled = d2 >= 64;
  else if (d1 === 28 || d1 === 29) {
    if (!state.chColor) state.chColor = [0, 0];
    state.chColor[d1 - 28] = d2 <= 5 ? d2 : 0;
  } else if (d1 === 36) state.ch[0].ampEnabled = d2 >= 64;
  else if (d1 === 46) state.ch[1].ampEnabled = d2 >= 64;
  else if (d1 >= 20 && d1 <= 25) mapCcToChannelParam(state.ch[state.activeCh & 1], d1 - 20, d2);
  else if (d1 >= 30 && d1 <= 35) mapCcToChannelParam(state.ch[0], d1 - 30, d2);
  else if (d1 >= 40 && d1 <= 45) mapCcToChannelParam(state.ch[1], d1 - 40, d2);
  else if (d1 === 50) state.eqEnabled = d2 >= 64;
  else if (d1 >= 51 && d1 <= 60) {
    const idx = d1 - 51;
    const spec = EQ_FIELDS[idx];
    if (!spec) return false;
    if (spec.unit === 'Hz') {
      state.eq[idx] = Math.round(spec.min * Math.pow(spec.max / spec.min, d2 / 127));
    } else if (spec.unit === 'dB') {
      state.eq[idx] = d2 === 64 ? 0 : Math.round((d2 * 48) / 127) - 24;
    } else {
      state.eq[idx] = 3 + Math.round((d2 * 77) / 127);
    }
  } else if (d1 === 81 && d2 >= 64) {
    state.muted = !state.muted;
  } else if (d1 >= 90 && d1 <= 98 && state.global) {
    const g = state.global;
    if (d1 === 90) g.volume = Math.round((d2 * 100) / 127);
    else if (d1 === 91) g.bypass = d2 >= 64;
    else if (d1 === 92) g.inputGain = d2 === 64 ? 0 : Math.round((d2 * 40) / 127) - 20;
    else if (d1 === 93) g.loopback = d2 >= 64;
    else if (d1 === 94) g.usbVolume = Math.round((d2 * 100) / 127);
    else if (d1 === 95) g.btEnable = d2 >= 64;
    else if (d1 === 96) g.btVolume = Math.round((d2 * 100) / 127);
    else if (d1 === 97 && d2 <= 16) g.midiChannel = d2;
    else if (d1 === 98) g.blockFrames = d2 === 0 ? 64 : (d2 === 1 ? 128 : 256);
  } else {
    return false;
  }
  return true;
}

// 14-bit signed SysEx SET_EXACT_PARAM (cmd = 0x03)
export function encodeExactParam(targetId, value) {
  const v = Math.round(value) & 0x3fff;
  return Uint8Array.from([...LITEAMP_SYSEX_HEAD, 0x03, targetId & 0x7f, v & 0x7f, (v >> 7) & 0x7f, 0xf7]);
}

export function encodeGetState() {
  return Uint8Array.from([...LITEAMP_SYSEX_HEAD, 0x01, 0xf7]);
}

export function encodeSetSlotMap(kind, idx, slot) {
  return Uint8Array.from([...LITEAMP_SYSEX_HEAD, 0x02, kind & 1, idx & 0x7f, slot & 0x7f, 0xf7]);
}

export function encodeSetGlobalEq(enabled, bandsHalfDb, levelHalfDb, persist = 1) {
  const raw = new Uint8Array(8);
  raw[0] = enabled ? 1 : 0;
  for (let i = 0; i < 5; i++) raw[1 + i] = Math.max(0, Math.min(60, Math.round(bandsHalfDb[i]) + 30));
  raw[6] = Math.max(0, Math.min(48, Math.round(levelHalfDb) + 24));
  raw[7] = persist ? 1 : 0;
  return Uint8Array.from([...LITEAMP_SYSEX_HEAD, 0x04, ...pack7(raw), 0xf7]);
}

export function encodeRescanModels() {
  return Uint8Array.from([...LITEAMP_SYSEX_HEAD, 0x05, 0xf7]);
}

export function encodeGetPresets() {
  return Uint8Array.from([...LITEAMP_SYSEX_HEAD, 0x06, 0xf7]);
}

export function encodeSavePresetNamed(idx, name = '') {
  const clean = String(name ?? '')
    .split('')
    .filter((ch) => {
      const c = ch.charCodeAt(0);
      return c >= 0x20 && c <= 0x7e;
    })
    .join('')
    .trimEnd()
    .slice(0, 12);
  const nameBytes = Array.from(clean, (ch) => ch.charCodeAt(0) & 0x7f);
  return Uint8Array.from([...LITEAMP_SYSEX_HEAD, 0x07, idx & 0x0f, ...nameBytes, 0xf7]);
}

export function encodeLoadPreset(idx) {
  return Uint8Array.from([...LITEAMP_SYSEX_HEAD, 0x08, idx & 0x0f, 0xf7]);
}

export function encodeDeletePreset(idx) {
  return Uint8Array.from([...LITEAMP_SYSEX_HEAD, 0x09, idx & 0x0f, 0xf7]);
}

export function encodeSetNamColor(slot, colorIdx = 0) {
  if (slot === 0x7f) {
    return Uint8Array.from([...LITEAMP_SYSEX_HEAD, 0x0a, 0x7f, 0xf7]);
  }
  return Uint8Array.from([...LITEAMP_SYSEX_HEAD, 0x0a, slot & 0x1f, colorIdx & 0x0f, 0xf7]);
}

export function encodeCC(cc, val, channel = 0) {
  const ch = channel >= 1 && channel <= 16 ? (channel - 1) : 0;
  return Uint8Array.from([0xb0 | ch, cc & 0x7f, Math.max(0, Math.min(127, Math.round(val)))]);
}

export function decodeLiteAmpSysEx(bytes) {
  if (bytes.length < 7 || bytes[0] !== 0xf0 || bytes[bytes.length - 1] !== 0xf7) return null;
  if (bytes[1] !== 0x7d || bytes[2] !== 0x4c || bytes[3] !== 0x41) return null;

  const cmd = bytes[4];
  if (cmd === 0x12) {
    const raw = unpack7(bytes.subarray(5, bytes.length - 1));
    if (raw.length < 257) return null;
    const slots = [];
    for (let i = 0; i < 16; i++) {
      const off = 1 + i * 16;
      let name = '';
      for (let j = 0; j < 12; j++) {
        const c = raw[off + 4 + j];
        if (c === 0) break;
        if (c >= 0x20 && c <= 0x7e) name += String.fromCharCode(c);
      }
      const flags = raw[off];
      const v3Like = (flags & 0x0e) !== 0 || raw[off + 2] >= 4 || raw[off + 3] >= 7;
      slots.push({
        index: i,
        valid: (flags & 1) !== 0,
        cabEnabled: v3Like ? (flags & 2) !== 0 : raw[off + 2] < 3,
        ch0AmpEnabled: v3Like ? (flags & 4) !== 0 : true,
        ch1AmpEnabled: v3Like ? (flags & 8) !== 0 : true,
        activeCh: raw[off + 1] & 1,
        cabSlot: v3Like ? raw[off + 2] : (27 + Math.min(2, raw[off + 2])),
        ch0Amp: v3Like ? raw[off + 3] : (raw[off + 3] & 0x0f),
        ch1Amp: v3Like ? ((raw[off + 1] >> 1) & 0x1f) : ((raw[off + 3] >> 4) & 0x0f),
        name: name || `PRESET ${String(i + 1).padStart(2, '0')}`,
      });
    }
    return { type: 'presets', activePreset: raw[0] & 0x0f, slots };
  }
  if (cmd !== 0x11) return null;

  const raw = unpack7(bytes.subarray(5, bytes.length - 1));
  if (raw.length < 70 || (raw[0] !== 1 && raw[0] !== 2 && raw[0] !== 3)) return null;
  const dv = new DataView(raw.buffer, raw.byteOffset, raw.byteLength);
  const flags = raw[1];
  const bfList = [64, 128, 256];

  if (raw[0] === 3) {
    if (raw.length < 91) return null;
    const f3 = raw[3];
    const readChV3 = (off, enBit) => ({
      amp: raw[off],
      ampEnabled: (f3 & enBit) !== 0,
      gateTenths: dv.getUint16(off + 1, true),
      inputTenths: dv.getInt16(off + 3, true),
      outPermille: dv.getUint16(off + 5, true),
      colorPct: raw[off + 7] - 100,
      delayPct: raw[off + 8],
    });
    const eq = [];
    for (let i = 0; i < 10; i++) eq.push(dv.getInt16(30 + i * 2, true));
    const recRaw = dv.getUint16(28, true);
    const namColor = [];
    for (let i = 0; i < 15; i++) {
      namColor.push((raw[76 + i] & 0x0f) % 5);
      namColor.push(((raw[76 + i] >> 4) & 0x0f) % 5);
    }
    return {
      type: 'state',
      activeCh: flags & 1,
      muted: (flags & 0x02) !== 0,
      configBypass: (flags & 0x04) !== 0,
      eqEnabled: (flags & 0x08) !== 0,
      sharedPre: (flags & 0x10) !== 0,
      graphReady: (flags & 0x20) !== 0,
      inMenu: (flags & 0x40) !== 0,
      midiThru: (flags & 0x80) !== 0,
      cabSlot: raw[2],
      cabEnabled: (f3 & 0x04) !== 0,
      blockFrames: bfList[f3 & 0x03] ?? 64,
      inLevel: raw[4],
      outLevel: raw[5],
      cpuPct: raw[6],
      matchPhase: raw[7] & 0x0f,
      matchTargetCh: (raw[7] >> 4) & 1,
      matchTrimActive: (raw[7] & 0x20) !== 0,
      matchRecValid: (raw[7] & 0x40) !== 0,
      matchRecPermille: recRaw <= 1000 ? recRaw : null,
      activePreset: raw[17] & 0x0f,
      ch: [readChV3(8, 0x08), readChV3(18, 0x10)],
      eq,
      namUsedMask: dv.getUint32(50, true),
      irUsedMask: dv.getUint32(54, true),
      chColor: [raw[58], raw[59]],
      namColor,
      global: {
        volume: raw[60],
        bypass: raw[61] !== 0,
        inputGain: raw[62] - 20,
        loopback: raw[63] !== 0,
        usbVolume: raw[64],
        btEnable: raw[65] !== 0,
        btVolume: raw[66],
        midiChannel: raw[67],
        blockFrames: bfList[raw[68]] ?? 64,
      },
      globalEq: {
        enabled: raw[69] !== 0,
        bands: Array.from(raw.subarray(70, 75), (v) => v - 30),
        level: raw[75] - 24,
      },
    };
  }

  if (raw[0] === 2) {
    if (raw.length < 76) return null;
    const readChV2 = (off) => ({
      amp: 23 + raw[off],
      ampEnabled: true,
      gateTenths: dv.getUint16(off + 1, true),
      inputTenths: dv.getInt16(off + 3, true),
      outPermille: dv.getUint16(off + 5, true),
      colorPct: raw[off + 7] - 100,
      delayPct: raw[off + 8],
    });
    const eq = [];
    for (let i = 0; i < 10; i++) eq.push(dv.getInt16(30 + i * 2, true));
    const recRaw = dv.getUint16(28, true);
    return {
      type: 'state',
      activeCh: flags & 1,
      muted: (flags & 0x02) !== 0,
      configBypass: (flags & 0x04) !== 0,
      eqEnabled: (flags & 0x08) !== 0,
      sharedPre: (flags & 0x10) !== 0,
      graphReady: (flags & 0x20) !== 0,
      inMenu: (flags & 0x40) !== 0,
      midiThru: (flags & 0x80) !== 0,
      cabSlot: raw[2] < 3 ? (27 + raw[2]) : 28,
      cabEnabled: raw[2] < 3,
      blockFrames: bfList[raw[3]] ?? 64,
      inLevel: raw[4],
      outLevel: raw[5],
      cpuPct: raw[6],
      matchPhase: raw[7] & 0x0f,
      matchTargetCh: (raw[7] >> 4) & 1,
      matchTrimActive: (raw[7] & 0x20) !== 0,
      matchRecValid: (raw[7] & 0x40) !== 0,
      matchRecPermille: recRaw <= 1000 ? recRaw : null,
      activePreset: raw[17] & 0x0f,
      ch: [readChV2(8), readChV2(18)],
      eq,
      namUsedMask: 0,
      irUsedMask: 0,
      chColor: [0, 0],
      namColor: [...DEFAULT_SLOT_COLORS],
      global: {
        volume: raw[60],
        bypass: raw[61] !== 0,
        inputGain: raw[62] - 20,
        loopback: raw[63] !== 0,
        usbVolume: raw[64],
        btEnable: raw[65] !== 0,
        btVolume: raw[66],
        midiChannel: raw[67],
        blockFrames: bfList[raw[68]] ?? 64,
      },
      globalEq: {
        enabled: raw[69] !== 0,
        bands: Array.from(raw.subarray(70, 75), (v) => v - 30),
        level: raw[75] - 24,
      },
    };
  }

  const readCh = (off) => ({
    amp: 23 + raw[off],
    ampEnabled: true,
    gateTenths: dv.getUint16(off + 1, true),
    inputTenths: (raw[off + 3] - 48) * 5,
    outPermille: raw[off + 4] * 10,
    colorPct: raw[off + 5] - 100,
    delayPct: raw[off + 6],
  });

  const eq = [];
  for (let i = 0; i < 10; i++) eq.push(dv.getInt16(24 + i * 2, true));

  return {
    type: 'state',
    activeCh: flags & 1,
    muted: (flags & 0x02) !== 0,
    configBypass: (flags & 0x04) !== 0,
    eqEnabled: (flags & 0x08) !== 0,
    sharedPre: (flags & 0x10) !== 0,
    graphReady: (flags & 0x20) !== 0,
    inMenu: (flags & 0x40) !== 0,
    midiThru: false,
    cabSlot: raw[2] < 3 ? (27 + raw[2]) : 28,
    cabEnabled: raw[2] < 3,
    blockFrames: bfList[raw[3]] ?? 64,
    inLevel: raw[4],
    outLevel: raw[5],
    cpuPct: raw[6],
    matchPhase: raw[7] & 0x0f,
    matchTargetCh: (raw[7] >> 4) & 1,
    matchTrimActive: (raw[7] & 0x20) !== 0,
    matchRecValid: (raw[7] & 0x40) !== 0,
    matchRecPermille: raw[23] <= 100 ? raw[23] * 10 : null,
    activePreset: raw[15] & 0x0f,
    ch: [readCh(8), readCh(16)],
    eq,
    namUsedMask: 0,
    irUsedMask: 0,
    chColor: [0, 0],
    namColor: [...DEFAULT_SLOT_COLORS],
    global: {
      volume: raw[54],
      bypass: raw[55] !== 0,
      inputGain: raw[56] - 20,
      loopback: raw[57] !== 0,
      usbVolume: raw[58],
      btEnable: raw[59] !== 0,
      btVolume: raw[60],
      midiChannel: raw[61],
      blockFrames: bfList[raw[62]] ?? 64,
    },
    globalEq: {
      enabled: raw[63] !== 0,
      bands: Array.from(raw.subarray(64, 69), (v) => v - 30),
      level: raw[69] - 24,
    },
  };
}
