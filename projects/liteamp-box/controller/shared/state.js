import {
  CC, DEFAULT_AMP_PALETTE, DEFAULT_CAB_NAMES,
  applyIncomingStandardMidi, decodeLiteAmpSysEx, encodeCC, encodeDeletePreset, encodeExactParam,
  encodeGetPresets, encodeGetState, encodeLoadPreset, encodeSavePresetNamed,
} from './protocol.js';

function makeDefaultState() {
  return {
    activeCh: 0,
    muted: false,
    configBypass: false,
    eqEnabled: false,
    sharedPre: true,
    graphReady: true,
    inMenu: false,
    midiThru: false,
    cab: 1,
    blockFrames: 64,
    inLevel: 0,
    outLevel: 0,
    cpuPct: 0,
    matchPhase: 0,
    matchTargetCh: 1,
    activePreset: 0,
    ch: [
      { amp: 5, gateTenths: 0, inputTenths: -80, outPermille: 830, colorPct: 0, delayPct: 15 },
      { amp: 5, gateTenths: 220, inputTenths: 60, outPermille: 800, colorPct: 25, delayPct: 35 },
    ],
    eq: [120, 0, 4000, 0, 350, 0, 10, 1800, 0, 10],
    ampSlots: [23, 24, 25, 26, 27, 28, 29],
    cabSlots: [27, 28, 29],
  };
}

function makeDefaultPresets() {
  return Array.from({ length: 16 }, (_, i) => ({
    index: i,
    valid: i === 0,
    activeCh: 0,
    cab: 1,
    ch0Amp: 5,
    ch1Amp: 5,
    name: i === 0 ? 'INIT' : `PRESET ${String(i + 1).padStart(2, '0')}`,
  }));
}

// Device snapshots update UI state; throttled exact SysEx/CC commands prevent BLE flooding.
export class LiteAmpState extends EventTarget {
  connected = false;
  transport = null;
  state = makeDefaultState();
  presets = makeDefaultPresets();
  selectedPreset = 0;
  _timers = new Map();
  _onToast = null;

  constructor({ onToast = null } = {}) {
    super();
    this._onToast = onToast;
  }

  emitChange() {
    this.dispatchEvent(new Event('change'));
  }

  toast(msg) {
    if (this._onToast && msg) this._onToast(msg);
  }

  isSameAmpChB() {
    const ch0 = this.state.ch[0]?.amp;
    const ch1 = this.state.ch[1]?.amp;
    return this.state.activeCh === 1 && ch0 === ch1;
  }

  accentColor(ch = this.state.activeCh) {
    if ((ch & 1) === 1 && this.state.ch[0]?.amp === this.state.ch[1]?.amp) {
      return '#ffffff';
    }
    const amp = this.state.ch[ch & 1]?.amp ?? 5;
    return (DEFAULT_AMP_PALETTE[amp] || DEFAULT_AMP_PALETTE[5]).color;
  }

  ampName(idx) {
    return (DEFAULT_AMP_PALETTE[idx] || DEFAULT_AMP_PALETTE[0]).defaultName;
  }

  cabName(idx) {
    return DEFAULT_CAB_NAMES[idx] || 'OFF';
  }

  receive(bytes) {
    const msg = decodeLiteAmpSysEx(bytes);
    if (msg) {
      if (msg.type === 'state') {
        const prevPreset = this.state.activePreset;
        this.state = msg;
        if (prevPreset !== msg.activePreset) this.selectedPreset = msg.activePreset;
        this.emitChange();
      } else if (msg.type === 'presets') {
        this.presets = msg.slots;
        this.state.activePreset = msg.activePreset;
        this.selectedPreset = msg.activePreset;
        this.emitChange();
      }
      return;
    }
    const prevPreset = this.state.activePreset;
    if (applyIncomingStandardMidi(this.state, bytes)) {
      if (prevPreset !== this.state.activePreset) this.selectedPreset = this.state.activePreset;
      this.emitChange();
    }
  }

  async send(bytes) {
    if (!this.connected || !this.transport) throw Error('Connect LiteAmp first.');
    await this.transport.send(bytes);
  }

  sendThrottled(key, bytes) {
    if (!this.connected || !this.transport) return;
    const prev = this._timers.get(key);
    if (prev?.t) clearTimeout(prev.t);
    const now = performance.now();
    if (!prev || now - prev.last >= 28) {
      this._timers.set(key, { last: now, t: null });
      this.send(bytes).catch(() => {});
    } else {
      const t = setTimeout(() => {
        this._timers.set(key, { last: performance.now(), t: null });
        this.send(bytes).catch(() => {});
      }, 30);
      this._timers.set(key, { last: prev.last, t });
    }
  }

  async refresh() {
    if (!this.connected) return;
    await this.send(encodeGetState());
    await this.send(encodeGetPresets());
  }

  setActiveCh(ch) {
    const next = ch ? 1 : 0;
    this.state.activeCh = next;
    this.emitChange();
    return this.send(encodeExactParam(13, next));
  }

  setChannelParam(ch, paramIdx, key, val, immediate = false) {
    const c = ch & 1;
    this.state.ch[c][key] = val;
    this.emitChange();
    const pkt = encodeExactParam(c * 6 + paramIdx, val);
    return immediate ? this.send(pkt) : this.sendThrottled(`ch_${c}_${paramIdx}`, pkt);
  }

  setCab(cabIdx) {
    const next = Math.max(0, Math.min(3, cabIdx));
    this.state.cab = next;
    this.emitChange();
    return this.send(encodeExactParam(12, next));
  }

  setMute(on) {
    const v = on ? 1 : 0;
    this.state.muted = !!on;
    this.emitChange();
    return this.send(encodeExactParam(14, v));
  }

  setMidiThru(on) {
    const v = on ? 1 : 0;
    this.state.midiThru = !!on;
    this.emitChange();
    return this.send(encodeExactParam(36, v));
  }

  copyTone(srcCh) {
    const src = srcCh ? 1 : 0;
    this.state.ch[src ^ 1] = { ...this.state.ch[src] };
    this.emitChange();
    this.toast(src === 0 ? 'Copied CH A -> CH B' : 'Copied CH B -> CH A');
    return this.send(encodeCC(CC.COPY_TONE, src === 0 ? 0 : 127));
  }

  saveState() {
    this.toast('Saved settings on Box');
    return this.send(encodeCC(CC.SAVE, 127));
  }

  setEqEnabled(on) {
    this.state.eqEnabled = !!on;
    this.emitChange();
    return this.send(encodeExactParam(16, on ? 1 : 0));
  }

  setEqField(fieldIdx, exactId, val, immediate = false) {
    this.state.eq[fieldIdx] = val;
    this.emitChange();
    const pkt = encodeExactParam(exactId, val);
    return immediate ? this.send(pkt) : this.sendThrottled(`eq_${fieldIdx}`, pkt);
  }

  startGainMatch(targetCh) {
    const val = targetCh === 1 ? 2 : 3;
    return this.send(encodeCC(CC.GAIN_MATCH, val));
  }

  clearGainMatch() {
    this.toast('Gain Match cleared');
    return this.send(encodeCC(CC.GAIN_MATCH, 1));
  }

  stopGainMatch() {
    return this.send(encodeCC(CC.GAIN_MATCH, 0));
  }

  loadPreset(idx) {
    const slot = idx & 0x0f;
    this.selectedPreset = slot;
    this.state.activePreset = slot;
    this.emitChange();
    return this.send(encodeLoadPreset(slot));
  }

  savePreset(idx, name) {
    const slot = idx & 0x0f;
    this.selectedPreset = slot;
    this.state.activePreset = slot;
    this.emitChange();
    return this.send(encodeSavePresetNamed(slot, name));
  }

  deletePreset(idx) {
    const slot = idx & 0x0f;
    return this.send(encodeDeletePreset(slot));
  }

  disconnect() {
    for (const entry of this._timers.values()) {
      if (entry?.t) clearTimeout(entry.t);
    }
    this._timers.clear();
    this.connected = false;
    this.transport = null;
    this.emitChange();
  }
}
