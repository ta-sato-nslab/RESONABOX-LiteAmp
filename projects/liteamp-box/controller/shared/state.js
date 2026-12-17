import {
  CC, DEFAULT_SLOT_COLORS,
  applyIncomingStandardMidi, decodeLiteAmpSysEx, encodeCC, encodeDeletePreset, encodeExactParam,
  encodeGetPresets, encodeGetState, encodeLoadPreset, encodeSavePresetNamed,
  isSameAmpChB, resolveChannelColor,
} from './protocol.js';

function makeEmptySlots(prefix) {
  return Array.from({ length: 30 }, (_, slot) => ({
    slot,
    used: false,
    name: `${prefix} ${String(slot + 1).padStart(2, '0')}`,
  }));
}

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
    cabSlot: 28,
    cabEnabled: true,
    blockFrames: 64,
    inLevel: 0,
    outLevel: 0,
    cpuPct: 0,
    matchPhase: 0,
    matchTargetCh: 1,
    activePreset: 0,
    ch: [
      { amp: 28, ampEnabled: true, gateTenths: 0, inputTenths: -80, outPermille: 830, colorPct: 0, delayPct: 15 },
      { amp: 28, ampEnabled: true, gateTenths: 220, inputTenths: 60, outPermille: 800, colorPct: 25, delayPct: 35 },
    ],
    eq: [120, 0, 4000, 0, 350, 0, 10, 1800, 0, 10],
    chColor: [0, 0],
    namColor: [...DEFAULT_SLOT_COLORS],
    namUsedMask: 0,
    irUsedMask: 0,
  };
}

function makeDefaultPresets() {
  return Array.from({ length: 16 }, (_, i) => ({
    index: i,
    valid: i === 0,
    activeCh: 0,
    cabSlot: 28,
    cabEnabled: true,
    ch0Amp: 28,
    ch1Amp: 28,
    ch0AmpEnabled: true,
    ch1AmpEnabled: true,
    name: i === 0 ? 'INIT' : `PRESET ${String(i + 1).padStart(2, '0')}`,
  }));
}

// Device snapshots update UI state; throttled exact SysEx/CC commands prevent BLE flooding.
export class LiteAmpState extends EventTarget {
  connected = false;
  transport = null;
  state = makeDefaultState();
  presets = makeDefaultPresets();
  namSlots = makeEmptySlots('NAM');
  irSlots = makeEmptySlots('IR');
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

  setModelNames(models) {
    if (models?.nam?.length) {
      this.namSlots = models.nam.map((m, slot) => ({
        slot,
        used: !!m.used,
        name: m.name || `NAM ${String(slot + 1).padStart(2, '0')}`,
      }));
    }
    if (models?.ir?.length) {
      this.irSlots = models.ir.map((m, slot) => ({
        slot,
        used: !!m.used,
        name: m.name || `IR ${String(slot + 1).padStart(2, '0')}`,
      }));
    }
    this.emitChange();
  }

  _syncMasks(st) {
    if (st.namUsedMask) {
      for (let i = 0; i < 30; i++) {
        const used = ((st.namUsedMask >>> i) & 1) !== 0;
        this.namSlots[i].used = used;
        if (!this.namSlots[i].name) this.namSlots[i].name = `NAM ${String(i + 1).padStart(2, '0')}`;
      }
    }
    if (st.irUsedMask) {
      for (let i = 0; i < 30; i++) {
        const used = ((st.irUsedMask >>> i) & 1) !== 0;
        this.irSlots[i].used = used;
        if (!this.irSlots[i].name) this.irSlots[i].name = `IR ${String(i + 1).padStart(2, '0')}`;
      }
    }
  }

  isSameAmpChB() {
    return isSameAmpChB(this.state);
  }

  accentColor(ch = this.state.activeCh) {
    return resolveChannelColor(this.state, ch).hex;
  }

  ampName(slot) {
    const s = Math.max(0, Math.min(29, Number(slot) || 0));
    return this.namSlots[s]?.name || `NAM ${String(s + 1).padStart(2, '0')}`;
  }

  cabName(slot) {
    const s = Math.max(0, Math.min(29, Number(slot) || 0));
    return this.irSlots[s]?.name || `IR ${String(s + 1).padStart(2, '0')}`;
  }

  receive(bytes) {
    const msg = decodeLiteAmpSysEx(bytes);
    if (msg) {
      if (msg.type === 'state') {
        const prevPreset = this.state.activePreset;
        this.state = msg;
        this._syncMasks(msg);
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

  setAmpSlot(ch, slot) {
    const c = ch & 1;
    const next = Math.max(0, Math.min(29, Number(slot) || 0));
    this.state.ch[c].amp = next;
    this.state.ch[c].ampEnabled = true;
    this.emitChange();
    return this.send(encodeExactParam(c * 6, next));
  }

  setAmpEnabled(ch, on) {
    const c = ch & 1;
    this.state.ch[c].ampEnabled = !!on;
    this.emitChange();
    return this.send(encodeExactParam(37 + c, on ? 1 : 0));
  }

  setCab(cabSlot) {
    const next = Math.max(0, Math.min(29, Number(cabSlot) || 0));
    this.state.cabSlot = next;
    this.state.cabEnabled = true;
    this.emitChange();
    return this.send(encodeExactParam(12, next));
  }

  setCabEnabled(on) {
    this.state.cabEnabled = !!on;
    this.emitChange();
    return this.send(encodeExactParam(39, on ? 1 : 0));
  }

  setChColor(ch, colorId) {
    const c = ch & 1;
    const v = Math.max(0, Math.min(5, Number(colorId) || 0));
    if (!this.state.chColor) this.state.chColor = [0, 0];
    this.state.chColor[c] = v;
    this.emitChange();
    return this.send(encodeExactParam(40 + c, v));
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
