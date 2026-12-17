import { CH_KNOB_SPECS, DEFAULT_AMP_PALETTE, DEFAULT_CAB_NAMES } from '../shared/protocol.js';
import { LiteAmpState } from '../shared/state.js';
import {
  bindConnection, buildEqBandControls, createChannelKnobRow, matchStatusText,
  syncChannelKnobRow, syncEqInputs, syncPresetSelect,
} from '../shared/ui-helpers.js';

const $ = (id) => document.getElementById(id);
const statusEl = $('status');
const state = new LiteAmpState({ onToast: (msg) => { statusEl.textContent = msg; } });

const ampButtons = [];
const cabButtons = [];
const knobControls = [];

function initStatic() {
  const ampGrid = $('ampGrid');
  DEFAULT_AMP_PALETTE.forEach((amp, i) => {
    const btn = document.createElement('button');
    btn.type = 'button';
    btn.className = 'chip';
    btn.style.setProperty('--chip-color', amp.color);
    btn.innerHTML = `<span class="chip-swatch"></span><span class="chip-label">${amp.defaultName}</span>`;
    btn.addEventListener('click', () => {
      state.setChannelParam(state.state.activeCh, 0, 'amp', i, true);
    });
    ampGrid.appendChild(btn);
    ampButtons.push(btn);
  });

  const cabGrid = $('cabGrid');
  DEFAULT_CAB_NAMES.forEach((name, i) => {
    const btn = document.createElement('button');
    btn.type = 'button';
    btn.className = 'chip';
    btn.innerHTML = `<span class="chip-label">${name}</span>`;
    btn.addEventListener('click', () => state.setCab(i));
    cabGrid.appendChild(btn);
    cabButtons.push(btn);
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

  ampButtons.forEach((btn, i) => {
    btn.disabled = !on;
    btn.classList.toggle('active', cp.amp === i);
    btn.style.setProperty('--chip-color', sameChB && cp.amp === i ? '#ffffff' : DEFAULT_AMP_PALETTE[i].color);
  });
  cabButtons.forEach((btn, i) => {
    btn.disabled = !on;
    btn.classList.toggle('active', st.cab === i);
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
