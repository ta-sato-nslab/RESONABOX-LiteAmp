import { openDevice } from './device.js';
import { ACCENT_CHOICES, EQ_FIELDS, MATCH_PHASES, formatEqValue, outputPermilleToDb, stepChannelParam } from './protocol.js';
import { target } from './target.js';

const activeDrags = new WeakSet();

export function trackRangeDrag(inp) {
  inp.addEventListener('pointerdown', () => activeDrags.add(inp));
  const end = () => activeDrags.delete(inp);
  inp.addEventListener('pointerup', end);
  inp.addEventListener('pointercancel', end);
  inp.addEventListener('blur', end);
}

export function isRangeDragging(inp) {
  return activeDrags.has(inp);
}

export function createChannelKnobRow(sp, getCh, state) {
  const row = document.createElement('div');
  row.className = 'knob-row has-step';
  row.innerHTML =
    `<span class="knob-label">${sp.label}</span>` +
    `<button type="button" class="knob-step" data-dir="-1" aria-label="${sp.label} down">-</button>` +
    `<input type="range" min="${sp.min}" max="${sp.max}" step="${sp.step}">` +
    `<button type="button" class="knob-step" data-dir="1" aria-label="${sp.label} up">+</button>` +
    `<span class="knob-val"></span>`;
  const inp = row.querySelector('input');
  const valEl = row.querySelector('.knob-val');
  const [btnDec, btnInc] = row.querySelectorAll('.knob-step');
  trackRangeDrag(inp);

  const nudge = (dir) => {
    if (!state.connected) return;
    const ch = getCh();
    const cur = state.state.ch[ch]?.[sp.key] ?? sp.def;
    const next = stepChannelParam(sp, cur, dir);
    inp.value = String(next);
    paintRange(inp);
    valEl.textContent = sp.fmt(next);
    state.setChannelParam(ch, sp.idx, sp.key, next, true);
  };
  btnDec.addEventListener('click', () => nudge(-1));
  btnInc.addEventListener('click', () => nudge(1));

  inp.addEventListener('input', () => {
    const v = Number(inp.value);
    paintRange(inp);
    valEl.textContent = sp.fmt(v);
    state.setChannelParam(getCh(), sp.idx, sp.key, v);
  });
  inp.addEventListener('dblclick', () => {
    if (!state.connected) return;
    state.setChannelParam(getCh(), sp.idx, sp.key, sp.def, true);
  });
  return { row, spec: sp, inp, btnDec, btnInc, valEl };
}

export function syncChannelKnobRow(item, val, connected) {
  item.btnDec.disabled = !connected;
  item.btnInc.disabled = !connected;
  item.inp.disabled = !connected;
  if (!isRangeDragging(item.inp)) {
    item.inp.value = String(val);
    paintRange(item.inp);
    item.valEl.textContent = item.spec.fmt(val);
  }
}

export function syncPresetSelect(sel, state) {
  const curIdx = state.selectedPreset & 0x0f;
  const active = state.state.activePreset ?? 0;
  const sig = `${active}|` + state.presets.map((p) => `${p.valid ? 1 : 0}:${p.name}`).join(',');
  if (sel.dataset.sig !== sig) {
    sel.dataset.sig = sig;
    sel.innerHTML = '';
    state.presets.forEach((p, i) => {
      const tag = p.valid ? p.name : '(Empty)';
      const mark = i === active ? '* ' : '';
      sel.add(new Option(`${mark}P${String(i + 1).padStart(2, '0')} · ${tag}`, String(i)));
    });
  }
  sel.disabled = !state.connected;
  sel.value = String(curIdx);
}

export function paintRange(el) {
  const min = Number(el.min || 0);
  const max = Number(el.max || 100);
  const val = Number(el.value || 0);
  const pct = max > min ? ((val - min) / (max - min)) * 100 : 0;
  el.style.setProperty('--fill', `${Math.max(0, Math.min(100, pct))}%`);
}

export function eqToSlider(field, val) {
  if (!field.log) return val;
  const clamped = Math.max(field.min, Math.min(field.max, val));
  return Math.round(1000 * Math.log(clamped / field.min) / Math.log(field.max / field.min));
}

export function sliderToEq(field, raw) {
  if (!field.log) return Number(raw);
  const t = Number(raw) / 1000;
  return Math.round(field.min * Math.pow(field.max / field.min, t));
}

export function buildEqBandControls(container, state) {
  container.innerHTML = '';
  const bands = ['LOW', 'MID 1', 'MID 2', 'HIGH'];
  const inputs = [];
  for (const band of bands) {
    const group = document.createElement('div');
    group.className = 'eq-group';
    const heading = document.createElement('h4');
    heading.textContent = band;
    group.appendChild(heading);

    EQ_FIELDS.forEach((f, idx) => {
      if (f.band !== band) return;
      const row = document.createElement('div');
      row.className = 'knob-row';
      const min = f.log ? 0 : f.min;
      const max = f.log ? 1000 : f.max;
      row.innerHTML =
        `<span class="knob-label">${f.label.replace(band + ' ', '')}</span>` +
        `<input type="range" min="${min}" max="${max}" step="1">` +
        `<span class="knob-val"></span>`;
      const inp = row.querySelector('input');
      const valEl = row.querySelector('.knob-val');
      trackRangeDrag(inp);
      inp.addEventListener('input', () => {
        const nextVal = sliderToEq(f, inp.value);
        paintRange(inp);
        valEl.textContent = formatEqValue(f, nextVal);
        state.setEqField(idx, f.exactId, nextVal);
      });
      inp.addEventListener('dblclick', () => {
        if (!state.connected) return;
        state.setEqField(idx, f.exactId, f.def, true);
      });
      group.appendChild(row);
      inputs.push({ idx, field: f, inp, valEl });
    });
    container.appendChild(group);
  }
  return inputs;
}

export function syncEqInputs(inputs, state) {
  for (const item of inputs) {
    const v = state.state.eq[item.idx] ?? item.field.def;
    item.inp.disabled = !state.connected;
    if (!isRangeDragging(item.inp)) {
      item.inp.value = String(eqToSlider(item.field, v));
      paintRange(item.inp);
      item.valEl.textContent = formatEqValue(item.field, v);
    }
  }
}

export function matchStatusText(st) {
  const idx = Math.max(0, Math.min(MATCH_PHASES.length - 1, st.matchPhase || 0));
  if (idx === 0) return 'Gain Match: Ready';
  if (idx === 1 || idx === 3) {
    const base = st.matchTargetCh === 1 ? 'CH A base -> CH B' : 'CH B base -> CH A';
    return `${MATCH_PHASES[idx]} (${base})`;
  }
  if (idx === 5 && st.matchRecValid && st.matchRecPermille != null) {
    const chLabel = st.matchTargetCh === 1 ? 'CH B' : 'CH A';
    const recDb = outputPermilleToDb(st.matchRecPermille);
    const sign = recDb >= 0 ? '+' : '';
    return `${MATCH_PHASES[idx]} · Rec ${chLabel} OUTPUT: ~${sign}${recDb.toFixed(1)} dB`;
  }
  return MATCH_PHASES[idx];
}

export function bindConnection({ state, statusEl, dotEl, connectBtn, onUpdate }) {
  let opening = false;
  let device = null;

  async function open() {
    if (opening || state.connected) return;
    opening = true;
    connectBtn.disabled = true;
    statusEl.textContent = 'Connecting...';
    try {
      device = await openDevice(
        target,
        (bytes) => state.receive(bytes),
        () => {
          device = null;
          state.disconnect();
          statusEl.textContent = 'Disconnected';
          dotEl.classList.remove('on');
          onUpdate?.();
        },
      );
      state.transport = device;
      state.connected = true;
      if (device.initialModels) state.setModelNames(device.initialModels);
      dotEl.classList.add('on');
      statusEl.textContent = device.transport === 'demo' ? 'Demo' : `Connected · v${target.appVersion}`;
      state.emitChange();
      await state.refresh();
    } catch (e) {
      device = null;
      state.disconnect();
      dotEl.classList.remove('on');
      statusEl.textContent = e.message;
    } finally {
      opening = false;
      connectBtn.disabled = false;
      onUpdate?.();
    }
  }

  connectBtn.addEventListener('click', open);
  if (window.CreatorHost) {
    connectBtn.hidden = true;
    window.addEventListener('creatorstatechange', (e) => {
      if (e.detail.connected) open();
      else {
        device?.close();
        device = null;
        state.disconnect();
        dotEl.classList.remove('on');
        statusEl.textContent = 'Connect your Box using the companion app.';
      }
    });
    window.creator.connection().then((s) => {
      if (s.connected) open();
    });
  }
  if (new URLSearchParams(location.search).get('demo') === '1') {
    connectBtn.hidden = true;
    open();
  }
  return { open };
}

export function syncSlotSelect(sel, slots, currentSlot, connected) {
  const avail = slots.filter((s) => s.used);
  const list = avail.length ? avail : slots;
  const sig = list.map((s) => `${s.slot}:${s.name}`).join('|') + `|cur:${currentSlot}`;
  if (sel.dataset.sig !== sig) {
    sel.dataset.sig = sig;
    sel.innerHTML = '';
    list.forEach((s) => {
      sel.add(new Option(`${String(s.slot + 1).padStart(2, '0')}: ${s.name}`, String(s.slot)));
    });
    if (!list.some((s) => s.slot === currentSlot)) {
      const cur = slots[currentSlot];
      const lbl = cur ? cur.name : `Slot ${currentSlot + 1}`;
      sel.add(new Option(`${String(currentSlot + 1).padStart(2, '0')}: ${lbl}`, String(currentSlot)));
    }
  }
  sel.disabled = !connected;
  sel.value = String(currentSlot);
}

export function fillColorSelect(sel) {
  sel.innerHTML = '';
  ACCENT_CHOICES.forEach((c) => {
    sel.add(new Option(c.name, String(c.id)));
  });
}
