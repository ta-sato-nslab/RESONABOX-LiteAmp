// LiteAmp Utility UI ロジック (USB MIDI / Chrome BLE-MIDI / Demo 対応)
import {
  SLOT_COLOR_PALETTE, ACCENT_CHOICES, DEFAULT_SLOT_COLORS,
  EQ_FIELDS, CC, resolveChannelColor, isSameAmpChB,
  outputPermilleToDb, stepChannelParam, applyIncomingStandardMidi, encodeExactParam, encodeGetState,
  encodeSetGlobalEq, encodeRescanModels, encodeGetPresets, encodeSavePresetNamed,
  encodeLoadPreset, encodeDeletePreset, encodeSetNamColor, encodeCC, decodeLiteAmpSysEx,
} from './liteamp-midi.js';
import {
  parseNamToNa2l, decodeAndProcessIr, decodeBinToIr, encodeIrToBin,
  encodeFloatWav, computeIrGainMatch, computeIrSpectrumDb, TARGET_SR, IR_SAMPLES,
} from './dsp-models.js';
import { ResonaBridgeClient, ModelKind } from './resona-bridge.js';
import {
  listWebMidiPorts, openWebMidiTransport, openBleMidiTransport, openDemoTransport,
} from './transport.js';
import { getLang, setLang, t, applyStaticI18n } from './i18n.js';

const $ = (id) => document.getElementById(id);
const clamp = (v, lo, hi) => Math.max(lo, Math.min(hi, v));
const activeDrags = new WeakSet();

function trackRangeDrag(inp) {
  inp.addEventListener('pointerdown', () => activeDrags.add(inp));
  const end = () => activeDrags.delete(inp);
  inp.addEventListener('pointerup', end);
  inp.addEventListener('pointercancel', end);
  inp.addEventListener('blur', end);
}

function inkForHex(hex) {
  const m = /^#?([0-9a-f]{6})$/i.exec(String(hex || ''));
  if (!m) return '#0c0f14';
  const n = parseInt(m[1], 16);
  const chan = (c) => {
    const s = c / 255;
    return s <= 0.03928 ? s / 12.92 : Math.pow((s + 0.055) / 1.055, 2.4);
  };
  const lum = 0.2126 * chan((n >> 16) & 255) + 0.7152 * chan((n >> 8) & 255) + 0.0722 * chan(n & 255);
  return lum > 0.179 ? '#0c0f14' : '#ffffff';
}

let toastTimer = null;
function showToast(msg, tone = 'ok', ms = 3600) {
  const el = $('toast');
  if (!el) return;
  el.textContent = msg;
  el.classList.remove('hidden', 'ok', 'warn');
  if (tone === 'ok' || tone === 'warn') el.classList.add(tone);
  if (toastTimer) clearTimeout(toastTimer);
  toastTimer = setTimeout(() => el.classList.add('hidden'), ms);
}

function switchModelSubtab(subtab) {
  document.querySelectorAll('.subtab').forEach((b) => {
    b.classList.toggle('active', b.dataset.subtab === subtab);
  });
  document.querySelectorAll('.subtab-panel').forEach((p) => {
    p.classList.toggle('active', p.id === `subtab-${subtab}`);
  });
}

// 標準 Rock 参考値 (48kHz 1024サンプル実測値)
const DEFAULT_ROCK_REF = { energy: 4.72243 };

const app = {
  transport: null,
  bridge: null,
  deviceInfo: null,
  bundledManifest: null,
  bundledBusy: false,
  state: {
    activeCh: 0, muted: false, configBypass: false, eqEnabled: false, midiThru: false,
    cabSlot: 28, cabEnabled: true, blockFrames: 64, inLevel: 0, outLevel: 0, cpuPct: 0,
    matchPhase: 0, matchTargetCh: 1, activePreset: 0,
    ch: [
      { amp: 28, ampEnabled: true, gateTenths: 0, inputTenths: -80, outPermille: 830, colorPct: 0, delayPct: 15 },
      { amp: 28, ampEnabled: true, gateTenths: 220, inputTenths: 60, outPermille: 800, colorPct: 25, delayPct: 35 },
    ],
    eq: [120, 0, 4000, 0, 350, 0, 10, 1800, 0, 10],
    chColor: [0, 0],
    namColor: [...DEFAULT_SLOT_COLORS],
    namUsedMask: 0,
    irUsedMask: 0,
    global: { volume: 100, bypass: false, inputGain: 0, loopback: false, usbVolume: 100, btEnable: true, btVolume: 100, midiChannel: 0, blockFrames: 64 },
    globalEq: { enabled: false, bands: [0, 0, 0, 0, 0], level: 0 },
  },
  slotTab: 'nam',
  openGrids: { cab: false, ch0: false, ch1: false },
  selectedPreset: 0,
  presets: new Array(16).fill(null).map((_, i) => ({
    index: i, valid: i === 0, activeCh: 0, cabSlot: 28, cabEnabled: true, ch0Amp: 28, ch1Amp: 28, ch0AmpEnabled: true, ch1AmpEnabled: true,
    name: i === 0 ? 'INIT' : `PRESET ${String(i + 1).padStart(2, '0')}`,
  })),
  namSlots: new Array(30).fill(null).map((_, i) => ({ slot: i, used: false, name: '', bytes: 0 })),
  irSlots: new Array(30).fill(null).map((_, i) => ({ slot: i, used: false, name: '', bytes: 0 })),
  stagedNam: null,
  namError: null,
  stagedIrRawBuf: null,
  stagedIrProc: null,
  stagedIrMatched: null,
  refIrSamples: null,
  refIrMeta: { kind: 'rock' },
  logLines: [],
  sendTimers: new Map(),
};

function addLog(dir, bytes, note = '') {
  const hex = Array.from(bytes.slice(0, 24), (b) => b.toString(16).padStart(2, '0')).join(' ');
  const tail = bytes.length > 24 ? ` ... (${bytes.length}B)` : '';
  const ts = new Date().toLocaleTimeString('ja-JP', { hour12: false });
  app.logLines.push(`[${ts}] ${dir} ${hex}${tail}${note ? '  ' + note : ''}`);
  if (app.logLines.length > 120) app.logLines.shift();
  $('midiLog').textContent = app.logLines.join('\n');
  $('logCount').textContent = `(${app.logLines.length})`;
}

async function sendMidi(bytes, note = '') {
  if (!app.transport) return;
  if (note) addLog('TX', bytes, note);
  await app.transport.send(bytes);
}

function sendThrottled(key, bytes, note = '') {
  const prev = app.sendTimers.get(key);
  if (prev) clearTimeout(prev.t);
  const now = performance.now();
  if (!prev || now - prev.last >= 25) {
    app.sendTimers.set(key, { last: now, t: null });
    sendMidi(bytes, note).catch(() => {});
  } else {
    const t = setTimeout(() => {
      app.sendTimers.set(key, { last: performance.now(), t: null });
      sendMidi(bytes, note).catch(() => {});
    }, 28);
    app.sendTimers.set(key, { last: prev.last, t });
  }
}

// ---------------------------------------------------------------------------
// 接続管理
// ---------------------------------------------------------------------------
async function refreshUsbPorts() {
  try {
    const { inputs, outputs } = await listWebMidiPorts();
    const fill = (sel, list) => {
      sel.innerHTML = '';
      if (!list.length) {
        sel.add(new Option(t('status.noPort'), ''));
        return;
      }
      list.forEach((p) => sel.add(new Option(p.name, p.id)));
      const hit = list.find((p) => /resona\s*box/i.test(p.name));
      if (hit) sel.value = hit.id;
    };
    fill($('midiInSelect'), inputs);
    fill($('midiOutSelect'), outputs);
  } catch (e) {
    if (!app.transport) $('connText').textContent = e.message;
  }
}

function updateConnStatus() {
  if (app.transport) {
    $('connDot').classList.add('on');
    $('connText').textContent = t('status.connected', { label: app.transport.label });
  } else {
    $('connDot').classList.remove('on');
    $('connText').textContent = t('status.disconnected');
  }
}

function handleIncomingMidi(bytes) {
  // ResonaBridge 管理応答 (F0 7D 4E 43 71 ...)
  if (bytes[0] === 0xf0 && bytes[1] === 0x7d && bytes[2] === 0x4e && bytes[3] === 0x43) {
    app.bridge?.handleMessage(bytes);
    return;
  }
  // LiteAmp 状態スナップショット / プリセット一覧 (F0 7D 4C 41 11 / 12 ...)
  const msg = decodeLiteAmpSysEx(bytes);
  if (msg?.type === 'state') {
    const prevPreset = app.state.activePreset;
    app.state = msg;
    if (prevPreset !== msg.activePreset) app.selectedPreset = msg.activePreset;
    addLog('RX', bytes, 'STATE_SNAPSHOT');
    renderAll();
    return;
  }
  if (msg?.type === 'presets') {
    app.presets = msg.slots;
    app.state.activePreset = msg.activePreset;
    app.selectedPreset = msg.activePreset;
    addLog('RX', bytes, 'PRESET_LIST');
    renderPresetBar();
    return;
  }
  const prevPreset = app.state.activePreset;
  if (applyIncomingStandardMidi(app.state, bytes)) {
    if (prevPreset !== app.state.activePreset) app.selectedPreset = app.state.activePreset;
    addLog('RX', bytes, 'MIDI_SYNC');
    renderAll();
    return;
  }
  addLog('RX', bytes);
}

async function attachTransport(transport) {
  disconnectDevice();
  app.transport = transport;
  app.bridge = new ResonaBridgeClient((b) => transport.send(b), {
    chunkSize: transport.chunkSize,
    timeoutScale: transport.timeoutScale,
  });
  $('btnDisconnect').classList.remove('hidden');
  updateConnStatus();

  try {
    app.deviceInfo = await app.bridge.identify();
    const badge = $('appBadge');
    badge.textContent = `${app.deviceInfo.appName || app.deviceInfo.appId} v${app.deviceInfo.appVersion} (FW ${app.deviceInfo.firmware})`;
    badge.classList.remove('hidden');
  } catch (e) {
    addLog('ERR', [], `Identify: ${e.message}`);
  }

  await sendMidi(encodeGetState(), 'GET_STATE');
  await sendMidi(encodeGetPresets(), 'GET_PRESETS');
  await reloadModelSlots().catch((e) => addLog('ERR', [], `ModelSlots: ${e.message}`));
}

function disconnectDevice() {
  app.bridge?.close();
  app.transport?.close();
  app.bridge = null;
  app.transport = null;
  app.deviceInfo = null;
  updateConnStatus();
  $('appBadge').classList.add('hidden');
  $('btnDisconnect').classList.add('hidden');
}

async function reloadModelSlots() {
  if (!app.bridge) return;
  const [nams, irs] = await Promise.all([
    app.bridge.modelSlots(ModelKind.NAM),
    app.bridge.modelSlots(ModelKind.IR),
  ]);
  app.namSlots = nams;
  app.irSlots = irs;
  renderModelsTab();
  renderToneTab();
}

// ---------------------------------------------------------------------------
// パラメータ定義と UI 描画
// ---------------------------------------------------------------------------
const CH_KNOB_SPECS = [
  { key: 'gateTenths',   idx: 1, label: 'GATE', min: 0, max: 800, step: 5, def: 0,
    fmt: (v) => (v <= 0 ? 'OFF' : `${((-800 + v) / 10).toFixed(1)} dB`) },
  { key: 'inputTenths',  idx: 2, label: 'INPUT GAIN', min: -240, max: 120, step: 1, def: 0,
    fmt: (v) => `${v > 0 ? '+' : ''}${(v * 0.1).toFixed(1)} dB` },
  { key: 'outPermille',  idx: 3, label: 'OUTPUT', min: 0, max: 1000, step: 1, def: 800,
    fmt: (v) => (v === 0 ? '-INF' : `${outputPermilleToDb(v) >= 0 ? '+' : ''}${outputPermilleToDb(v).toFixed(1)} dB`) },
  { key: 'colorPct',     idx: 4, label: 'COLOR', min: -100, max: 100, step: 1, def: 0,
    fmt: (v) => (v === 0 ? 'OFF' : `${v > 0 ? '+' : ''}${v}%`) },
  { key: 'delayPct',     idx: 5, label: 'DELAY', min: 0, max: 100, step: 1, def: 0,
    fmt: (v) => (v === 0 ? 'OFF' : `${v}%`) },
];

function ampSlotLabel(slotIdx) {
  const s = clamp(Number(slotIdx) || 0, 0, 29);
  const slotObj = app.namSlots[s];
  return slotObj?.used && slotObj.name ? slotObj.name : `NAM ${String(s + 1).padStart(2, '0')}`;
}

function cabSlotLabel(slotIdx) {
  const s = clamp(Number(slotIdx) || 0, 0, 29);
  const slotObj = app.irSlots[s];
  return slotObj?.used && slotObj.name ? slotObj.name : `IR ${String(s + 1).padStart(2, '0')}`;
}

function getAvailableSlots(list) {
  return list.filter((item) => item.used);
}

function colorLabel(colorId) {
  const keys = ['color.auto', 'color.red', 'color.blue', 'color.green', 'color.yellow', 'color.purple'];
  return t(keys[colorId] || 'color.auto');
}

function slotColorInfo(slotIdx) {
  const s = clamp(Number(slotIdx) || 0, 0, 29);
  const ci = (app.state.namColor?.[s] ?? DEFAULT_SLOT_COLORS[s]) % 5;
  return SLOT_COLOR_PALETTE[ci];
}

function buildStaticControls() {
  // CH A / CH B のノブ生成
  [0, 1].forEach((ch) => {
    const wrap = $(`knobs${ch}`);
    wrap.innerHTML = '';
    CH_KNOB_SPECS.forEach((sp) => {
      const row = document.createElement('div');
      row.className = 'knob-row has-step';
      row.innerHTML =
        `<label>${sp.label}</label>` +
        `<button type="button" class="knob-step" aria-label="${sp.label} down">-</button>` +
        `<input type="range" id="ch${ch}_${sp.key}" min="${sp.min}" max="${sp.max}" step="${sp.step}">` +
        `<button type="button" class="knob-step" aria-label="${sp.label} up">+</button>` +
        `<span class="knob-val" id="val_ch${ch}_${sp.key}"></span>`;
      const inp = row.querySelector('input');
      const [btnDec, btnInc] = row.querySelectorAll('.knob-step');
      trackRangeDrag(inp);
      const nudge = (dir) => {
        const next = stepChannelParam(sp, app.state.ch[ch]?.[sp.key] ?? sp.def, dir);
        app.state.ch[ch][sp.key] = next;
        inp.value = next;
        $(`val_ch${ch}_${sp.key}`).textContent = sp.fmt(next);
        sendMidi(encodeExactParam(ch * 6 + sp.idx, next), `CH${ch ? 'B' : 'A'} ${sp.label}=${next}`);
      };
      btnDec.addEventListener('click', () => nudge(-1));
      btnInc.addEventListener('click', () => nudge(1));
      inp.addEventListener('input', () => {
        const val = Number(inp.value);
        app.state.ch[ch][sp.key] = val;
        $(`val_ch${ch}_${sp.key}`).textContent = sp.fmt(val);
        sendThrottled(`ch${ch}_${sp.idx}`, encodeExactParam(ch * 6 + sp.idx, val), `CH${ch ? 'B' : 'A'} ${sp.label}=${val}`);
      });
      inp.addEventListener('dblclick', () => {
        inp.value = sp.def;
        inp.dispatchEvent(new Event('input'));
      });
      wrap.appendChild(row);
    });
  });

  // 4-Band EQ 生成
  const eqGrid = $('eqBandsGrid');
  eqGrid.innerHTML = '';
  const bandOrder = ['LOW', 'MID 1', 'MID 2', 'HIGH'];
  bandOrder.forEach((bandName) => {
    const box = document.createElement('div');
    box.className = 'eq-band-box';
    box.innerHTML = `<h4>${bandName}</h4>`;
    EQ_FIELDS.forEach((f, idx) => {
      if (f.band !== bandName) return;
      const row = document.createElement('div');
      row.className = 'knob-row';
      const fmtVal = (v) => (f.unit === 'Hz' ? `${v} Hz` : f.unit === 'dB' ? `${v > 0 ? '+' : ''}${(v * 0.5).toFixed(1)} dB` : `${(v * 0.1).toFixed(1)}`);
      if (f.log) {
        row.innerHTML = `<label>${f.label}</label><input type="range" id="eqf_${idx}" min="0" max="1000" step="1"><span class="knob-val" id="val_eqf_${idx}"></span>`;
        const inp = row.querySelector('input');
        trackRangeDrag(inp);
        inp.addEventListener('input', () => {
          const t = Number(inp.value) / 1000;
          const hz = Math.round(f.min * Math.pow(f.max / f.min, t));
          app.state.eq[idx] = hz;
          $(`val_eqf_${idx}`).textContent = fmtVal(hz);
          drawEqCurve();
          sendThrottled(`eq_${idx}`, encodeExactParam(f.exactId, hz), `EQ ${f.label}=${hz}`);
        });
        inp.addEventListener('dblclick', () => {
          app.state.eq[idx] = f.def;
          renderEqTab();
          sendMidi(encodeExactParam(f.exactId, f.def), `EQ Reset ${f.label}`);
        });
      } else {
        row.innerHTML = `<label>${f.label}</label><input type="range" id="eqf_${idx}" min="${f.min}" max="${f.max}" step="1"><span class="knob-val" id="val_eqf_${idx}"></span>`;
        const inp = row.querySelector('input');
        trackRangeDrag(inp);
        inp.addEventListener('input', () => {
          const val = Number(inp.value);
          app.state.eq[idx] = val;
          $(`val_eqf_${idx}`).textContent = fmtVal(val);
          drawEqCurve();
          sendThrottled(`eq_${idx}`, encodeExactParam(f.exactId, val), `EQ ${f.label}=${val}`);
        });
        inp.addEventListener('dblclick', () => {
          inp.value = f.def;
          inp.dispatchEvent(new Event('input'));
        });
      }
      box.appendChild(row);
    });
    eqGrid.appendChild(box);
  });

  // スロット選択肢 (1..30)
  ['namTargetSlot', 'irTargetSlot', 'irRefSlotSelect', 'bundledNamSlot', 'bundledIrSlot'].forEach((id) => {
    const sel = $(id);
    if (!sel) return;
    sel.innerHTML = '';
    for (let i = 0; i < 30; i++) sel.add(new Option(`Slot ${i + 1}`, String(i)));
  });
  $('namTargetSlot').value = '28';
  $('irTargetSlot').value = '28';
  $('irRefSlotSelect').value = '27';
  if ($('bundledNamSlot')) $('bundledNamSlot').value = '23';
  if ($('bundledIrSlot')) $('bundledIrSlot').value = '27';
  if ($('bundledNamStart')) {
    const sel = $('bundledNamStart');
    sel.innerHTML = '';
    for (let i = 0; i <= 23; i++) sel.add(new Option(`Slot ${i + 1}..${i + 7}`, String(i)));
    sel.value = '23';
  }
  if ($('bundledIrStart')) {
    const sel = $('bundledIrStart');
    sel.innerHTML = '';
    for (let i = 0; i <= 27; i++) sel.add(new Option(`Slot ${i + 1}..${i + 3}`, String(i)));
    sel.value = '27';
  }

  buildGlobalTab();
}

function buildGlobalTab() {
  const gs = $('globalSettingsList');
  gs.innerHTML = '';
  const appendSection = (title) => {
    const h = document.createElement('div');
    h.className = 'global-section-title';
    h.textContent = title;
    gs.appendChild(h);
  };

  const colorOpts = ACCENT_CHOICES.map((c) => ({ v: c.id, t: colorLabel(c.id) }));
  const specs = [
    { section: t('global.secApp'), key: 'chColor0', exactId: 40, type: 'colorSelect', stateKind: 'chColor', idx: 0, label: t('global.chAColor'), opts: colorOpts },
    { key: 'chColor1', exactId: 41, type: 'colorSelect', stateKind: 'chColor', idx: 1, label: t('global.chBColor'), opts: colorOpts },
    { key: 'midiThru', exactId: 36, type: 'bool', stateRoot: 'root', label: t('global.midiThru') },
    { key: 'blockFrames', exactId: 35, type: 'select', label: t('global.blockFrames'),
      opts: [{ v: 64, t: '64 (~3.8 ms)' }, { v: 128, t: '128 (~6.5 ms)' }, { v: 256, t: '256 (~11.8 ms)' }] },
    { section: t('global.secDevice'), key: 'volume', exactId: 27, type: 'range', min: 0, max: 100, label: 'Master Volume', fmt: (v) => `${v}%` },
    { key: 'bypass', exactId: 28, type: 'bool', label: 'Global Bypass (Dry)' },
    { key: 'inputGain', exactId: 29, type: 'range', min: -20, max: 20, label: 'Input Gain', fmt: (v) => `${v > 0 ? '+' : ''}${v} dB` },
    { key: 'loopback', exactId: 30, type: 'bool', label: 'USB Loopback' },
    { key: 'usbVolume', exactId: 31, type: 'range', min: 0, max: 100, label: 'USB Audio Volume', fmt: (v) => `${v}%` },
    { key: 'btEnable', exactId: 32, type: 'bool', label: t('global.btEnable') },
    { key: 'btVolume', exactId: 33, type: 'range', min: 0, max: 100, label: 'Bluetooth Volume', fmt: (v) => `${v}%` },
    { key: 'midiChannel', exactId: 34, type: 'select', label: t('global.midiChannel'),
      opts: [{ v: 0, t: t('global.omni') }, ...Array.from({ length: 16 }, (_, i) => ({ v: i + 1, t: `CH ${i + 1}` }))] },
  ];
  specs.forEach((sp) => {
    if (sp.section) appendSection(sp.section);
    const row = document.createElement('div');
    if (sp.type === 'range') {
      row.className = 'knob-row';
      row.innerHTML = `<label>${sp.label}</label><input type="range" id="g_${sp.key}" min="${sp.min}" max="${sp.max}" step="1"><span class="knob-val" id="vg_${sp.key}"></span>`;
      const inp = row.querySelector('input');
      trackRangeDrag(inp);
      inp.addEventListener('input', () => {
        const val = Number(inp.value);
        app.state.global[sp.key] = val;
        $(`vg_${sp.key}`).textContent = sp.fmt(val);
        sendThrottled(`g_${sp.key}`, encodeExactParam(sp.exactId, val), `GLOBAL ${sp.key}=${val}`);
      });
    } else if (sp.type === 'bool') {
      row.className = 'knob-row bool-row';
      row.innerHTML = `<label>${sp.label}</label><label class="toggle"><input type="checkbox" id="g_${sp.key}"><span>ON / OFF</span></label>`;
      const chk = row.querySelector('input');
      chk.addEventListener('change', () => {
        if (sp.stateRoot === 'root') {
          app.state[sp.key] = chk.checked;
        } else {
          app.state.global[sp.key] = chk.checked;
        }
        sendMidi(encodeExactParam(sp.exactId, chk.checked ? 1 : 0), `GLOBAL ${sp.key}=${chk.checked}`);
      });
    } else if (sp.type === 'colorSelect') {
      row.className = 'knob-row select-row';
      row.innerHTML = `<label>${sp.label}</label><div class="color-select-wrap"><span id="g_chColorDot${sp.idx}" class="swatch-dot swatch-lg" aria-hidden="true"></span><select class="sel" id="g_${sp.key}"></select></div>`;
      const sel = row.querySelector('select');
      sp.opts.forEach((o) => sel.add(new Option(o.t, String(o.v))));
      sel.addEventListener('change', () => {
        const val = Number(sel.value);
        if (!app.state.chColor) app.state.chColor = [0, 0];
        app.state.chColor[sp.idx] = val;
        renderAll();
        sendMidi(encodeExactParam(sp.exactId, val), `GLOBAL ${sp.key}=${val}`);
      });
    } else {
      row.className = 'knob-row select-row';
      row.innerHTML = `<label>${sp.label}</label><select class="sel" id="g_${sp.key}"></select>`;
      const sel = row.querySelector('select');
      sp.opts.forEach((o) => sel.add(new Option(o.t, String(o.v))));
      sel.addEventListener('change', () => {
        const val = Number(sel.value);
        app.state.global[sp.key] = val;
        sendMidi(encodeExactParam(sp.exactId, val), `GLOBAL ${sp.key}=${val}`);
      });
    }
    gs.appendChild(row);
  });

  // システム Global 5-Band EQ
  const geqWrap = $('geqSliders');
  geqWrap.innerHTML = '';
  const bandLabels = ['100 Hz', '250 Hz', '630 Hz', '1.6 kHz', '4.0 kHz'];
  bandLabels.forEach((lbl, i) => {
    const row = document.createElement('div');
    row.className = 'knob-row';
    row.innerHTML = `<label>${lbl}</label><input type="range" id="geq_b${i}" min="-30" max="30" step="1"><span class="knob-val" id="vgeq_b${i}"></span>`;
    const inp = row.querySelector('input');
    trackRangeDrag(inp);
    inp.addEventListener('input', () => {
      app.state.globalEq.bands[i] = Number(inp.value);
      $(`vgeq_b${i}`).textContent = `${Number(inp.value) > 0 ? '+' : ''}${(Number(inp.value) * 0.5).toFixed(1)} dB`;
      sendThrottled('geq', encodeSetGlobalEq(app.state.globalEq.enabled, app.state.globalEq.bands, app.state.globalEq.level, 0), 'GLOBAL_EQ live');
    });
    geqWrap.appendChild(row);
  });
  const lvlRow = document.createElement('div');
  lvlRow.className = 'knob-row';
  lvlRow.innerHTML = `<label>Master Level</label><input type="range" id="geq_lvl" min="-24" max="24" step="1"><span class="knob-val" id="vgeq_lvl"></span>`;
  const lvlInp = lvlRow.querySelector('input');
  trackRangeDrag(lvlInp);
  lvlInp.addEventListener('input', () => {
    app.state.globalEq.level = Number(lvlInp.value);
    $('vgeq_lvl').textContent = `${Number(lvlInp.value) > 0 ? '+' : ''}${(Number(lvlInp.value) * 0.5).toFixed(1)} dB`;
    sendThrottled('geq', encodeSetGlobalEq(app.state.globalEq.enabled, app.state.globalEq.bands, app.state.globalEq.level, 0), 'GLOBAL_EQ level');
  });
  geqWrap.appendChild(lvlRow);
}

function renderAll() {
  const st = app.state;
  const col = resolveChannelColor(st, st.activeCh);
  document.documentElement.style.setProperty('--accent', col.hex);
  document.documentElement.style.setProperty('--accent-dim', col.hex === '#FFFFFF' ? 'rgba(255,255,255,0.18)' : `${col.hex}2e`);
  document.documentElement.style.setProperty('--accent-ink', inkForHex(col.hex));

  [0, 1].forEach((ch) => {
    const c = resolveChannelColor(st, ch);
    const panel = $(`panelCh${ch}`);
    if (panel) {
      panel.style.setProperty('--ch-accent', c.hex);
      panel.style.setProperty('--ch-accent-soft', c.hex === '#FFFFFF' ? 'rgba(255,255,255,0.18)' : `${c.hex}2e`);
      panel.style.setProperty('--ch-ink', inkForHex(c.hex));
    }
  });

  $('meterIn').style.width = `${(st.inLevel / 9) * 100}%`;
  $('meterOut').style.width = `${(st.outLevel / 9) * 100}%`;
  $('cpuBadge').textContent = `CPU ${st.cpuPct}%`;
  $('latBadge').textContent = `${st.blockFrames}f`;
  $('btnQuickMute').classList.toggle('muted-on', st.muted);
  $('btnQuickMute').textContent = st.muted ? 'MUTED' : 'MUTE';

  renderToneTab();
  renderEqTab();
  renderModelsTab();
  renderGlobalTab();
}

function renderPresetBar() {
  const sel = $('presetSelect');
  const inp = $('presetNameInput');
  if (!sel || !inp) return;

  const active = app.state.activePreset ?? 0;
  const sig = `${active}|` + app.presets.map((p) => `${p.valid ? 1 : 0}:${p.name}`).join(',');
  if (sel.dataset.sig !== sig) {
    sel.dataset.sig = sig;
    sel.innerHTML = '';
    app.presets.forEach((p, idx) => {
      const num = `P${String(idx + 1).padStart(2, '0')}`;
      const mark = p.valid && idx === active ? '★ ' : '';
      const text = p.valid ? `${mark}${num} ${p.name}` : `${num} (EMPTY)`;
      sel.add(new Option(text, String(idx)));
    });
  }
  app.selectedPreset = clamp(app.selectedPreset ?? 0, 0, 15);
  sel.value = String(app.selectedPreset);

  const cur = app.presets[app.selectedPreset];
  if (document.activeElement !== inp) {
    inp.value = cur?.valid ? cur.name : '';
  }
  $('btnPresetLoad').disabled = !cur?.valid;
  $('btnPresetDelete').disabled = !cur?.valid;
}

function renderToneTab() {
  renderPresetBar();
  const st = app.state;
  const lang = getLang();
  $('btnSelectChA').classList.toggle('active', st.activeCh === 0);
  $('btnSelectChB').classList.toggle('active', st.activeCh === 1);
  $('panelCh0').classList.toggle('active-ch', st.activeCh === 0);
  $('panelCh1').classList.toggle('active-ch', st.activeCh === 1);

  const cabToggle = $('btnCabToggle');
  cabToggle.textContent = st.cabEnabled ? t('tone.cabOn') : t('tone.cabOff');
  cabToggle.classList.toggle('state-on', !!st.cabEnabled);
  cabToggle.classList.toggle('state-off', !st.cabEnabled);
  cabToggle.onclick = () => {
    st.cabEnabled = !st.cabEnabled;
    renderAll();
    sendMidi(encodeExactParam(39, st.cabEnabled ? 1 : 0), `CAB=${st.cabEnabled ? 'ON' : 'OFF'}`);
  };

  const availIrs = getAvailableSlots(app.irSlots);
  const cabSelectList = availIrs.length ? availIrs : app.irSlots;
  const cabSel = $('cabSlotSelect');
  const cabListSig = `${lang}|${st.cabSlot}|` + cabSelectList.map((r) => `${r.slot}:${r.used ? 1 : 0}:${r.name}`).join(',');
  if (cabSel.dataset.sig !== cabListSig) {
    cabSel.dataset.sig = cabListSig;
    cabSel.innerHTML = '';
    cabSelectList.forEach((row) => {
      const label = `${String(row.slot + 1).padStart(2, '0')}: ${row.used ? (row.name || t('models.unnamed')) : t('models.empty')}`;
      cabSel.add(new Option(label, String(row.slot)));
    });
    if (!cabSelectList.some((r) => r.slot === st.cabSlot)) {
      cabSel.add(new Option(`${String(st.cabSlot + 1).padStart(2, '0')}: ${cabSlotLabel(st.cabSlot)}`, String(st.cabSlot)));
    }
  }
  cabSel.value = String(st.cabSlot);
  cabSel.onchange = () => {
    const slot = Number(cabSel.value);
    st.cabSlot = slot;
    st.cabEnabled = true;
    renderAll();
    sendMidi(encodeExactParam(12, slot), `CAB_SLOT=${slot}`);
  };

  const cabToggleBtn = $('btnCabGridToggle');
  const cabCount = availIrs.length || 30;
  if (cabToggleBtn) {
    cabToggleBtn.classList.toggle('active', app.openGrids.cab);
    cabToggleBtn.setAttribute('aria-expanded', app.openGrids.cab ? 'true' : 'false');
    cabToggleBtn.textContent = app.openGrids.cab ? t('tone.listClose') : t('tone.listOpen', { count: cabCount });
    cabToggleBtn.onclick = () => {
      app.openGrids.cab = !app.openGrids.cab;
      renderToneTab();
      if (app.openGrids.cab) {
        cabWrap.querySelector('button.active')?.scrollIntoView({ block: 'nearest' });
      }
    };
  }

  const cabWrap = $('cabButtons');
  cabWrap.classList.toggle('hidden', !app.openGrids.cab || !availIrs.length);
  const cabBtnsSig = availIrs.map((r) => `${r.slot}:${r.name}`).join(',');
  if (cabWrap.dataset.sig !== cabBtnsSig) {
    cabWrap.dataset.sig = cabBtnsSig;
    cabWrap.innerHTML = '';
    availIrs.forEach((row) => {
      const b = document.createElement('button');
      b.type = 'button';
      b.className = 'btn tiny';
      b.dataset.slot = String(row.slot);
      b.textContent = `${row.slot + 1}: ${row.name || `IR ${row.slot + 1}`}`;
      b.title = `Slot ${row.slot + 1}: ${row.name || `IR ${row.slot + 1}`}`;
      b.onclick = () => {
        st.cabSlot = row.slot;
        st.cabEnabled = true;
        renderAll();
        sendMidi(encodeExactParam(12, row.slot), `CAB_SLOT=${row.slot}`);
      };
      cabWrap.appendChild(b);
    });
  }
  cabWrap.querySelectorAll('button[data-slot]').forEach((b) => {
    b.classList.toggle('active', !!st.cabEnabled && Number(b.dataset.slot) === st.cabSlot);
  });

  const availNams = getAvailableSlots(app.namSlots);
  const namSelectList = availNams.length ? availNams : app.namSlots;
  const namCount = availNams.length || 30;

  [0, 1].forEach((ch) => {
    const cp = st.ch[ch];
    const chCol = resolveChannelColor(st, ch);
    const isActive = st.activeCh === ch;
    const gridKey = ch === 0 ? 'ch0' : 'ch1';
    const isGridOpen = !!app.openGrids[gridKey];

    const tag = $(`ch${ch}AmpTag`);
    tag.textContent = cp.ampEnabled ? ampSlotLabel(cp.amp) : 'OFF';
    tag.classList.toggle('is-off', !cp.ampEnabled);

    const dot = $(`chColorDot${ch}`);
    if (dot) dot.style.background = chCol.hex;

    const actBtn = document.querySelector(`[data-activate-ch="${ch}"]`);
    if (actBtn) {
      actBtn.classList.toggle('is-active', isActive);
      actBtn.disabled = isActive;
      actBtn.textContent = isActive ? t('tone.activeBadge') : t('tone.activateCh');
    }

    const ampToggle = $(`btnAmpToggle${ch}`);
    ampToggle.textContent = cp.ampEnabled ? t('tone.ampOn') : t('tone.ampOff');
    ampToggle.classList.toggle('state-on', !!cp.ampEnabled);
    ampToggle.classList.toggle('state-off', !cp.ampEnabled);
    ampToggle.onclick = () => {
      cp.ampEnabled = !cp.ampEnabled;
      renderAll();
      sendMidi(encodeExactParam(37 + ch, cp.ampEnabled ? 1 : 0), `CH${ch ? 'B' : 'A'} AMP=${cp.ampEnabled ? 'ON' : 'OFF'}`);
    };

    const ampSel = $(`ampSelect${ch}`);
    const namListSig = `${lang}|${cp.amp}|` + namSelectList.map((r) => `${r.slot}:${r.used ? 1 : 0}:${r.name}`).join(',');
    if (ampSel.dataset.sig !== namListSig) {
      ampSel.dataset.sig = namListSig;
      ampSel.innerHTML = '';
      namSelectList.forEach((row) => {
        const label = `${String(row.slot + 1).padStart(2, '0')}: ${row.used ? (row.name || t('models.unnamed')) : t('models.empty')}`;
        ampSel.add(new Option(label, String(row.slot)));
      });
      if (!namSelectList.some((r) => r.slot === cp.amp)) {
        ampSel.add(new Option(`${String(cp.amp + 1).padStart(2, '0')}: ${ampSlotLabel(cp.amp)}`, String(cp.amp)));
      }
    }
    ampSel.value = String(cp.amp);
    ampSel.onchange = () => {
      const slot = Number(ampSel.value);
      cp.amp = slot;
      cp.ampEnabled = true;
      renderAll();
      sendMidi(encodeExactParam(ch * 6, slot), `CH${ch ? 'B' : 'A'} AMP_SLOT=${slot}`);
    };

    const ampToggleBtn = $(`btnAmpGridToggle${ch}`);
    const grid = $(`ampGrid${ch}`);
    if (ampToggleBtn) {
      ampToggleBtn.classList.toggle('active', isGridOpen);
      ampToggleBtn.setAttribute('aria-expanded', isGridOpen ? 'true' : 'false');
      ampToggleBtn.textContent = isGridOpen ? t('tone.listClose') : t('tone.listOpen', { count: namCount });
      ampToggleBtn.onclick = () => {
        app.openGrids[gridKey] = !app.openGrids[gridKey];
        renderToneTab();
        if (app.openGrids[gridKey]) {
          grid.querySelector('.amp-chip.selected')?.scrollIntoView({ block: 'nearest' });
        }
      };
    }

    grid.classList.toggle('hidden', !isGridOpen);
    const gridListSig = `${lang}|` + availNams.map((r) => `${r.slot}:${r.name}`).join(',');
    if (grid.dataset.sig !== gridListSig) {
      grid.dataset.sig = gridListSig;
      grid.innerHTML = '';
      if (!availNams.length) {
        const msg = document.createElement('span');
        msg.className = 'hint';
        msg.textContent = t('tone.noModelsHint');
        grid.appendChild(msg);
      } else {
        availNams.forEach((row) => {
          const btn = document.createElement('button');
          btn.type = 'button';
          btn.className = 'amp-chip';
          btn.dataset.slot = String(row.slot);
          btn.innerHTML = `<span class="swatch-dot"></span><span class="amp-chip-txt"></span>`;
          btn.querySelector('.amp-chip-txt').textContent = `${row.slot + 1}: ${row.name || `NAM ${row.slot + 1}`}`;
          btn.onclick = () => {
            cp.amp = row.slot;
            cp.ampEnabled = true;
            renderAll();
            sendMidi(encodeExactParam(ch * 6, row.slot), `CH${ch ? 'B' : 'A'} AMP_SLOT=${row.slot}`);
          };
          grid.appendChild(btn);
        });
      }
    }
    grid.querySelectorAll('.amp-chip[data-slot]').forEach((btn) => {
      const slot = Number(btn.dataset.slot);
      const isSel = cp.ampEnabled && cp.amp === slot;
      const chipHex = (ch === 1 && isSel && (st.chColor?.[1] ?? 0) === 0 && (st.ch[0]?.ampEnabled ? st.ch[0].amp : 30) === slot)
        ? '#FFFFFF'
        : slotColorInfo(slot).hex;
      btn.classList.toggle('selected', isSel);
      btn.style.setProperty('--chip-col', chipHex);
      const dotEl = btn.querySelector('.swatch-dot');
      if (dotEl) dotEl.style.background = chipHex;
    });
    CH_KNOB_SPECS.forEach((sp) => {
      const inp = $(`ch${ch}_${sp.key}`);
      if (inp && !activeDrags.has(inp)) {
        inp.value = cp[sp.key];
        $(`val_ch${ch}_${sp.key}`).textContent = sp.fmt(cp[sp.key]);
      }
    });
  });
}

function renderEqTab() {
  $('eqEnableChk').checked = !!app.state.eqEnabled;
  EQ_FIELDS.forEach((f, idx) => {
    const v = app.state.eq[idx];
    const inp = $(`eqf_${idx}`);
    if (!inp || activeDrags.has(inp)) return;
    if (f.log) {
      inp.value = Math.round(1000 * (Math.log(Math.max(f.min, v) / f.min) / Math.log(f.max / f.min)));
      $(`val_eqf_${idx}`).textContent = `${v} Hz`;
    } else {
      inp.value = v;
      $(`val_eqf_${idx}`).textContent = f.unit === 'dB'
        ? `${v > 0 ? '+' : ''}${(v * 0.5).toFixed(1)} dB`
        : `${(v * 0.1).toFixed(1)}`;
    }
  });
  drawEqCurve();
}

function calcBiquadMag(type, freq, gainDb, q, fEval) {
  const w0 = (2 * Math.PI * freq) / TARGET_SR;
  const w = (2 * Math.PI * fEval) / TARGET_SR;
  const A = Math.pow(10, gainDb / 40);
  const cos0 = Math.cos(w0), sin0 = Math.sin(w0);
  let b0, b1, b2, a0, a1, a2;
  if (type === 'peaking') {
    const alpha = sin0 / (2 * q);
    b0 = 1 + alpha * A; b1 = -2 * cos0; b2 = 1 - alpha * A;
    a0 = 1 + alpha / A; a1 = -2 * cos0; a2 = 1 - alpha / A;
  } else {
    const alpha = (sin0 / 2) * Math.SQRT2;
    const sqA = 2 * Math.sqrt(A) * alpha;
    if (type === 'lowshelf') {
      b0 = A * ((A + 1) - (A - 1) * cos0 + sqA);
      b1 = 2 * A * ((A - 1) - (A + 1) * cos0);
      b2 = A * ((A + 1) - (A - 1) * cos0 - sqA);
      a0 = (A + 1) + (A - 1) * cos0 + sqA;
      a1 = -2 * ((A - 1) + (A + 1) * cos0);
      a2 = (A + 1) + (A - 1) * cos0 - sqA;
    } else {
      b0 = A * ((A + 1) + (A - 1) * cos0 + sqA);
      b1 = -2 * A * ((A - 1) + (A + 1) * cos0);
      b2 = A * ((A + 1) + (A - 1) * cos0 - sqA);
      a0 = (A + 1) - (A - 1) * cos0 + sqA;
      a1 = 2 * ((A - 1) - (A + 1) * cos0);
      a2 = (A + 1) - (A - 1) * cos0 - sqA;
    }
  }
  const cos1 = Math.cos(w), sin1 = Math.sin(w);
  const cos2 = Math.cos(2 * w), sin2 = Math.sin(2 * w);
  const nr = b0 + b1 * cos1 + b2 * cos2, ni = -b1 * sin1 - b2 * sin2;
  const dr = a0 + a1 * cos1 + a2 * cos2, di = -a1 * sin1 - a2 * sin2;
  return 10 * Math.log10((nr * nr + ni * ni) / Math.max(dr * dr + di * di, 1e-18));
}

function drawEqCurve() {
  const cv = $('eqCurveCanvas');
  const ctx = cv.getContext('2d');
  const W = cv.width, H = cv.height;
  ctx.clearRect(0, 0, W, H);

  // グリッド
  ctx.strokeStyle = '#1f2937';
  ctx.lineWidth = 1;
  [-12, -6, 0, 6, 12].forEach((db) => {
    const y = H / 2 - (db / 15) * (H * 0.44);
    ctx.beginPath(); ctx.moveTo(0, y); ctx.lineTo(W, y); ctx.stroke();
    ctx.fillStyle = '#64748b'; ctx.font = '11px monospace';
    ctx.fillText(`${db > 0 ? '+' : ''}${db}dB`, 6, y - 3);
  });
  [50, 100, 250, 500, 1000, 2000, 5000, 10000].forEach((f) => {
    const x = (Math.log10(f / 20) / Math.log10(20000 / 20)) * W;
    ctx.beginPath(); ctx.moveTo(x, 0); ctx.lineTo(x, H); ctx.stroke();
    ctx.fillStyle = '#64748b';
    ctx.fillText(f >= 1000 ? `${f / 1000}k` : `${f}`, x + 3, H - 6);
  });

  const eq = app.state.eq;
  const accent = getComputedStyle(document.documentElement).getPropertyValue('--accent').trim() || '#ff4055';
  ctx.strokeStyle = app.state.eqEnabled ? accent : '#64748b';
  ctx.lineWidth = 2.5;
  ctx.beginPath();
  for (let px = 0; px < W; px++) {
    const f = 20 * Math.pow(1000, px / W);
    let db = 0;
    db += calcBiquadMag('lowshelf', eq[0], eq[1] * 0.5, 0.707, f);
    db += calcBiquadMag('highshelf', eq[2], eq[3] * 0.5, 0.707, f);
    db += calcBiquadMag('peaking', eq[4], eq[5] * 0.5, eq[6] * 0.1, f);
    db += calcBiquadMag('peaking', eq[7], eq[8] * 0.5, eq[9] * 0.1, f);
    const y = clamp(H / 2 - (db / 15) * (H * 0.44), 4, H - 4);
    if (px === 0) ctx.moveTo(px, y); else ctx.lineTo(px, y);
  }
  ctx.stroke();
}

function renderModelsTab() {
  const isNam = app.slotTab === 'nam';
  const lang = getLang();
  $('btnShowNamSlots').classList.toggle('active', isNam);
  $('btnShowIrSlots').classList.toggle('active', !isNam);
  $('btnResetNamColors')?.classList.toggle('hidden', !isNam);
  $('thSlotColor')?.classList.toggle('hidden', !isNam);

  const st = app.state;
  const summary = $('slotAssignSummary');
  summary.innerHTML = '';
  const pills = [
    `CH A: ${st.ch[0]?.ampEnabled ? `S${st.ch[0].amp + 1} (${ampSlotLabel(st.ch[0].amp)})` : 'OFF'}`,
    `CH B: ${st.ch[1]?.ampEnabled ? `S${st.ch[1].amp + 1} (${ampSlotLabel(st.ch[1].amp)})` : 'OFF'}`,
    `CAB: ${st.cabEnabled ? `S${st.cabSlot + 1} (${cabSlotLabel(st.cabSlot)})` : 'OFF'}`,
  ];
  pills.forEach((txt) => {
    const sp = document.createElement('span');
    sp.className = 'assign-pill';
    sp.textContent = txt;
    summary.appendChild(sp);
  });

  const list = isNam ? app.namSlots : app.irSlots;
  const tbody = $('slotsTableBody');
  const assignKey = `${st.ch[0]?.ampEnabled ? st.ch[0].amp : -1},${st.ch[1]?.ampEnabled ? st.ch[1].amp : -1},${st.cabEnabled ? st.cabSlot : -1}`;
  const tableSig = `${lang}|${isNam ? 'nam' : 'ir'}|${assignKey}|` + list.map((r, i) => `${r.used ? 1 : 0}:${r.name}:${r.bytes}:${isNam ? slotColorInfo(i).id : 0}`).join(';');
  if (tbody.dataset.sig === tableSig) return;
  tbody.dataset.sig = tableSig;

  const scrollBox = tbody.closest('.table-scroll');
  const prevScroll = scrollBox ? scrollBox.scrollTop : 0;
  tbody.innerHTML = '';

  list.forEach((row) => {
    const tr = document.createElement('tr');
    if (!row.used) tr.className = 'is-empty';
    const nameStr = row.used ? (row.name || t('models.unnamed')) : t('models.empty');
    const sizeStr = row.used ? `${row.bytes} B` : '-';

    const tdSlot = document.createElement('td');
    tdSlot.className = 'col-slot';
    tdSlot.textContent = String(row.slot + 1);

    const tdName = document.createElement('td');
    const nameWrap = document.createElement('div');
    nameWrap.className = 'slot-name-wrap';
    const nameSpan = document.createElement('span');
    nameSpan.className = 'slot-name-text';
    nameSpan.title = nameStr;
    nameSpan.textContent = nameStr;
    nameWrap.appendChild(nameSpan);
    if (isNam) {
      if (st.ch[0]?.ampEnabled && st.ch[0].amp === row.slot) {
        const b = document.createElement('span');
        b.className = 'slot-badge';
        b.textContent = t('models.badgeA');
        nameWrap.appendChild(b);
      }
      if (st.ch[1]?.ampEnabled && st.ch[1].amp === row.slot) {
        const b = document.createElement('span');
        b.className = 'slot-badge';
        b.textContent = t('models.badgeB');
        nameWrap.appendChild(b);
      }
    } else if (st.cabEnabled && st.cabSlot === row.slot) {
      const b = document.createElement('span');
      b.className = 'slot-badge';
      b.textContent = t('models.badgeCab');
      nameWrap.appendChild(b);
    }
    tdName.appendChild(nameWrap);

    const tdSize = document.createElement('td');
    tdSize.className = 'col-size';
    tdSize.textContent = sizeStr;
    tr.append(tdSlot, tdName, tdSize);

    if (isNam) {
      const tdCol = document.createElement('td');
      tdCol.className = 'col-color';
      const dots = document.createElement('div');
      dots.className = 'color-dots';
      const curId = slotColorInfo(row.slot).id;
      SLOT_COLOR_PALETTE.forEach((c) => {
        const btn = document.createElement('button');
        btn.type = 'button';
        btn.className = `color-dot-btn${c.id === curId ? ' active' : ''}`;
        btn.style.background = c.hex;
        const cLabel = t(`color.${c.key}`);
        btn.title = cLabel;
        btn.setAttribute('aria-label', `Slot ${row.slot + 1} ${cLabel}`);
        btn.onclick = async () => {
          if (!app.state.namColor) app.state.namColor = [...DEFAULT_SLOT_COLORS];
          app.state.namColor[row.slot] = c.id;
          renderAll();
          await sendMidi(encodeSetNamColor(row.slot, c.id), `SET_NAM_COLOR S${row.slot + 1}=${c.name}`);
        };
        dots.appendChild(btn);
      });
      tdCol.appendChild(dots);
      tr.appendChild(tdCol);
    }

    const tdAct = document.createElement('td');
    tdAct.className = 'col-act';
    if (row.used) {
      const actWrap = document.createElement('div');
      actWrap.className = 'slot-actions';
      if (isNam) {
        [0, 1].forEach((ch) => {
          const btn = document.createElement('button');
          btn.type = 'button';
          btn.className = 'btn tiny ghost';
          btn.textContent = ch === 0 ? t('models.setChA') : t('models.setChB');
          btn.onclick = () => {
            app.state.ch[ch].amp = row.slot;
            app.state.ch[ch].ampEnabled = true;
            renderAll();
            sendMidi(encodeExactParam(ch * 6, row.slot), `CH${ch ? 'B' : 'A'} AMP_SLOT=${row.slot}`);
          };
          actWrap.appendChild(btn);
        });
      } else {
        const btnCab = document.createElement('button');
        btnCab.type = 'button';
        btnCab.className = 'btn tiny ghost';
        btnCab.textContent = t('models.setCab');
        btnCab.onclick = () => {
          app.state.cabSlot = row.slot;
          app.state.cabEnabled = true;
          renderAll();
          sendMidi(encodeExactParam(12, row.slot), `CAB_SLOT=${row.slot}`);
        };
        actWrap.appendChild(btnCab);

        const btnRef = document.createElement('button');
        btnRef.type = 'button';
        btnRef.className = 'btn tiny ghost';
        btnRef.textContent = t('models.useAsRef');
        btnRef.onclick = () => {
          switchModelSubtab('ir');
          loadIrFromDeviceSlot(row.slot, true);
        };
        actWrap.appendChild(btnRef);

        const btnDl = document.createElement('button');
        btnDl.type = 'button';
        btnDl.className = 'btn tiny ghost';
        btnDl.textContent = 'WAV';
        btnDl.onclick = () => downloadIrFromDeviceSlot(row.slot, row.name);
        actWrap.appendChild(btnDl);
      }
      tdAct.appendChild(actWrap);
    }
    tr.appendChild(tdAct);
    tbody.appendChild(tr);
  });
  if (scrollBox) scrollBox.scrollTop = prevScroll;
}

function renderGlobalTab() {
  const g = app.state.global;
  if ($('g_chColor0')) $('g_chColor0').value = String(app.state.chColor?.[0] ?? 0);
  if ($('g_chColor1')) $('g_chColor1').value = String(app.state.chColor?.[1] ?? 0);
  if ($('g_chColorDot0')) $('g_chColorDot0').style.background = resolveChannelColor(app.state, 0).hex;
  if ($('g_chColorDot1')) $('g_chColorDot1').style.background = resolveChannelColor(app.state, 1).hex;
  ['volume', 'inputGain', 'usbVolume', 'btVolume', 'midiChannel', 'blockFrames'].forEach((k) => {
    const el = $(`g_${k}`);
    if (el && !activeDrags.has(el)) el.value = String(g[k]);
  });
  $('vg_volume').textContent = `${g.volume}%`;
  $('vg_inputGain').textContent = `${g.inputGain > 0 ? '+' : ''}${g.inputGain} dB`;
  $('vg_usbVolume').textContent = `${g.usbVolume}%`;
  $('vg_btVolume').textContent = `${g.btVolume}%`;
  $('g_bypass').checked = !!g.bypass;
  $('g_loopback').checked = !!g.loopback;
  $('g_btEnable').checked = !!g.btEnable;
  if ($('g_midiThru')) $('g_midiThru').checked = !!app.state.midiThru;

  $('geqEnableChk').checked = !!app.state.globalEq.enabled;
  app.state.globalEq.bands.forEach((v, i) => {
    const el = $(`geq_b${i}`);
    if (el && !activeDrags.has(el)) el.value = v;
    $(`vgeq_b${i}`).textContent = `${v > 0 ? '+' : ''}${(v * 0.5).toFixed(1)} dB`;
  });
  const lvlEl = $('geq_lvl');
  if (lvlEl && !activeDrags.has(lvlEl)) lvlEl.value = app.state.globalEq.level;
  $('vgeq_lvl').textContent = `${app.state.globalEq.level > 0 ? '+' : ''}${(app.state.globalEq.level * 0.5).toFixed(1)} dB`;
}

// ---------------------------------------------------------------------------
// NAM / IR 変換 & ブラウザゲインマッチ
// ---------------------------------------------------------------------------
function getRefIrLabel() {
  const m = app.refIrMeta || { kind: 'rock' };
  if (m.kind === 'slot') return t('models.refSlotName', { slot: m.slot, name: m.name });
  if (m.kind === 'local') return t('models.refLocalName', { name: m.name });
  return t('models.refRockName');
}

function renderStagedNamInfo() {
  const box = $('namInfoBox');
  if (!box) return;
  if (app.stagedNam) {
    const res = app.stagedNam;
    box.classList.remove('hidden');
    box.innerHTML = t('models.namInfo', {
      format: res.meta.format,
      weights: res.meta.weights,
      size: res.bytes.length,
    });
  } else if (app.namError) {
    box.classList.remove('hidden');
    box.textContent = t('models.errorPrefix', { msg: app.namError });
  }
}

function handleNamFile(file) {
  if (!file) return;
  file.arrayBuffer().then((buf) => {
    const res = parseNamToNa2l(buf, file.name);
    app.stagedNam = res;
    app.namError = null;
    renderStagedNamInfo();
    $('namNameInput').value = (res.meta.name || file.name.replace(/\.(nam|na2l)$/i, '')).slice(0, 23);
    $('btnUploadNam').disabled = !app.bridge;
  }).catch((e) => {
    app.stagedNam = null;
    app.namError = e.message;
    renderStagedNamInfo();
    $('btnUploadNam').disabled = true;
  });
}

async function handleIrFile(file) {
  if (!file) return;
  app.stagedIrRawBuf = await file.arrayBuffer();
  $('irNameInput').value = file.name.replace(/\.[^.]+$/, '').slice(0, 23);
  await reprocessStagedIr();
}

async function reprocessStagedIr() {
  if (!app.stagedIrRawBuf) return;
  const trimSel = $('irTrimSelect').value;
  const autoTrim = trimSel !== 'off';
  const trimThresholdDb = autoTrim ? Number(trimSel) : -36;
  app.stagedIrProc = await decodeAndProcessIr(app.stagedIrRawBuf, { autoTrim, trimThresholdDb, tailFade: true });
  recalcIrGainMatch();
}

function recalcIrGainMatch() {
  if (!app.stagedIrProc) return;
  const ref = app.refIrSamples || DEFAULT_ROCK_REF;
  const mode = $('irMatchMode').value;
  const trimDb = Number($('irManualTrimDb').value);
  const preventClip = $('irPreventClip').checked;
  $('irTrimDbVal').textContent = `${trimDb > 0 ? '+' : ''}${trimDb.toFixed(1)} dB`;

  const res = computeIrGainMatch(app.stagedIrProc.samples, ref, { mode, trimDb, preventClip });
  app.stagedIrMatched = res;

  const st = $('irMatchStats');
  st.classList.remove('hidden');
  st.classList.toggle('warn', res.clipped);
  st.innerHTML = t('models.irStats', {
    origRate: app.stagedIrProc.origRate,
    trimmed: app.stagedIrProc.trimmedSamples,
    ref: getRefIrLabel(),
    mSign: res.matchDb >= 0 ? '+' : '',
    matchDb: res.matchDb.toFixed(2),
    aSign: res.appliedDb >= 0 ? '+' : '',
    appliedDb: res.appliedDb.toFixed(2),
    peak: res.afterPeak.toFixed(3),
    clipNote: res.clipped ? t('models.clipWarn') : '(OK)',
  });

  $('irCanvas')?.classList.remove('hidden');
  drawIrCanvas();
  $('btnDownloadIrWav').disabled = false;
  $('btnUploadIr').disabled = !app.bridge;
}

function drawIrCanvas() {
  const cv = $('irCanvas');
  const ctx = cv.getContext('2d');
  const W = cv.width, H = cv.height;
  ctx.clearRect(0, 0, W, H);
  if (!app.stagedIrMatched) return;

  // 左半分: 先頭 300 サンプル波形、右半分: FFT 周波数特性 (20Hz..20kHz)
  const midX = Math.floor(W * 0.45);
  ctx.strokeStyle = '#263144';
  ctx.beginPath(); ctx.moveTo(midX, 0); ctx.lineTo(midX, H); ctx.stroke();

  const drawWave = (smp, color, dashed = false) => {
    ctx.strokeStyle = color;
    ctx.setLineDash(dashed ? [4, 3] : []);
    ctx.beginPath();
    for (let x = 0; x < midX; x++) {
      const idx = Math.floor((x / midX) * 280);
      const y = H / 2 - clamp(smp[idx], -1.2, 1.2) * (H * 0.38);
      if (x === 0) ctx.moveTo(x, y); else ctx.lineTo(x, y);
    }
    ctx.stroke();
    ctx.setLineDash([]);
  };

  const drawSpec = (smp, color, dashed = false) => {
    const db = computeIrSpectrumDb(smp);
    const rw = W - midX - 8;
    ctx.strokeStyle = color;
    ctx.setLineDash(dashed ? [4, 3] : []);
    ctx.beginPath();
    for (let i = 0; i < rw; i++) {
      const f = 40 * Math.pow(16000 / 40, i / rw);
      const bin = clamp(Math.round((f * IR_SAMPLES) / TARGET_SR), 1, 511);
      const y = clamp(H * 0.25 - (db[bin] - 12) * 1.9, 6, H - 6);
      if (i === 0) ctx.moveTo(midX + 6 + i, y); else ctx.lineTo(midX + 6 + i, y);
    }
    ctx.stroke();
    ctx.setLineDash([]);
  };

  const accent = getComputedStyle(document.documentElement).getPropertyValue('--accent').trim() || '#ff4055';
  if (app.refIrSamples) {
    drawWave(app.refIrSamples, '#3f9cff', true);
    drawSpec(app.refIrSamples, '#3f9cff', true);
  }
  drawWave(app.stagedIrMatched.samples, accent);
  drawSpec(app.stagedIrMatched.samples, accent);
}

async function loadIrFromDeviceSlot(slot, switchToSlotMode = false) {
  if (!app.bridge) return;
  try {
    const raw = await app.bridge.readModel(ModelKind.IR, slot);
    app.refIrSamples = decodeBinToIr(raw);
    const name = app.irSlots[slot]?.name || `Slot ${slot + 1}`;
    app.refIrMeta = { kind: 'slot', slot: slot + 1, name };
    if (switchToSlotMode) {
      $('irRefSource').value = 'device_slot';
      $('irRefSlotSelect').value = String(slot);
      $('irRefDeviceRow').classList.remove('hidden');
      $('irRefLocalRow').classList.add('hidden');
    }
    recalcIrGainMatch();
  } catch (e) {
    showToast(t('models.refLoadFail', { msg: e.message }), 'warn');
  }
}

async function downloadIrFromDeviceSlot(slot, name) {
  if (!app.bridge) return;
  const raw = await app.bridge.readModel(ModelKind.IR, slot);
  const wav = encodeFloatWav(decodeBinToIr(raw), TARGET_SR);
  triggerDownload(wav, `${name || `IR_Slot${slot + 1}`}.wav`, 'audio/wav');
}

function triggerDownload(bytes, filename, mime) {
  const url = URL.createObjectURL(new Blob([bytes], { type: mime }));
  const a = document.createElement('a');
  a.href = url; a.download = filename; a.click();
  setTimeout(() => URL.revokeObjectURL(url), 3000);
}

// ---------------------------------------------------------------------------
// イベント結線
// ---------------------------------------------------------------------------
function wireEvents() {
  document.querySelectorAll('.tab').forEach((btn) => {
    btn.onclick = () => {
      document.querySelectorAll('.tab, .tab-panel').forEach((el) => el.classList.remove('active'));
      btn.classList.add('active');
      $(`tab-${btn.dataset.tab}`).classList.add('active');
    };
  });

  document.querySelectorAll('.subtab').forEach((btn) => {
    btn.onclick = () => switchModelSubtab(btn.dataset.subtab);
  });

  $('btnRefreshPorts').onclick = refreshUsbPorts;
  $('btnConnUsb').onclick = async () => {
    try {
      const tr = await openWebMidiTransport({
        inputId: $('midiInSelect').value,
        outputId: $('midiOutSelect').value,
        onMessage: handleIncomingMidi,
        onDisconnect: disconnectDevice,
      });
      await attachTransport(tr);
    } catch (e) { alert(e.message); }
  };
  $('btnConnBle').onclick = async () => {
    try {
      const tr = await openBleMidiTransport({ onMessage: handleIncomingMidi, onDisconnect: disconnectDevice });
      await attachTransport(tr);
    } catch (e) { alert(e.message); }
  };
  $('btnConnDemo').onclick = () => {
    attachTransport(openDemoTransport({ onMessage: handleIncomingMidi }));
  };
  $('btnDisconnect').onclick = disconnectDevice;

  $('btnQuickMute').onclick = () => sendMidi(encodeExactParam(14, app.state.muted ? 0 : 1), 'MUTE');
  $('btnQuickSave').onclick = () => sendMidi(encodeCC(CC.SAVE, 127, app.state.global.midiChannel), 'SAVE_STORE');

  $('presetSelect').onchange = () => {
    app.selectedPreset = clamp(Number($('presetSelect').value) || 0, 0, 15);
    const cur = app.presets[app.selectedPreset];
    $('presetNameInput').value = cur?.valid ? cur.name : '';
    renderPresetBar();
  };
  $('btnPresetLoad').onclick = () => sendMidi(encodeLoadPreset(app.selectedPreset), `LOAD_PRESET P${String(app.selectedPreset + 1).padStart(2, '0')}`);
  $('btnPresetSave').onclick = () => {
    const nm = $('presetNameInput').value.trim();
    sendMidi(encodeSavePresetNamed(app.selectedPreset, nm), `SAVE_PRESET P${String(app.selectedPreset + 1).padStart(2, '0')} (${nm || 'keep'})`);
  };
  $('btnPresetDelete').onclick = () => {
    const label = `P${String(app.selectedPreset + 1).padStart(2, '0')}`;
    if (!confirm(t('preset.confirmDelete', { label }))) return;
    sendMidi(encodeDeletePreset(app.selectedPreset), `DELETE_PRESET ${label}`);
  };
  $('btnPresetExport').onclick = () => {
    const cur = app.presets[app.selectedPreset];
    const name = $('presetNameInput').value.trim() || cur?.name || `PRESET ${String(app.selectedPreset + 1).padStart(2, '0')}`;
    const payload = {
      format: 'liteamp-preset-v2',
      name: name.slice(0, 12),
      activeCh: app.state.activeCh & 1,
      cabSlot: clamp(Math.round(app.state.cabSlot ?? 28), 0, 29),
      cabEnabled: !!app.state.cabEnabled,
      ch: app.state.ch.map((c) => ({
        amp: c.amp, ampEnabled: !!c.ampEnabled, gateTenths: c.gateTenths, inputTenths: c.inputTenths,
        outPermille: c.outPermille, colorPct: c.colorPct, delayPct: c.delayPct,
      })),
    };
    const bytes = new TextEncoder().encode(JSON.stringify(payload, null, 2));
    const num = String(app.selectedPreset + 1).padStart(2, '0');
    triggerDownload(bytes, `liteamp-preset-P${num}.json`, 'application/json');
  };
  $('btnPresetImport').onclick = () => $('presetImportFile').click();
  $('presetImportFile').onchange = async (e) => {
    const f = e.target.files[0];
    e.target.value = '';
    if (!f) return;
    try {
      const obj = JSON.parse(await f.text());
      if (!Array.isArray(obj.ch) || obj.ch.length < 2) throw new Error(t('preset.importErrNoCh'));
      const legacyAmpMap = [23, 24, 25, 26, 27, 28, 29];
      const isV2 = obj.format === 'liteamp-preset-v2';
      const sanitizeCh = (src, fallback) => {
        const rawAmp = Number(src?.amp ?? fallback.amp);
        const amp = isV2
          ? clamp(Math.round(rawAmp), 0, 29)
          : (rawAmp <= 6 ? legacyAmpMap[Math.max(0, Math.round(rawAmp))] : clamp(Math.round(rawAmp), 0, 29));
        return {
          amp,
          ampEnabled: src?.ampEnabled !== undefined ? !!src.ampEnabled : true,
          gateTenths: clamp(Math.round(Number(src?.gateTenths ?? fallback.gateTenths)), 0, 800),
          inputTenths: clamp(Math.round(Number(
            src?.inputTenths ?? (src?.inputHalf != null ? src.inputHalf * 5 : fallback.inputTenths)
          )), -240, 120),
          outPermille: clamp(Math.round(Number(
            src?.outPermille ?? (src?.outNorm != null ? src.outNorm * 10 : fallback.outPermille)
          )), 0, 1000),
          colorPct: clamp(Math.round(Number(src?.colorPct ?? fallback.colorPct)), -100, 100),
          delayPct: clamp(Math.round(Number(src?.delayPct ?? fallback.delayPct)), 0, 100),
        };
      };
      const ch0 = sanitizeCh(obj.ch[0], app.state.ch[0]);
      const ch1 = sanitizeCh(obj.ch[1], app.state.ch[1]);
      const cabSlot = isV2
        ? clamp(Math.round(Number(obj.cabSlot ?? app.state.cabSlot)), 0, 29)
        : (Number(obj.cab ?? 1) < 3 ? 27 + Math.round(Number(obj.cab ?? 1)) : app.state.cabSlot);
      const cabEnabled = isV2
        ? (obj.cabEnabled !== undefined ? !!obj.cabEnabled : true)
        : Number(obj.cab ?? 1) < 3;
      const activeCh = (Number(obj.activeCh ?? app.state.activeCh) ? 1 : 0);
      const cleanName = String(obj.name ?? f.name.replace(/\.json$/i, '')).replace(/[^\x20-\x7e]/g, '').trim().slice(0, 12)
        || `PRESET ${String(app.selectedPreset + 1).padStart(2, '0')}`;

      app.state.ch = [ch0, ch1];
      app.state.cabSlot = cabSlot;
      app.state.cabEnabled = cabEnabled;
      app.state.activeCh = activeCh;
      $('presetNameInput').value = cleanName;
      renderAll();

      const keys = ['amp', 'gateTenths', 'inputTenths', 'outPermille', 'colorPct', 'delayPct'];
      for (let i = 0; i < keys.length; i++) await sendMidi(encodeExactParam(i, ch0[keys[i]]));
      await sendMidi(encodeExactParam(37, ch0.ampEnabled ? 1 : 0));
      for (let i = 0; i < keys.length; i++) await sendMidi(encodeExactParam(6 + i, ch1[keys[i]]));
      await sendMidi(encodeExactParam(38, ch1.ampEnabled ? 1 : 0));
      await sendMidi(encodeExactParam(12, cabSlot));
      await sendMidi(encodeExactParam(39, cabEnabled ? 1 : 0));
      await sendMidi(encodeExactParam(13, activeCh));
      await sendMidi(encodeSavePresetNamed(app.selectedPreset, cleanName), `IMPORT_PRESET P${String(app.selectedPreset + 1).padStart(2, '0')}`);
    } catch (err) {
      alert(t('preset.importFail', { msg: err.message }));
    }
  };

  $('btnSelectChA').onclick = () => sendMidi(encodeExactParam(13, 0), 'CH A');
  $('btnSelectChB').onclick = () => sendMidi(encodeExactParam(13, 1), 'CH B');
  document.querySelectorAll('[data-activate-ch]').forEach((b) => {
    b.onclick = () => sendMidi(encodeExactParam(13, Number(b.dataset.activateCh)), 'CH SWITCH');
  });
  $('btnCopyAtoB').onclick = () => sendMidi(encodeCC(CC.COPY_TONE, 0), 'COPY A->B');
  $('btnCopyBtoA').onclick = () => sendMidi(encodeCC(CC.COPY_TONE, 127), 'COPY B->A');

  const stepSlot = (list, curSlot, dir) => {
    const avail = getAvailableSlots(list);
    const pool = avail.length ? avail : list;
    if (!pool.length) return curSlot;
    const idx = pool.findIndex((r) => r.slot === curSlot);
    const nextIdx = idx < 0
      ? (dir >= 0 ? 0 : pool.length - 1)
      : (idx + dir + pool.length) % pool.length;
    return pool[nextIdx].slot;
  };
  $('btnCabPrev').onclick = () => {
    const slot = stepSlot(app.irSlots, app.state.cabSlot, -1);
    app.state.cabSlot = slot;
    app.state.cabEnabled = true;
    renderAll();
    sendMidi(encodeExactParam(12, slot), `CAB_SLOT=${slot}`);
  };
  $('btnCabNext').onclick = () => {
    const slot = stepSlot(app.irSlots, app.state.cabSlot, +1);
    app.state.cabSlot = slot;
    app.state.cabEnabled = true;
    renderAll();
    sendMidi(encodeExactParam(12, slot), `CAB_SLOT=${slot}`);
  };
  [0, 1].forEach((ch) => {
    $(`btnAmpPrev${ch}`).onclick = () => {
      const slot = stepSlot(app.namSlots, app.state.ch[ch].amp, -1);
      app.state.ch[ch].amp = slot;
      app.state.ch[ch].ampEnabled = true;
      renderAll();
      sendMidi(encodeExactParam(ch * 6, slot), `CH${ch ? 'B' : 'A'} AMP_SLOT=${slot}`);
    };
    $(`btnAmpNext${ch}`).onclick = () => {
      const slot = stepSlot(app.namSlots, app.state.ch[ch].amp, +1);
      app.state.ch[ch].amp = slot;
      app.state.ch[ch].ampEnabled = true;
      renderAll();
      sendMidi(encodeExactParam(ch * 6, slot), `CH${ch ? 'B' : 'A'} AMP_SLOT=${slot}`);
    };
  });

  $('eqEnableChk').onchange = () => sendMidi(encodeExactParam(16, $('eqEnableChk').checked ? 1 : 0), 'EQ ENABLE');
  $('btnEqReset').onclick = async () => {
    for (let i = 0; i < EQ_FIELDS.length; i++) {
      app.state.eq[i] = EQ_FIELDS[i].def;
      await sendMidi(encodeExactParam(EQ_FIELDS[i].exactId, EQ_FIELDS[i].def));
    }
    renderEqTab();
  };

  $('btnShowNamSlots').onclick = () => { app.slotTab = 'nam'; renderModelsTab(); };
  $('btnShowIrSlots').onclick = () => { app.slotTab = 'ir'; renderModelsTab(); };
  $('btnReloadSlots').onclick = reloadModelSlots;
  $('btnResetNamColors').onclick = async () => {
    app.state.namColor = [...DEFAULT_SLOT_COLORS];
    renderAll();
    await sendMidi(encodeSetNamColor(0x7f), 'RESET_NAM_COLORS');
  };

  $('bundledNamSelect').onchange = () => {
    const item = app.bundledManifest?.nam?.find((m) => m.id === $('bundledNamSelect').value);
    if (item && item.defaultSlot != null) $('bundledNamSlot').value = String(item.defaultSlot);
  };
  $('bundledIrSelect').onchange = () => {
    const item = app.bundledManifest?.ir?.find((m) => m.id === $('bundledIrSelect').value);
    if (item && item.defaultSlot != null) $('bundledIrSlot').value = String(item.defaultSlot);
  };
  $('bundledPlacementMode').onchange = () => {
    const isRange = $('bundledPlacementMode').value === 'range';
    $('bundledNamStart').disabled = !isRange;
    $('bundledIrStart').disabled = !isRange;
  };
  $('bundledPlacementMode').dispatchEvent(new Event('change'));

  const runBundledUploads = async (jobs) => {
    if (!app.bridge || app.bundledBusy || !jobs.length) return;
    const overwrites = jobs.filter((j) => {
      const list = j.kind === ModelKind.NAM ? app.namSlots : app.irSlots;
      return list[j.slot]?.used;
    });
    if (overwrites.length) {
      const desc = overwrites
        .map((j) => {
          const bank = j.kind === ModelKind.NAM ? 'NAM' : 'IR';
          const list = j.kind === ModelKind.NAM ? app.namSlots : app.irSlots;
          return `${bank} Slot ${j.slot + 1} (${list[j.slot].name || t('models.unnamed')}) ← ${j.item.name}`;
        })
        .join('\n');
      if (!confirm(t('models.bundledConfirmOverwrite', { list: desc }))) return;
    }

    app.bundledBusy = true;
    const prog = $('bundledProgress');
    const stBox = $('bundledStatus');
    prog.classList.remove('hidden');
    stBox.classList.remove('hidden');
    stBox.classList.remove('warn');
    try {
      for (let i = 0; i < jobs.length; i++) {
        const j = jobs[i];
        stBox.textContent = t('models.bundledInstalling', {
          done: i + 1, total: jobs.length, name: j.item.name, slot: j.slot + 1,
        });
        const resp = await fetch(j.item.file);
        if (!resp.ok) throw new Error(`HTTP ${resp.status} (${j.item.file})`);
        const bytes = new Uint8Array(await resp.arrayBuffer());
        await app.bridge.uploadModel(j.kind, j.slot, j.item.name, bytes, (p) => {
          prog.value = (i + p) / jobs.length;
        });
      }
      await sendMidi(encodeRescanModels(), 'RESCAN_MODELS');
      await reloadModelSlots();
      stBox.textContent = t('models.bundledDone', { count: jobs.length });
      prog.value = 1;
    } catch (e) {
      stBox.classList.add('warn');
      stBox.textContent = t('models.bundledFail', { msg: e.message });
    } finally {
      app.bundledBusy = false;
      setTimeout(() => prog.classList.add('hidden'), 800);
    }
  };

  $('btnInstallOneNam').onclick = () => {
    const item = app.bundledManifest?.nam?.find((m) => m.id === $('bundledNamSelect').value);
    if (!item) return;
    runBundledUploads([{ kind: ModelKind.NAM, slot: Number($('bundledNamSlot').value), item }]);
  };
  $('btnInstallOneIr').onclick = () => {
    const item = app.bundledManifest?.ir?.find((m) => m.id === $('bundledIrSelect').value);
    if (!item) return;
    runBundledUploads([{ kind: ModelKind.IR, slot: Number($('bundledIrSlot').value), item }]);
  };

  const planBatchJobs = (doNam, doIr) => {
    const m = app.bundledManifest;
    if (!m) return null;
    const mode = $('bundledPlacementMode').value;
    const jobs = [];
    const pickSlots = (items, kind, slotList, startSlot) => {
      if (!items?.length) return true;
      if (mode === 'empty') {
        const empty = slotList.filter((s) => !s.used).map((s) => s.slot);
        if (empty.length < items.length) {
          alert(t('models.bundledNotEnoughEmpty', { need: items.length, avail: empty.length }));
          return false;
        }
        items.forEach((item, i) => jobs.push({ kind, slot: empty[i], item }));
      } else {
        items.forEach((item, i) => jobs.push({ kind, slot: startSlot + i, item }));
      }
      return true;
    };
    if (doNam && !pickSlots(m.nam, ModelKind.NAM, app.namSlots, Number($('bundledNamStart').value))) return null;
    if (doIr && !pickSlots(m.ir, ModelKind.IR, app.irSlots, Number($('bundledIrStart').value))) return null;
    return jobs;
  };

  $('btnInstallAllNams').onclick = () => {
    const jobs = planBatchJobs(true, false);
    if (jobs) runBundledUploads(jobs);
  };
  $('btnInstallAllIrs').onclick = () => {
    const jobs = planBatchJobs(false, true);
    if (jobs) runBundledUploads(jobs);
  };
  $('btnInstallAllPack').onclick = () => {
    const jobs = planBatchJobs(true, true);
    if (jobs) runBundledUploads(jobs);
  };

  // ドロップ＆ファイル選択 (NAM / IR)
  const setupDrop = (zoneId, inputId, cb) => {
    const z = $(zoneId);
    z.ondragover = (e) => { e.preventDefault(); z.classList.add('dragover'); };
    z.ondragleave = () => z.classList.remove('dragover');
    z.ondrop = (e) => { e.preventDefault(); z.classList.remove('dragover'); cb(e.dataTransfer.files[0]); };
    $(inputId).onchange = (e) => cb(e.target.files[0]);
  };
  setupDrop('namDrop', 'namFileInput', handleNamFile);
  setupDrop('irDrop', 'irFileInput', handleIrFile);

  $('btnUploadNam').onclick = async () => {
    if (!app.bridge || !app.stagedNam) return;
    const slot = Number($('namTargetSlot').value);
    const name = $('namNameInput').value.trim() || 'CustomNAM';
    const prog = $('namProgress');
    prog.classList.remove('hidden'); prog.value = 0;
    try {
      await app.bridge.uploadModel(ModelKind.NAM, slot, name, app.stagedNam.bytes, (p) => { prog.value = p; });
      if ($('namSelectAfter')?.checked) {
        const ch = app.state.activeCh & 1;
        app.state.ch[ch].amp = slot;
        app.state.ch[ch].ampEnabled = true;
        await sendMidi(encodeExactParam(ch * 6, slot), `SELECT CH${ch ? 'B' : 'A'} AMP_SLOT=${slot}`);
      }
      await sendMidi(encodeRescanModels(), 'RESCAN_MODELS');
      await reloadModelSlots();
      showToast(t('models.namUploadOk', { slot: slot + 1, name }), 'ok');
    } catch (e) {
      showToast(t('models.namUploadFail', { msg: e.message }), 'warn');
    } finally {
      prog.classList.add('hidden');
    }
  };

  $('irTrimSelect').onchange = reprocessStagedIr;
  $('irMatchMode').onchange = recalcIrGainMatch;
  $('irManualTrimDb').oninput = recalcIrGainMatch;
  $('irPreventClip').onchange = recalcIrGainMatch;
  $('irRefSource').onchange = () => {
    const v = $('irRefSource').value;
    $('irRefDeviceRow').classList.toggle('hidden', v !== 'device_slot');
    $('irRefLocalRow').classList.toggle('hidden', v !== 'local_wav');
    if (v === 'preset_rock') {
      app.refIrSamples = null;
      app.refIrMeta = { kind: 'rock' };
      recalcIrGainMatch();
    }
  };
  $('btnLoadRefFromDevice').onclick = () => loadIrFromDeviceSlot(Number($('irRefSlotSelect').value), false);
  $('irRefFileInput').onchange = async (e) => {
    const f = e.target.files[0];
    if (!f) return;
    const res = await decodeAndProcessIr(await f.arrayBuffer(), { autoTrim: true });
    app.refIrSamples = res.samples;
    app.refIrMeta = { kind: 'local', name: f.name };
    recalcIrGainMatch();
  };

  $('btnDownloadIrWav').onclick = () => {
    if (!app.stagedIrMatched) return;
    const name = $('irNameInput').value.trim() || 'MatchedIR';
    triggerDownload(encodeFloatWav(app.stagedIrMatched.samples, TARGET_SR), `${name}_matched.wav`, 'audio/wav');
  };

  $('btnUploadIr').onclick = async () => {
    if (!app.bridge || !app.stagedIrMatched) return;
    const slot = Number($('irTargetSlot').value);
    const name = $('irNameInput').value.trim() || 'CustomIR';
    const prog = $('irProgress');
    prog.classList.remove('hidden'); prog.value = 0;
    try {
      const bin = encodeIrToBin(app.stagedIrMatched.samples);
      await app.bridge.uploadModel(ModelKind.IR, slot, name, bin, (p) => { prog.value = p; });
      if ($('irSelectAfter')?.checked) {
        app.state.cabSlot = slot;
        app.state.cabEnabled = true;
        await sendMidi(encodeExactParam(12, slot), `SELECT CAB_SLOT=${slot}`);
      }
      await sendMidi(encodeRescanModels(), 'RESCAN_MODELS');
      await reloadModelSlots();
      showToast(t('models.irUploadOk', { slot: slot + 1, name }), 'ok');
    } catch (e) {
      showToast(t('models.irUploadFail', { msg: e.message }), 'warn');
    } finally {
      prog.classList.add('hidden');
    }
  };

  $('geqEnableChk').onchange = () => {
    app.state.globalEq.enabled = $('geqEnableChk').checked;
    sendMidi(encodeSetGlobalEq(app.state.globalEq.enabled, app.state.globalEq.bands, app.state.globalEq.level, 0), 'GLOBAL_EQ enable');
  };
  $('btnGeqSave').onclick = () => {
    sendMidi(encodeSetGlobalEq(app.state.globalEq.enabled, app.state.globalEq.bands, app.state.globalEq.level, 1), 'GLOBAL_EQ persist');
  };
  $('btnClearLog').onclick = () => {
    app.logLines = [];
    $('midiLog').textContent = '';
    $('logCount').textContent = '(0)';
  };
  $('btnLangJa').onclick = () => applyLanguage('ja');
  $('btnLangEn').onclick = () => applyLanguage('en');
}

function applyLanguage(lang = getLang()) {
  const cur = setLang(lang);
  $('btnLangJa')?.classList.toggle('active', cur === 'ja');
  $('btnLangEn')?.classList.toggle('active', cur === 'en');
  applyStaticI18n();
  buildGlobalTab();
  renderAll();
  updateConnStatus();
  if (app.stagedNam || app.namError) renderStagedNamInfo();
  if (app.stagedIrProc) recalcIrGainMatch();
  if (!app.transport) refreshUsbPorts();
}

// 初期化
async function loadBundledManifest() {
  try {
    const resp = await fetch('assets/models/manifest.json');
    if (!resp.ok) return;
    const m = await resp.json();
    app.bundledManifest = m;
    const namSel = $('bundledNamSelect');
    const irSel = $('bundledIrSelect');
    if (namSel && Array.isArray(m.nam)) {
      namSel.innerHTML = '';
      m.nam.forEach((it) => namSel.add(new Option(`${it.name} (Default S${it.defaultSlot + 1})`, it.id)));
      if (m.nam[0]?.defaultSlot != null) $('bundledNamSlot').value = String(m.nam[0].defaultSlot);
    }
    if (irSel && Array.isArray(m.ir)) {
      irSel.innerHTML = '';
      m.ir.forEach((it) => irSel.add(new Option(`${it.name} (Default S${it.defaultSlot + 1})`, it.id)));
      if (m.ir[0]?.defaultSlot != null) $('bundledIrSlot').value = String(m.ir[0].defaultSlot);
    }
  } catch {}
}

buildStaticControls();
wireEvents();
applyLanguage(getLang());
refreshUsbPorts();
loadBundledManifest();
if (new URLSearchParams(location.search).get('demo') === '1') {
  attachTransport(openDemoTransport({ onMessage: handleIncomingMidi }));
}
