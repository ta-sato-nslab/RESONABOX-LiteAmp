import { CH_KNOB_SPECS } from '../shared/protocol.js';
import { LiteAmpState } from '../shared/state.js';
import {
  bindConnection, buildEqBandControls, createChannelKnobRow, fillColorSelect, matchStatusText,
  syncChannelKnobRow, syncEqInputs, syncPresetSelect, syncSlotSelect,
} from '../shared/ui-helpers.js';

const $ = (id) => document.getElementById(id);
const statusEl = $('status');
const state = new LiteAmpState({ onToast: (msg) => { statusEl.textContent = msg; } });

const knobControls = [];

function initStatic() {
  $('btnAmpOn').addEventListener('click', () => {
    const ch = state.state.activeCh & 1;
    state.setAmpEnabled(ch, !state.state.ch[ch].ampEnabled);
  });
  $('ampSelect').addEventListener('change', (e) => {
    state.setAmpSlot(state.state.activeCh & 1, Number(e.target.value));
  });
  $('btnCabOn').addEventListener('click', () => state.setCabEnabled(!state.state.cabEnabled));
  $('cabSelect').addEventListener('change', (e) => state.setCab(Number(e.target.value)));

  [0, 1].forEach((ch) => {
    const sel = $(`chColor${ch}`);
    fillColorSelect(sel);
    sel.addEventListener('change', () => state.setChColor(ch, Number(sel.value)));
  });

  const knobsList = $('knobsList');
  CH_KNOB_SPECS.forEach((sp) => {
    const item = createChannelKnobRow(sp, () => state.state.activeCh, state);
    knobsList.appendChild(item.row);
    knobControls.push(item);
  });

  const eqInputs = buildEqBandControls($('eqList'), state);
  initStatic.eqInputs = eqInputs;

  $('btnChA').addEventListener('click', () => state.setActiveCh(0));
  $('btnChB').addEventListener('click', () => state.setActiveCh(1));
  $('btnMute').addEventListener('click', () => state.setMute(!state.state.muted));
  $('btnCopyAB').addEventListener('click', () => state.copyTone(0));
  $('btnCopyBA').addEventListener('click', () => state.copyTone(1));
  $('btnSaveBox').addEventListener('click', () => state.saveState());
  $('btnMatchB').addEventListener('click', () => state.startGainMatch(1));
  $('btnMatchA').addEventListener('click', () => state.startGainMatch(0));
  $('btnMatchClear').addEventListener('click', () => state.clearGainMatch());
  $('btnMidiThru').addEventListener('click', () => state.setMidiThru(!state.state.midiThru));
  $('btnEqToggle').addEventListener('click', () => state.setEqEnabled(!state.state.eqEnabled));
  $('btnEqRefresh').addEventListener('click', () => state.refresh());

  $('presetSelect').addEventListener('change', () => {
    const idx = Number($('presetSelect').value) & 0x0f;
    state.selectedPreset = idx;
    const p = state.presets[idx];
    if (p) $('presetName').value = p.valid ? p.name : '';
  });
  $('btnLoadPreset').addEventListener('click', () => {
    const idx = Number($('presetSelect').value) & 0x0f;
    state.loadPreset(idx);
  });
  $('btnSavePreset').addEventListener('click', () => {
    const idx = Number($('presetSelect').value) & 0x0f;
    state.savePreset(idx, $('presetName').value || `PRESET ${String(idx + 1).padStart(2, '0')}`);
  });
  $('btnDelPreset').addEventListener('click', () => {
    const idx = Number($('presetSelect').value) & 0x0f;
    state.deletePreset(idx);
  });
}

function render() {
  const st = state.state;
  const ch = st.activeCh & 1;
  const cp = st.ch[ch];
  const accent = state.accentColor(ch);
  const sameChB = state.isSameAmpChB();

  document.documentElement.style.setProperty('--accent', accent);
  document.documentElement.style.setProperty('--accent-dim', sameChB ? 'rgba(255,255,255,0.18)' : `${accent}33`);

  $('meterIn').style.width = `${Math.min(100, (st.inLevel / 9) * 100)}%`;
  $('meterOut').style.width = `${Math.min(100, (st.outLevel / 9) * 100)}%`;
  $('cpuText').textContent = `CPU ${st.cpuPct}%`;

  const on = state.connected;
  $('btnChA').disabled = !on;
  $('btnChB').disabled = !on;
  $('btnMute').disabled = !on;
  $('btnChA').classList.toggle('active', ch === 0);
  $('btnChB').classList.toggle('active', ch === 1);
  $('btnMute').classList.toggle('active', st.muted);
  $('btnMute').textContent = st.muted ? 'MUTED' : 'MUTE';

  $('ampHeader').textContent = `AMP MODEL · CH ${ch === 0 ? 'A' : 'B'}`;
  $('knobsTitle').textContent = `TONE CONTROLS · CH ${ch === 0 ? 'A' : 'B'}`;
  $('sameAmpBadge').hidden = !sameChB;

  const ampBtn = $('btnAmpOn');
  ampBtn.disabled = !on;
  ampBtn.textContent = cp.ampEnabled ? 'AMP: ON' : 'AMP: OFF';
  ampBtn.classList.toggle('active', !!cp.ampEnabled);
  ampBtn.classList.toggle('off-state', !cp.ampEnabled);
  syncSlotSelect($('ampSelect'), state.namSlots, cp.amp, on);

  const cabBtn = $('btnCabOn');
  cabBtn.disabled = !on;
  cabBtn.textContent = st.cabEnabled ? 'CAB: ON' : 'CAB: OFF';
  cabBtn.classList.toggle('active', !!st.cabEnabled);
  cabBtn.classList.toggle('off-state', !st.cabEnabled);
  syncSlotSelect($('cabSelect'), state.irSlots, st.cabSlot, on);

  [0, 1].forEach((c) => {
    const sel = $(`chColor${c}`);
    sel.disabled = !on;
    sel.value = String(st.chColor?.[c] ?? 0);
  });

  knobControls.forEach((item) => {
    syncChannelKnobRow(item, cp[item.spec.key], on);
  });

  const sel = $('presetSelect');
  syncPresetSelect(sel, state);
  const curIdx = state.selectedPreset & 0x0f;
  $('activePresetBadge').textContent = `P${String(st.activePreset + 1).padStart(2, '0')}`;
  if (document.activeElement !== $('presetName')) {
    const curPreset = state.presets[curIdx];
    $('presetName').value = curPreset?.valid ? curPreset.name : '';
  }
  ['presetName', 'btnLoadPreset', 'btnSavePreset', 'btnDelPreset',
   'btnCopyAB', 'btnCopyBA', 'btnSaveBox', 'btnMatchB', 'btnMatchA',
   'btnMatchClear', 'btnMidiThru', 'btnEqToggle', 'btnEqRefresh'].forEach((id) => {
    $(id).disabled = !on;
  });
  $('btnMidiThru').classList.toggle('active', !!st.midiThru);
  $('btnMidiThru').textContent = st.midiThru ? 'MIDI THRU: ON' : 'MIDI THRU: OFF';

  $('matchStatus').textContent = matchStatusText(st);
  $('matchStatus').classList.toggle('warn', st.matchPhase >= 1 && st.matchPhase <= 4);

  $('btnEqToggle').classList.toggle('active', st.eqEnabled);
  $('btnEqToggle').textContent = st.eqEnabled ? 'EQ: ON' : 'EQ: OFF';
  $('eqSummaryState').textContent = st.eqEnabled ? 'ON' : 'OFF';
  syncEqInputs(initStatic.eqInputs, state);
}

initStatic();
state.addEventListener('change', render);
bindConnection({
  state,
  statusEl,
  dotEl: $('connDot'),
  connectBtn: $('connect'),
  onUpdate: render,
});
render();
