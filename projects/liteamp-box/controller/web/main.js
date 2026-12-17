import { CH_KNOB_SPECS, DEFAULT_AMP_PALETTE, DEFAULT_CAB_NAMES } from '../shared/protocol.js';
import { LiteAmpState } from '../shared/state.js';
import {
  bindConnection, buildEqBandControls, createChannelKnobRow, matchStatusText,
  syncChannelKnobRow, syncEqInputs, syncPresetSelect,
} from '../shared/ui-helpers.js';

const $ = (id) => document.getElementById(id);
const statusEl = $('status');
const state = new LiteAmpState({ onToast: (msg) => { statusEl.textContent = msg; } });

const chViews = [0, 1].map((ch) => ({ ch, ampButtons: [], knobs: [] }));
const cabButtons = [];
let eqInputs = [];

function initStatic() {
  chViews.forEach((cv) => {
    const ampGrid = $(`ampGrid${cv.ch}`);
    DEFAULT_AMP_PALETTE.forEach((amp, i) => {
      const btn = document.createElement('button');
      btn.type = 'button';
      btn.className = 'chip';
      btn.style.setProperty('--chip-color', amp.color);
      btn.innerHTML = `<span class="chip-swatch"></span><span class="chip-label">${amp.defaultName}</span>`;
      btn.addEventListener('click', () => state.setChannelParam(cv.ch, 0, 'amp', i, true));
      ampGrid.appendChild(btn);
      cv.ampButtons.push(btn);
    });

    const wrap = $(`knobs${cv.ch}`);
    CH_KNOB_SPECS.forEach((sp) => {
      const item = createChannelKnobRow(sp, () => cv.ch, state);
      wrap.appendChild(item.row);
      cv.knobs.push(item);
    });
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

  eqInputs = buildEqBandControls($('eqList'), state);

  $('btnChA').addEventListener('click', () => state.setActiveCh(0));
  $('btnChB').addEventListener('click', () => state.setActiveCh(1));
  $('btnMute').addEventListener('click', () => state.setMute(!state.state.muted));
  $('btnSaveBox').addEventListener('click', () => state.saveState());
  $('btnCopyAB').addEventListener('click', () => state.copyTone(0));
  $('btnCopyBA').addEventListener('click', () => state.copyTone(1));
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
    state.loadPreset(Number($('presetSelect').value) & 0x0f);
  });
  $('btnSavePreset').addEventListener('click', () => {
    const idx = Number($('presetSelect').value) & 0x0f;
    state.savePreset(idx, $('presetName').value || `PRESET ${String(idx + 1).padStart(2, '0')}`);
  });
  $('btnDelPreset').addEventListener('click', () => {
    state.deletePreset(Number($('presetSelect').value) & 0x0f);
  });
}

function render() {
  const st = state.state;
  const on = state.connected;
  const accent = state.accentColor(st.activeCh);
  const sameChB = state.isSameAmpChB();

  document.documentElement.style.setProperty('--accent', accent);
  document.documentElement.style.setProperty('--accent-dim', sameChB ? 'rgba(255,255,255,0.18)' : `${accent}33`);

  $('meterIn').style.width = `${Math.min(100, (st.inLevel / 9) * 100)}%`;
  $('meterOut').style.width = `${Math.min(100, (st.outLevel / 9) * 100)}%`;
  $('cpuText').textContent = `CPU ${st.cpuPct}%`;

  $('btnChA').disabled = !on;
  $('btnChB').disabled = !on;
  $('btnMute').disabled = !on;
  $('btnMidiThru').disabled = !on;
  $('btnSaveBox').disabled = !on;
  $('btnChA').classList.toggle('active', st.activeCh === 0);
  $('btnChB').classList.toggle('active', st.activeCh === 1);
  $('btnMute').classList.toggle('active', st.muted);
  $('btnMute').textContent = st.muted ? 'MUTED' : 'MUTE';
  $('btnMidiThru').classList.toggle('active', !!st.midiThru);
  $('btnMidiThru').textContent = st.midiThru ? 'MIDI THRU: ON' : 'MIDI THRU: OFF';

  chViews.forEach((cv) => {
    const cp = st.ch[cv.ch];
    const active = st.activeCh === cv.ch;
    const card = $(`cardCh${cv.ch}`);
    const chAccent = state.accentColor(cv.ch);
    card.classList.toggle('is-active', active);
    card.style.setProperty('--ch-accent', chAccent);
    $(`badgeCh${cv.ch}`).textContent = active
      ? (cv.ch === 1 && st.ch[0]?.amp === st.ch[1]?.amp ? 'ACTIVE (WHITE)' : 'ACTIVE')
      : 'STANDBY';
    cv.ampButtons.forEach((btn, i) => {
      btn.disabled = !on;
      btn.classList.toggle('active', cp.amp === i);
      btn.style.setProperty(
        '--chip-color',
        cv.ch === 1 && st.ch[0]?.amp === st.ch[1]?.amp && cp.amp === i ? '#ffffff' : DEFAULT_AMP_PALETTE[i].color,
      );
    });
    cv.knobs.forEach((item) => {
      syncChannelKnobRow(item, cp[item.spec.key], on);
    });
  });

  cabButtons.forEach((btn, i) => {
    btn.disabled = !on;
    btn.classList.toggle('active', st.cab === i);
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
   'btnCopyAB', 'btnCopyBA', 'btnMatchB', 'btnMatchA',
   'btnMatchClear', 'btnEqToggle', 'btnEqRefresh'].forEach((id) => {
    $(id).disabled = !on;
  });

  $('matchStatus').textContent = matchStatusText(st);
  $('matchStatus').classList.toggle('warn', st.matchPhase >= 1 && st.matchPhase <= 4);

  $('btnEqToggle').classList.toggle('active', st.eqEnabled);
  $('btnEqToggle').textContent = st.eqEnabled ? 'EQ: ON' : 'EQ: OFF';
  syncEqInputs(eqInputs, state);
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
