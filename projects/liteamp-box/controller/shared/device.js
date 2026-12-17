import './creator.js';
import './identity.js';
import { DEFAULT_SLOT_COLORS, LITEAMP_SYSEX_HEAD, pack7 } from './protocol.js';

function clamp(v, lo, hi) {
  return Math.max(lo, Math.min(hi, v));
}

function createDemoSimulator(onMessage) {
  const chDefaults = () => [
    { amp: 28, ampEnabled: true, gateTenths: 0, inputTenths: -80, outPermille: 830, colorPct: 0, delayPct: 15 },
    { amp: 28, ampEnabled: true, gateTenths: 220, inputTenths: 60, outPermille: 800, colorPct: 25, delayPct: 35 },
  ];
  const st = {
    activeCh: 0,
    muted: false,
    configBypass: false,
    eqEnabled: false,
    midiThru: false,
    cabSlot: 28,
    cabEnabled: true,
    inLevel: 3,
    outLevel: 5,
    cpuPct: 72,
    matchPhase: 0,
    matchTargetCh: 1,
    activePreset: 0,
    ch: chDefaults(),
    chColor: [0, 0],
    namColor: [...DEFAULT_SLOT_COLORS],
    eq: [120, 0, 4000, 0, 350, 0, 10, 1800, 0, 10],
  };

  const demoNams = { 0: 'FND-TwinDemo', 23: 'BuzzHigain', 24: 'GreatBasspre', 25: 'JetDrive', 26: 'JuiceFuzz', 27: 'JuiceHigain', 28: 'SonicDrive', 29: 'VirtualFuzz' };
  const demoIrs = { 0: '2x12 Demo', 27: 'Rock', 28: 'Straight', 29: 'Vintage' };
  const namMask = Object.keys(demoNams).reduce((acc, k) => (acc | (1 << Number(k))) >>> 0, 0);
  const irMask = Object.keys(demoIrs).reduce((acc, k) => (acc | (1 << Number(k))) >>> 0, 0);

  const cloneCh = (c) => ({ ...c });
  const presets = Array.from({ length: 16 }, (_, i) => ({
    valid: i < 3,
    name: i === 0 ? 'INIT' : i === 1 ? 'CRUNCH/LEAD' : i === 2 ? 'FUZZ CLEAN' : `PRESET ${String(i + 1).padStart(2, '0')}`,
    activeCh: i === 1 ? 1 : 0,
    cabSlot: i === 2 ? 29 : 28,
    cabEnabled: true,
    ch: i === 2
      ? [
          { amp: 25, ampEnabled: true, gateTenths: 0, inputTenths: -60, outPermille: 820, colorPct: -10, delayPct: 20 },
          { amp: 26, ampEnabled: true, gateTenths: 180, inputTenths: 40, outPermille: 780, colorPct: 30, delayPct: 35 },
        ]
      : chDefaults(),
  }));

  function emitState() {
    const raw = new Uint8Array(91);
    const dv = new DataView(raw.buffer);
    raw[0] = 3;
    raw[1] =
      (st.activeCh & 1) |
      (st.muted ? 0x02 : 0) |
      (st.configBypass ? 0x04 : 0) |
      (st.eqEnabled ? 0x08 : 0) |
      0x10 |
      0x20 |
      (st.midiThru ? 0x80 : 0);
    raw[2] = st.cabSlot;
    raw[3] = (st.cabEnabled ? 0x04 : 0) | (st.ch[0].ampEnabled ? 0x08 : 0) | (st.ch[1].ampEnabled ? 0x10 : 0);
    raw[4] = st.muted ? 0 : st.inLevel;
    raw[5] = st.muted ? 0 : st.outLevel;
    raw[6] = st.cpuPct;
    raw[7] = (st.matchPhase & 0x0f) | ((st.matchTargetCh & 1) << 4);
    for (let c = 0; c < 2; c++) {
      const off = 8 + c * 10;
      const cp = st.ch[c];
      raw[off] = cp.amp;
      dv.setUint16(off + 1, clamp(cp.gateTenths, 0, 800), true);
      dv.setInt16(off + 3, clamp(cp.inputTenths, -240, 120), true);
      dv.setUint16(off + 5, clamp(cp.outPermille, 0, 1000), true);
      raw[off + 7] = clamp(cp.colorPct + 100, 0, 200);
      raw[off + 8] = clamp(cp.delayPct, 0, 100);
      raw[off + 9] = c === 0 ? (st.activePreset & 0x0f) : 0;
    }
    dv.setUint16(28, 0xffff, true);
    for (let i = 0; i < 10; i++) dv.setInt16(30 + i * 2, st.eq[i], true);
    dv.setUint32(50, namMask, true);
    dv.setUint32(54, irMask, true);
    raw[58] = st.chColor[0];
    raw[59] = st.chColor[1];
    raw[60] = 100;
    raw[65] = 1;
    raw[66] = 100;
    for (let i = 0; i < 5; i++) raw[70 + i] = 30;
    raw[75] = 24;
    for (let i = 0; i < 15; i++) {
      const lo = st.namColor[i * 2] % 5;
      const hi = st.namColor[i * 2 + 1] % 5;
      raw[76 + i] = (lo & 0x0f) | ((hi & 0x0f) << 4);
    }
    const pkt = Uint8Array.from([...LITEAMP_SYSEX_HEAD, 0x11, ...pack7(raw), 0xf7]);
    queueMicrotask(() => onMessage(pkt));
  }

  function emitPresets() {
    const raw = new Uint8Array(257);
    raw[0] = st.activePreset & 0x0f;
    for (let i = 0; i < 16; i++) {
      const p = presets[i];
      const off = 1 + i * 16;
      raw[off] = (p.valid ? 1 : 0) | (p.cabEnabled ? 2 : 0) | (p.ch[0].ampEnabled ? 4 : 0) | (p.ch[1].ampEnabled ? 8 : 0);
      raw[off + 1] = (p.activeCh & 1) | ((p.ch[1].amp & 0x1f) << 1);
      raw[off + 2] = p.cabSlot;
      raw[off + 3] = p.ch[0].amp;
      const name = p.valid ? p.name : '';
      for (let j = 0; j < 12 && j < name.length; j++) raw[off + 4 + j] = name.charCodeAt(j) & 0x7f;
    }
    const pkt = Uint8Array.from([...LITEAMP_SYSEX_HEAD, 0x12, ...pack7(raw), 0xf7]);
    queueMicrotask(() => onMessage(pkt));
  }

  function applyChParam(ch, idx, val) {
    const cp = st.ch[ch & 1];
    if (idx === 0) {
      if (val >= 30) cp.ampEnabled = false;
      else { cp.amp = clamp(val, 0, 29); cp.ampEnabled = true; }
    } else if (idx === 1) cp.gateTenths = clamp(val, 0, 800);
    else if (idx === 2) cp.inputTenths = clamp(val, -240, 120);
    else if (idx === 3) cp.outPermille = clamp(val, 0, 1000);
    else if (idx === 4) cp.colorPct = clamp(val, -100, 100);
    else if (idx === 5) cp.delayPct = clamp(val, 0, 100);
  }

  return {
    transport: 'demo',
    initialModels: {
      nam: Array.from({ length: 30 }, (_, slot) => ({ slot, used: !!demoNams[slot], name: demoNams[slot] || '' })),
      ir: Array.from({ length: 30 }, (_, slot) => ({ slot, used: !!demoIrs[slot], name: demoIrs[slot] || '' })),
    },
    async send(bytes) {
      const b = bytes instanceof Uint8Array ? bytes : Uint8Array.from(bytes);
      if (b[0] === 0xf0 && b[1] === 0x7d && b[2] === 0x4c && b[3] === 0x41) {
        const cmd = b[4];
        if (cmd === 0x01) {
          emitState();
        } else if (cmd === 0x06) {
          emitPresets();
        } else if (cmd === 0x03 && b.length >= 9) {
          const id = b[5];
          const raw14 = (b[6] & 0x7f) | ((b[7] & 0x7f) << 7);
          const val = (raw14 & 0x2000) ? (raw14 - 0x4000) : raw14;
          if (id < 6) applyChParam(0, id, val);
          else if (id < 12) applyChParam(1, id - 6, val);
          else if (id === 12) {
            if (val >= 30) st.cabEnabled = false;
            else { st.cabSlot = clamp(val, 0, 29); st.cabEnabled = true; }
          } else if (id === 13) st.activeCh = val ? 1 : 0;
          else if (id === 14) st.muted = !!val;
          else if (id === 15) st.configBypass = !!val;
          else if (id === 16) st.eqEnabled = !!val;
          else if (id >= 17 && id < 27) st.eq[id - 17] = val;
          else if (id === 36) st.midiThru = !!val;
          else if (id === 37 || id === 38) st.ch[id === 37 ? 0 : 1].ampEnabled = !!val;
          else if (id === 39) st.cabEnabled = !!val;
          else if (id === 40 || id === 41) st.chColor[id - 40] = clamp(val, 0, 5);
          emitState();
        } else if (cmd === 0x07 && b.length >= 7) {
          const idx = b[5] & 0x0f;
          const nm = Array.from(b.subarray(6, b.length - 1), (c) => String.fromCharCode(c)).join('').trim();
          presets[idx] = {
            valid: true,
            name: nm || `PRESET ${String(idx + 1).padStart(2, '0')}`,
            activeCh: st.activeCh,
            cabSlot: st.cabSlot,
            cabEnabled: st.cabEnabled,
            ch: st.ch.map(cloneCh),
          };
          st.activePreset = idx;
          emitState();
          emitPresets();
        } else if (cmd === 0x08 && b.length >= 7) {
          const idx = b[5] & 0x0f;
          if (presets[idx]?.valid) {
            st.activePreset = idx;
            st.activeCh = presets[idx].activeCh;
            st.cabSlot = presets[idx].cabSlot;
            st.cabEnabled = presets[idx].cabEnabled;
            st.ch = presets[idx].ch.map(cloneCh);
          }
          emitState();
          emitPresets();
        } else if (cmd === 0x09 && b.length >= 7) {
          const idx = b[5] & 0x0f;
          presets[idx].valid = false;
          presets[idx].name = `PRESET ${String(idx + 1).padStart(2, '0')}`;
          emitPresets();
        } else if (cmd === 0x0a && b.length >= 7) {
          if (b[5] === 0x7f) st.namColor = [...DEFAULT_SLOT_COLORS];
          else if (b.length >= 8 && b[5] < 30) st.namColor[b[5]] = b[6] % 5;
          emitState();
        }
      } else if ((b[0] & 0xf0) === 0xb0 && b.length >= 3) {
        const cc = b[1], val = b[2];
        if (cc === 10) st.activeCh = val >= 64 ? 1 : 0;
        else if (cc === 11) {
          if (val >= 30) st.cabEnabled = false;
          else { st.cabSlot = val; st.cabEnabled = true; }
        } else if (cc === 12) st.muted = val >= 64;
        else if (cc === 19) st.midiThru = val >= 64;
        else if (cc === 26) st.ch[st.activeCh & 1].ampEnabled = val >= 64;
        else if (cc === 27) st.cabEnabled = val >= 64;
        else if (cc === 28 || cc === 29) st.chColor[cc - 28] = clamp(val, 0, 5);
        else if (cc === 36) st.ch[0].ampEnabled = val >= 64;
        else if (cc === 46) st.ch[1].ampEnabled = val >= 64;
        else if (cc === 15) {
          const src = val < 64 ? 0 : 1;
          st.ch[src ^ 1] = cloneCh(st.ch[src]);
        } else if (cc === 16) {
          if (val === 0) st.matchPhase = 0;
          else if (val === 1) st.matchPhase = 0;
          else if (val === 2 || (val >= 64 && val <= 95)) { st.matchTargetCh = 1; st.matchPhase = 2; }
          else if (val === 3 || val >= 96) { st.matchTargetCh = 0; st.matchPhase = 2; }
        }
        emitState();
      }
    },
    close() {},
  };
}

// Host-independent raw MIDI. Native host owns BT/USB framing. Browsers use Web MIDI.
export async function openDevice(target, onMessage, onDisconnect, { inputId, outputId } = {}) {
  if (new URLSearchParams(location.search).get('demo') === '1') {
    return createDemoSimulator(onMessage);
  }
  if (!navigator.requestMIDIAccess) {
    throw Error('This browser does not provide MIDI access. Open the controller in the companion app or a browser with Web MIDI.');
  }
  const access = await navigator.requestMIDIAccess({ sysex: true });
  const outputs = [...access.outputs.values()].filter((p) => p.state !== 'disconnected' && (outputId ? p.id === outputId : /resona\s*box/i.test(p.name)));
  const inputs = [...access.inputs.values()].filter((p) => p.state !== 'disconnected' && (inputId ? p.id === inputId : /resona\s*box/i.test(p.name)));
  if (!outputs.length || !inputs.length) {
    throw Error('No Resona Box MIDI device found. Check the connection and MIDI permission.');
  }
  if (outputs.length !== 1 || inputs.length !== 1) {
    throw Error('More than one matching MIDI device is available. Choose ports in the controller or disconnect other MIDI devices.');
  }
  const output = outputs[0];
  const input = inputs[0];
  const client = new ResonaBridge.Client((bytes) => output.send(bytes));
  input.onmidimessage = (event) => {
    client.handleMessage(event.data);
    onMessage(event.data);
  };
  let initialModels = null;
  try {
    const identity = await client.identify();
    if (identity.mode !== 'app' || identity.appId !== target.appId || identity.appVersion !== target.appVersion) {
      throw Error(`Requires ${target.appName || target.appId} v${target.appVersion}; the running App does not match.`);
    }
    try {
      const [nam, ir] = await Promise.all([
        client.modelSlots(ResonaBridge.MODEL_KIND[4]),
        client.modelSlots(ResonaBridge.MODEL_KIND[5]),
      ]);
      initialModels = { nam, ir };
    } catch {}
  } catch (e) {
    input.onmidimessage = null;
    client.close();
    throw e;
  }
  client.close();
  access.onstatechange = (event) => {
    if (event.port.state === 'disconnected') onDisconnect();
  };
  return {
    transport: window.CreatorHost ? 'native' : 'web-midi',
    initialModels,
    send: (bytes) => output.send(bytes),
    close() {
      input.onmidimessage = null;
      access.onstatechange = null;
    },
  };
}
