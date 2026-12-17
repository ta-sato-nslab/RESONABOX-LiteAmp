// LiteAmp Utility UI ロジック (USB MIDI / Chrome BLE-MIDI / Demo 対応)
import {
  DEFAULT_AMP_PALETTE, DEFAULT_CAB_NAMES, EQ_FIELDS, CC,
  outputNormToDb, dbToOutputNorm, encodeExactParam, encodeGetState, encodeSetSlotMap,
  encodeSetGlobalEq, encodeRescanModels, encodeGetPresets, encodeSavePresetNamed,
  encodeLoadPreset, encodeDeletePreset, encodeCC, decodeLiteAmpSysEx,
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

// 標準 Rock 参考値 (48kHz 1024サンプル実測値)
const DEFAULT_ROCK_REF = { energy: 4.72243 };

const app = {
  transport: null,
  bridge: null,
  deviceInfo: null,
  state: {
    activeCh: 0, muted: false, configBypass: false, eqEnabled: false,
    cab: 1, blockFrames: 64, inLevel: 0, outLevel: 0, cpuPct: 0,
    matchPhase: 0, matchTargetCh: 1, activePreset: 0,
    ch: [
      { amp: 5, gateTenths: 0, inputHalf: -16, outNorm: 83, colorPct: 0, delayPct: 15 },
      { amp: 5, gateTenths: 220, inputHalf: 12, outNorm: 80, colorPct: 25, delayPct: 35 },
    ],
    eq: [120, 0, 4000, 0, 350, 0, 10, 1800, 0, 10],
    ampSlots: [23, 24, 25, 26, 27, 28, 29],
    cabSlots: [27, 28, 29],
    global: { volume: 100, bypass: false, inputGain: 0, loopback: false, usbVolume: 100, btEnable: true, btVolume: 100, midiChannel: 0, blockFrames: 64 },
    globalEq: { enabled: false, bands: [0, 0, 0, 0, 0], level: 0 },
  },
  slotTab: 'nam',
  selectedPreset: 0,
  presets: new Array(16).fill(null).map((_, i) => ({
    index: i, valid: i === 0, activeCh: 0, cab: 1, ch0Amp: 5, ch1Amp: 5,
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
  lastMatchRender: null,
  logLines: [],
  sendTimers: new Map(),
  matchCtx: null,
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
    const prevPhase = app.state.matchPhase ?? 0;
    app.state = msg;
    addLog('RX', bytes, 'STATE_SNAPSHOT');
    onMatchPhaseUpdate(prevPhase, msg);
    renderAll();
    return;
  }
  if (msg?.type === 'presets') {
    app.presets = msg.slots;
    app.state.activePreset = msg.activePreset;
    addLog('RX', bytes, 'PRESET_LIST');
    renderPresetBar();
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
  stopMatchAudioCapture();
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
  { key: 'gateTenths', idx: 1, label: 'GATE', min: 0, max: 800, step: 10, def: 0,
    fmt: (v) => (v <= 0 ? 'OFF' : `${((-800 + v) / 10).toFixed(0)} dB`) },
  { key: 'inputHalf',  idx: 2, label: 'INPUT GAIN', min: -48, max: 24, step: 1, def: 0,
    fmt: (v) => `${v > 0 ? '+' : ''}${(v * 0.5).toFixed(1)} dB` },
  { key: 'outNorm',    idx: 3, label: 'OUTPUT', min: 0, max: 100, step: 1, def: 80,
    fmt: (v) => (v === 0 ? '-INF' : `${outputNormToDb(v) >= 0 ? '+' : ''}${outputNormToDb(v).toFixed(1)} dB`) },
  { key: 'colorPct',   idx: 4, label: 'COLOR', min: -100, max: 100, step: 2, def: 0,
    fmt: (v) => (v === 0 ? 'OFF' : `${v > 0 ? '+' : ''}${v}%`) },
  { key: 'delayPct',   idx: 5, label: 'DELAY', min: 0, max: 100, step: 1, def: 0,
    fmt: (v) => (v === 0 ? 'OFF' : `${v}%`) },
];

function ampSlotLabel(frameIdx) {
  const s = app.state.ampSlots[frameIdx];
  const slotObj = app.namSlots[s];
  return slotObj?.used && slotObj.name ? slotObj.name : DEFAULT_AMP_PALETTE[frameIdx].defaultName;
}

function cabSlotLabel(cabIdx) {
  if (cabIdx >= 3) return 'OFF';
  const s = app.state.cabSlots[cabIdx];
  const slotObj = app.irSlots[s];
  return slotObj?.used && slotObj.name ? slotObj.name : DEFAULT_CAB_NAMES[cabIdx];
}

function buildStaticControls() {
  // CH A / CH B のノブ生成
  [0, 1].forEach((ch) => {
    const wrap = $(`knobs${ch}`);
    wrap.innerHTML = '';
    CH_KNOB_SPECS.forEach((sp) => {
      const row = document.createElement('div');
      row.className = 'knob-row';
      row.innerHTML = `<label>${sp.label}</label><input type="range" id="ch${ch}_${sp.key}" min="${sp.min}" max="${sp.max}" step="${sp.step}"><span class="knob-val" id="val_ch${ch}_${sp.key}"></span>`;
      const inp = row.querySelector('input');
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
  ['namTargetSlot', 'irTargetSlot', 'irRefSlotSelect'].forEach((id) => {
    const sel = $(id);
    sel.innerHTML = '';
    for (let i = 0; i < 30; i++) sel.add(new Option(`Slot ${i + 1}`, String(i)));
  });
  $('namTargetSlot').value = '28';
  $('irTargetSlot').value = '28';
  $('irRefSlotSelect').value = '27';

  buildGlobalTab();
}

function buildGlobalTab() {
  const gs = $('globalSettingsList');
  gs.innerHTML = '';
  const specs = [
    { key: 'volume', exactId: 27, type: 'range', min: 0, max: 100, label: 'Master Volume', fmt: (v) => `${v}%` },
    { key: 'bypass', exactId: 28, type: 'bool', label: 'Global Bypass (Dry)' },
    { key: 'inputGain', exactId: 29, type: 'range', min: -20, max: 20, label: 'Input Gain', fmt: (v) => `${v > 0 ? '+' : ''}${v} dB` },
    { key: 'loopback', exactId: 30, type: 'bool', label: 'USB Loopback' },
    { key: 'usbVolume', exactId: 31, type: 'range', min: 0, max: 100, label: 'USB Audio Volume', fmt: (v) => `${v}%` },
    { key: 'btEnable', exactId: 32, type: 'bool', label: t('global.btEnable') },
    { key: 'btVolume', exactId: 33, type: 'range', min: 0, max: 100, label: 'Bluetooth Volume', fmt: (v) => `${v}%` },
    { key: 'midiChannel', exactId: 34, type: 'select', label: t('global.midiChannel'),
      opts: [{ v: 0, t: t('global.omni') }, ...Array.from({ length: 16 }, (_, i) => ({ v: i + 1, t: `CH ${i + 1}` }))] },
    { key: 'blockFrames', exactId: 35, type: 'select', label: t('global.blockFrames'),
      opts: [{ v: 64, t: '64 (~3.8 ms)' }, { v: 128, t: '128 (~6.5 ms)' }, { v: 256, t: '256 (~11.8 ms)' }] },
  ];
  specs.forEach((sp) => {
    const row = document.createElement('div');
    row.className = 'knob-row';
    if (sp.type === 'range') {
      row.innerHTML = `<label>${sp.label}</label><input type="range" id="g_${sp.key}" min="${sp.min}" max="${sp.max}" step="1"><span class="knob-val" id="vg_${sp.key}"></span>`;
      const inp = row.querySelector('input');
      inp.addEventListener('input', () => {
        const val = Number(inp.value);
        app.state.global[sp.key] = val;
        $(`vg_${sp.key}`).textContent = sp.fmt(val);
        sendThrottled(`g_${sp.key}`, encodeExactParam(sp.exactId, val), `GLOBAL ${sp.key}=${val}`);
      });
    } else if (sp.type === 'bool') {
      row.innerHTML = `<label>${sp.label}</label><label class="toggle"><input type="checkbox" id="g_${sp.key}"><span>ON / OFF</span></label><span></span>`;
      const chk = row.querySelector('input');
      chk.addEventListener('change', () => {
        app.state.global[sp.key] = chk.checked;
        sendMidi(encodeExactParam(sp.exactId, chk.checked ? 1 : 0), `GLOBAL ${sp.key}=${chk.checked}`);
      });
    } else {
      row.innerHTML = `<label>${sp.label}</label><select class="sel" id="g_${sp.key}"></select><span></span>`;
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
  lvlInp.addEventListener('input', () => {
    app.state.globalEq.level = Number(lvlInp.value);
    $('vgeq_lvl').textContent = `${Number(lvlInp.value) > 0 ? '+' : ''}${(Number(lvlInp.value) * 0.5).toFixed(1)} dB`;
    sendThrottled('geq', encodeSetGlobalEq(app.state.globalEq.enabled, app.state.globalEq.bands, app.state.globalEq.level, 0), 'GLOBAL_EQ level');
  });
  geqWrap.appendChild(lvlRow);
}

function renderAll() {
  const st = app.state;
  const activeAmp = st.ch[st.activeCh & 1]?.amp ?? 5;
  const pal = DEFAULT_AMP_PALETTE[activeAmp] || DEFAULT_AMP_PALETTE[5];
  document.documentElement.style.setProperty('--accent', pal.color);
  document.documentElement.style.setProperty('--accent-dim', `${pal.color}2e`);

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

function setMatchStatus(text, isWarn = false) {
  const box = $('matchStatusBox');
  if (!box) return;
  box.classList.remove('hidden');
  box.classList.toggle('warn', !!isWarn);
  box.textContent = text;
}

function setMatchStatusFn(renderFn, isWarn = false) {
  app.lastMatchRender = () => setMatchStatus(renderFn(), isWarn);
  app.lastMatchRender();
}

async function refreshAudioInputs() {
  const sel = $('audioInSelect');
  if (!sel || !navigator.mediaDevices?.enumerateDevices) return;
  try {
    const devs = await navigator.mediaDevices.enumerateDevices();
    const ins = devs.filter((d) => d.kind === 'audioinput');
    sel.innerHTML = '';
    if (!ins.length) {
      sel.add(new Option(t('match.noAudioIn'), ''));
      return;
    }
    ins.forEach((d, idx) => sel.add(new Option(d.label || t('match.audioInDefault', { idx: idx + 1 }), d.deviceId)));
    const hit = ins.find((d) => /resona\s*box/i.test(d.label));
    if (hit) sel.value = hit.deviceId;
  } catch {
    sel.innerHTML = `<option value="">${t('match.audioInFail')}</option>`;
  }
}

function stopMatchAudioCapture() {
  const mc = app.matchCtx;
  if (!mc) return;
  if (mc.timer) clearInterval(mc.timer);
  mc.stream?.getTracks().forEach((t) => t.stop());
  mc.audioCtx?.close().catch(() => {});
  app.matchCtx = null;
}

async function runGainMatch(targetCh) {
  if (!app.transport) {
    alert(t('match.connectFirst'));
    return;
  }
  stopMatchAudioCapture();
  const useUsb = $('matchUseUsbAudio').checked && app.transport.kind !== 'demo';
  const mc = {
    targetCh,
    useUsb: false,
    energy: [0, 0],
    samples: [0, 0],
    audioCtx: null,
    stream: null,
    analyser: null,
    buf: null,
    timer: null,
  };

  if (useUsb && navigator.mediaDevices?.getUserMedia) {
    try {
      const devId = $('audioInSelect').value;
      const stream = await navigator.mediaDevices.getUserMedia({
        audio: {
          ...(devId ? { deviceId: { exact: devId } } : {}),
          echoCancellation: false,
          noiseSuppression: false,
          autoGainControl: false,
        },
      });
      await refreshAudioInputs();
      const audioCtx = new (window.AudioContext || window.webkitAudioContext)();
      const src = audioCtx.createMediaStreamSource(stream);
      const analyser = audioCtx.createAnalyser();
      analyser.fftSize = 2048;
      src.connect(analyser);
      const buf = new Float32Array(analyser.fftSize);
      mc.useUsb = true;
      mc.audioCtx = audioCtx;
      mc.stream = stream;
      mc.analyser = analyser;
      mc.buf = buf;
      mc.timer = setInterval(() => {
        const phase = app.state.matchPhase;
        if (phase !== 2 && phase !== 4) return;
        const ch = phase === 2 ? 0 : 1;
        analyser.getFloatTimeDomainData(buf);
        let sum = 0;
        for (let i = 0; i < buf.length; i++) sum += buf[i] * buf[i];
        mc.energy[ch] += sum;
        mc.samples[ch] += buf.length;
      }, 45);
    } catch (e) {
      addLog('WARN', [], `USB Audio fallback: ${e.message}`);
    }
  }

  app.matchCtx = mc;
  const dirKey = targetCh === 1 ? 'match.dirLabelB' : 'match.dirLabelA';
  setMatchStatusFn(() => t('match.started', { label: t(dirKey) }), false);
  await sendMidi(encodeCC(CC.GAIN_MATCH, targetCh === 1 ? 64 : 127, app.state.global.midiChannel), `MATCH START (${t(dirKey)})`);
}

async function onMatchPhaseUpdate(prevPhase, snap) {
  const ph = snap.matchPhase ?? 0;
  const target = snap.matchTargetCh ?? 1;
  const targetLabel = target === 1 ? 'CH B' : 'CH A';
  const refLabel = target === 1 ? 'CH A' : 'CH B';

  if (ph >= 1 && ph <= 4) {
    $('gainMatchPanel')?.classList.remove('hidden');
    setMatchStatusFn(() => t('match.statusRunning', { target: targetLabel, ref: refLabel, phase: t(`match.phase.${ph}`) }), false);
    return;
  }

  if (ph === 5 && prevPhase !== 5) {
    const mc = app.matchCtx;
    if (mc && mc.useUsb && mc.samples[0] > 0 && mc.samples[1] > 0) {
      const meanA = mc.energy[0] / mc.samples[0];
      const meanB = mc.energy[1] / mc.samples[1];
      stopMatchAudioCapture();
      if (meanA > 1e-8 && meanB > 1e-8) {
        const diffDb = 10 * Math.log10(meanA / meanB);
        const rawAdjDb = target === 1 ? diffDb : -diffDb;
        const adjDb = clamp(rawAdjDb, -18.0, 18.0);
        const curNorm = snap.ch[target].outNorm;
        const curDb = outputNormToDb(curNorm);
        const nextNorm = dbToOutputNorm(curDb + adjDb);
        const nextDb = outputNormToDb(nextNorm);

        await sendMidi(encodeCC(CC.GAIN_MATCH, 1, app.state.global.midiChannel), 'MATCH CLEAR (applied to OUTPUT)');
        await sendMidi(encodeExactParam(target * 6 + 3, nextNorm), `OUTPUT ${targetLabel} -> ${nextDb.toFixed(1)}dB (norm=${nextNorm})`);
        snap.ch[target].outNorm = nextNorm;
        const p = {
          target: targetLabel,
          curDb: curDb.toFixed(1),
          nextDb: nextDb.toFixed(1),
          sign: adjDb >= 0 ? '+' : '',
          adjDb: adjDb.toFixed(2),
        };
        setMatchStatusFn(() => t('match.doneUsb', p), false);
        return;
      }
      setMatchStatusFn(() => t('match.doneUsbSilent', { target: targetLabel, ref: refLabel }), true);
      return;
    }
    stopMatchAudioCapture();
    setMatchStatusFn(() => t('match.doneBoxOnly', { target: targetLabel, ref: refLabel }), false);
  } else if (ph === 6 && prevPhase !== 6) {
    stopMatchAudioCapture();
    setMatchStatusFn(() => t('match.failed'), true);
  }
}

function renderPresetBar() {
  const sel = $('presetSelect');
  const inp = $('presetNameInput');
  if (!sel || !inp) return;

  const active = app.state.activePreset ?? 0;
  sel.innerHTML = '';
  app.presets.forEach((p, idx) => {
    const num = `P${String(idx + 1).padStart(2, '0')}`;
    const mark = p.valid && idx === active ? '★ ' : '';
    const text = p.valid ? `${mark}${num} ${p.name}` : `${num} (EMPTY)`;
    sel.add(new Option(text, String(idx)));
  });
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
  const isMatching = st.matchPhase >= 1 && st.matchPhase <= 4;
  $('btnMatchBtoA').disabled = isMatching;
  $('btnMatchAtoB').disabled = isMatching;
  $('btnMatchCancel').classList.toggle('hidden', !isMatching);
  $('btnMatchClear').disabled = isMatching;
  $('btnSelectChA').classList.toggle('active', st.activeCh === 0);
  $('btnSelectChB').classList.toggle('active', st.activeCh === 1);
  $('panelCh0').classList.toggle('active-ch', st.activeCh === 0);
  $('panelCh1').classList.toggle('active-ch', st.activeCh === 1);

  const cabWrap = $('cabButtons');
  cabWrap.innerHTML = '';
  for (let c = 0; c < 4; c++) {
    const b = document.createElement('button');
    b.className = `btn tiny ${st.cab === c ? 'active' : ''}`;
    b.textContent = cabSlotLabel(c);
    b.onclick = () => {
      st.cab = c;
      renderToneTab();
      sendMidi(encodeExactParam(12, c), `CAB=${cabSlotLabel(c)}`);
    };
    cabWrap.appendChild(b);
  }

  [0, 1].forEach((ch) => {
    const cp = st.ch[ch];
    $(`ch${ch}AmpTag`).textContent = ampSlotLabel(cp.amp);
    const grid = $(`ampGrid${ch}`);
    grid.innerHTML = '';
    DEFAULT_AMP_PALETTE.forEach((p, idx) => {
      const btn = document.createElement('button');
      btn.className = `amp-chip ${cp.amp === idx ? 'selected' : ''}`;
      btn.style.setProperty('--chip-col', p.color);
      btn.textContent = `${idx + 1}: ${ampSlotLabel(idx)}`;
      btn.onclick = () => {
        cp.amp = idx;
        renderAll();
        sendMidi(encodeExactParam(ch * 6 + 0, idx), `CH${ch ? 'B' : 'A'} AMP=${idx}`);
      };
      grid.appendChild(btn);
    });
    CH_KNOB_SPECS.forEach((sp) => {
      const inp = $(`ch${ch}_${sp.key}`);
      if (inp) {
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
    if (!inp) return;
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
  $('btnShowNamSlots').classList.toggle('active', isNam);
  $('btnShowIrSlots').classList.toggle('active', !isNam);

  const summary = $('slotAssignSummary');
  summary.innerHTML = '';
  if (isNam) {
    app.state.ampSlots.forEach((slotIdx, f) => {
      const sp = document.createElement('span');
      sp.className = 'assign-pill';
      sp.textContent = `AMP${f + 1}: S${slotIdx + 1} (${ampSlotLabel(f)})`;
      summary.appendChild(sp);
    });
  } else {
    app.state.cabSlots.forEach((slotIdx, f) => {
      const sp = document.createElement('span');
      sp.className = 'assign-pill';
      sp.textContent = `CAB${f + 1}: S${slotIdx + 1} (${cabSlotLabel(f)})`;
      summary.appendChild(sp);
    });
  }

  const tbody = $('slotsTableBody');
  tbody.innerHTML = '';
  const list = isNam ? app.namSlots : app.irSlots;
  const maxFrames = isNam ? 7 : 3;
  list.forEach((row) => {
    const tr = document.createElement('tr');
    const nameStr = row.used ? (row.name || t('models.unnamed')) : t('models.empty');
    const sizeStr = row.used ? `${row.bytes} B` : '-';
    const tdAct = document.createElement('td');

    if (row.used) {
      const sel = document.createElement('select');
      sel.className = 'sel tiny';
      sel.add(new Option(t('models.assignPlaceholder'), '-1'));
      for (let f = 0; f < maxFrames; f++) {
        sel.add(new Option(t('models.assignSlot', { kind: isNam ? 'AMP' : 'CAB', num: f + 1 }), String(f)));
      }
      sel.onchange = () => {
        const f = Number(sel.value);
        if (f >= 0) {
          sendMidi(encodeSetSlotMap(isNam ? 0 : 1, f, row.slot), `SET_SLOT_MAP ${isNam ? 'NAM' : 'IR'}[${f}]=${row.slot}`);
          sel.value = '-1';
        }
      };
      tdAct.appendChild(sel);

      if (!isNam) {
        const btnRef = document.createElement('button');
        btnRef.className = 'btn tiny ghost';
        btnRef.textContent = t('models.useAsRef');
        btnRef.onclick = () => loadIrFromDeviceSlot(row.slot, true);
        tdAct.appendChild(btnRef);

        const btnDl = document.createElement('button');
        btnDl.className = 'btn tiny ghost';
        btnDl.textContent = 'WAV';
        btnDl.onclick = () => downloadIrFromDeviceSlot(row.slot, row.name);
        tdAct.appendChild(btnDl);
      }
    }
    tr.innerHTML = `<td>${row.slot + 1}</td><td>${nameStr}</td><td>${sizeStr}</td>`;
    tr.appendChild(tdAct);
    tbody.appendChild(tr);
  });
}

function renderGlobalTab() {
  const g = app.state.global;
  ['volume', 'inputGain', 'usbVolume', 'btVolume', 'midiChannel', 'blockFrames'].forEach((k) => {
    const el = $(`g_${k}`);
    if (el) el.value = String(g[k]);
  });
  $('vg_volume').textContent = `${g.volume}%`;
  $('vg_inputGain').textContent = `${g.inputGain > 0 ? '+' : ''}${g.inputGain} dB`;
  $('vg_usbVolume').textContent = `${g.usbVolume}%`;
  $('vg_btVolume').textContent = `${g.btVolume}%`;
  $('g_bypass').checked = !!g.bypass;
  $('g_loopback').checked = !!g.loopback;
  $('g_btEnable').checked = !!g.btEnable;

  $('geqEnableChk').checked = !!app.state.globalEq.enabled;
  app.state.globalEq.bands.forEach((v, i) => {
    $(`geq_b${i}`).value = v;
    $(`vgeq_b${i}`).textContent = `${v > 0 ? '+' : ''}${(v * 0.5).toFixed(1)} dB`;
  });
  $('geq_lvl').value = app.state.globalEq.level;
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
    alert(t('models.refLoadFail', { msg: e.message }));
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
      format: 'liteamp-preset-v1',
      name: name.slice(0, 12),
      activeCh: app.state.activeCh & 1,
      cab: clamp(Math.round(app.state.cab ?? 1), 0, 3),
      ch: app.state.ch.map((c) => ({
        amp: c.amp, gateTenths: c.gateTenths, inputHalf: c.inputHalf,
        outNorm: c.outNorm, colorPct: c.colorPct, delayPct: c.delayPct,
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
      const sanitizeCh = (src, fallback) => ({
        amp: clamp(Math.round(Number(src?.amp ?? fallback.amp)), 0, 6),
        gateTenths: clamp(Math.round(Number(src?.gateTenths ?? fallback.gateTenths)), 0, 800),
        inputHalf: clamp(Math.round(Number(src?.inputHalf ?? fallback.inputHalf)), -48, 24),
        outNorm: clamp(Math.round(Number(src?.outNorm ?? fallback.outNorm)), 0, 100),
        colorPct: clamp(Math.round(Number(src?.colorPct ?? fallback.colorPct)), -100, 100),
        delayPct: clamp(Math.round(Number(src?.delayPct ?? fallback.delayPct)), 0, 100),
      });
      const ch0 = sanitizeCh(obj.ch[0], app.state.ch[0]);
      const ch1 = sanitizeCh(obj.ch[1], app.state.ch[1]);
      const cab = clamp(Math.round(Number(obj.cab ?? app.state.cab)), 0, 3);
      const activeCh = (Number(obj.activeCh ?? app.state.activeCh) ? 1 : 0);
      const cleanName = String(obj.name ?? f.name.replace(/\.json$/i, '')).replace(/[^\x20-\x7e]/g, '').trim().slice(0, 12)
        || `PRESET ${String(app.selectedPreset + 1).padStart(2, '0')}`;

      app.state.ch = [ch0, ch1];
      app.state.cab = cab;
      app.state.activeCh = activeCh;
      $('presetNameInput').value = cleanName;
      renderAll();

      const keys = ['amp', 'gateTenths', 'inputHalf', 'outNorm', 'colorPct', 'delayPct'];
      for (let i = 0; i < keys.length; i++) await sendMidi(encodeExactParam(i, ch0[keys[i]]));
      for (let i = 0; i < keys.length; i++) await sendMidi(encodeExactParam(6 + i, ch1[keys[i]]));
      await sendMidi(encodeExactParam(12, cab));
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
  $('btnToggleMatchPanel').onclick = () => {
    $('gainMatchPanel').classList.toggle('hidden');
    if (!$('gainMatchPanel').classList.contains('hidden')) refreshAudioInputs();
  };
  $('btnMatchClose').onclick = () => $('gainMatchPanel').classList.add('hidden');
  $('btnRefreshAudio').onclick = refreshAudioInputs;
  $('btnMatchBtoA').onclick = () => runGainMatch(1); // A基準 → BのOutput調整
  $('btnMatchAtoB').onclick = () => runGainMatch(0); // B基準 → AのOutput調整
  $('btnMatchCancel').onclick = () => {
    stopMatchAudioCapture();
    sendMidi(encodeCC(CC.GAIN_MATCH, 0), 'MATCH CANCEL');
  };
  $('btnMatchClear').onclick = () => {
    stopMatchAudioCapture();
    setMatchStatusFn(() => t('match.cleared'), false);
    sendMidi(encodeCC(CC.GAIN_MATCH, 1), 'MATCH CLEAR');
  };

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
      const assign = Number($('namAssignFrame').value);
      if (assign >= 0) await sendMidi(encodeSetSlotMap(0, assign, slot), `ASSIGN AMP[${assign}]=${slot}`);
      await sendMidi(encodeRescanModels(), 'RESCAN_MODELS');
      await reloadModelSlots();
      alert(t('models.namUploadOk', { slot: slot + 1, name }));
    } catch (e) {
      alert(t('models.namUploadFail', { msg: e.message }));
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
      const assign = Number($('irAssignFrame').value);
      if (assign >= 0) await sendMidi(encodeSetSlotMap(1, assign, slot), `ASSIGN CAB[${assign}]=${slot}`);
      await sendMidi(encodeRescanModels(), 'RESCAN_MODELS');
      await reloadModelSlots();
      alert(t('models.irUploadOk', { slot: slot + 1, name }));
    } catch (e) {
      alert(t('models.irUploadFail', { msg: e.message }));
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
  if (app.lastMatchRender) app.lastMatchRender();
  if (app.stagedNam || app.namError) renderStagedNamInfo();
  if (app.stagedIrProc) recalcIrGainMatch();
  if (!$('gainMatchPanel')?.classList.contains('hidden')) refreshAudioInputs();
  if (!app.transport) refreshUsbPorts();
}

// 初期化
buildStaticControls();
wireEvents();
applyLanguage(getLang());
refreshUsbPorts();
if (new URLSearchParams(location.search).get('demo') === '1') {
  attachTransport(openDemoTransport({ onMessage: handleIncomingMidi }));
}
