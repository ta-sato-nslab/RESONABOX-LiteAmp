import { CH_KNOB_SPECS } from '../shared/protocol.js';
import { LiteAmpState } from '../shared/state.js';
import {
  bindConnection, buildEqBandControls, createChannelKnobRow, fillColorSelect, matchStatusText,
  syncChannelKnobRow, syncEqInputs, syncPresetSelect, syncSlotSelect,
} from '../shared/ui-helpers.js';

const $ = (id) => document.getElementById(id);
const statusEl = $('status');
const state = new LiteAmpState({ onToast: (msg) => { statusEl.textContent = msg; } });

const chViews = [0, 1].map((ch) => ({ ch, knobs: [] }));
let eqInputs = [];

function initStatic() {
  chViews.forEach((cv) => {
    $(`btnAmpOn${cv.ch}`).addEventListener('click', () => {
      state.setAmpEnabled(cv.ch, !state.state.ch[cv.ch].ampEnabled);
    });
    $(`ampSelect${cv.ch}`).addEventListener('change', (e) => {
      state.setAmpSlot(cv.ch, Number(e.target.value));
    });

    const wrap = $(`knobs${cv.ch}`);
    CH_KNOB_SPECS.forEach((sp) => {
      const item = createChannelKnobRow(sp, () => cv.ch, state);
      wrap.appendChild(item.row);
      cv.knobs.push(item);
    });
  });

  $('btnCabOn').addEventListener('click', () => state.setCabEnabled(!state.state.cabEnabled));
  $('cabSelect').addEventListener('change', (e) => state.setCab(Number(e.target.value)));

  [0, 1].forEach((ch) => {
    const sel = $(`chColor${ch}`);
    fillColorSelect(sel);
    sel.addEventListener('change', () => state.setChColor(ch, Number(sel.value)));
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
    const sameWhite = cv.ch === 1 && (st.chColor?.[1] ?? 0) === 0 &&
      (st.ch[0]?.ampEnabled ? st.ch[0].amp : 30) === (st.ch[1]?.ampEnabled ? st.ch[1].amp : 30);
    $(`badgeCh${cv.ch}`).textContent = active
      ? (sameWhite ? 'ACTIVE (WHITE)' : 'ACTIVE')
      : 'STANDBY';
    const ampBtn = $(`btnAmpOn${cv.ch}`);
    ampBtn.disabled = !on;
    ampBtn.textContent = cp.ampEnabled ? 'AMP: ON' : 'AMP: OFF';
    ampBtn.classList.toggle('active', !!cp.ampEnabled);
    ampBtn.classList.toggle('off-state', !cp.ampEnabled);
    syncSlotSelect($(`ampSelect${cv.ch}`), state.namSlots, cp.amp, on);
    cv.knobs.forEach((item) => {
      syncChannelKnobRow(item, cp[item.spec.key], on);
    });
  });

  const cabBtn = $('btnCabOn');
  cabBtn.disabled = !on;
  cabBtn.textContent = st.cabEnabled ? 'CAB: ON' : 'CAB: OFF';
  cabBtn.classList.toggle('active', !!st.cabEnabled);
  cabBtn.classList.toggle('off-state', !st.cabEnabled);
  syncSlotSelect($('cabSelect'), state.irSlots, st.cabSlot, on);

  [0, 1].forEach((ch) => {
    const sel = $(`chColor${ch}`);
    sel.disabled = !on;
    sel.value = String(st.chColor?.[ch] ?? 0);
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
