// ResonaBridge ES Module 版 (F0 7D 4E 43 管理プロトコル)
// USB MIDI / BLE-MIDI 両方の上で NAM / IR スロット取得・アップロード・読み出しを行う。
import { crc32 } from './dsp-models.js';
import { t } from './i18n.js';

const HEAD = [0xf0, 0x7d, 0x4e, 0x43];
const MAX_PAYLOAD = 768;
const Op = { IDENTIFY: 0x01, SETTINGS_SET: 0x66, PROGRAM: 0xa3 };
const Sub = {
  STATUS: 0, BEGIN: 3, CHUNK: 4, COMMIT: 5, ABORT: 6,
  ASSETS: 10, READ_ASSET: 11, CPU: 24, MODELS: 25,
};
export const ModelKind = { RESONA: 10, NAM: 11, IR: 12 };
const MODEL_CAPACITY = { 10: 0x3000 + 60, 11: 0x2000, 12: 0x1000 };

const le16 = (n) => [n & 0xff, (n >>> 8) & 0xff];
const le32 = (n) => [n & 0xff, (n >>> 8) & 0xff, (n >>> 16) & 0xff, (n >>> 24) & 0xff];
const u16 = (b, o) => b[o] | (b[o + 1] << 8);
const u32 = (b, o) => (b[o] | (b[o + 1] << 8) | (b[o + 2] << 16) | (b[o + 3] << 24)) >>> 0;
const i32 = (b, o) => u32(b, o) | 0;
const utf8 = (s) => new TextEncoder().encode(s);
const cString = (b) => {
  const end = b.indexOf(0);
  return new TextDecoder().decode(end < 0 ? b : b.subarray(0, end));
};

function concat(...parts) {
  let n = 0;
  for (const p of parts) n += p.length;
  const out = new Uint8Array(n);
  let o = 0;
  for (const p of parts) { out.set(p, o); o += p.length; }
  return out;
}

function pack7(raw) {
  const out = [];
  for (let g = 0; g < raw.length; g += 7) {
    const group = raw.subarray(g, g + 7);
    let prefix = 0;
    group.forEach((b, bit) => { if (b & 0x80) prefix |= 1 << bit; });
    out.push(prefix);
    group.forEach((b) => out.push(b & 0x7f));
  }
  return Uint8Array.from(out);
}

function unpack7(data) {
  const out = [];
  let i = 0;
  while (i < data.length) {
    const prefix = data[i++];
    for (let bit = 0; bit < 7 && i < data.length; bit++) {
      out.push(data[i++] | (((prefix >> bit) & 1) << 7));
    }
  }
  return Uint8Array.from(out);
}

function encodeRequest(seq, op, payload = new Uint8Array()) {
  if (payload.length > MAX_PAYLOAD) throw new RangeError('request payload too large');
  const raw = concat([2], le16(seq), le16(op), le16(payload.length), payload);
  return concat(HEAD, [0x70], pack7(raw), [0xf7]);
}

function parseReply(m) {
  if (m.length < 7 || m[0] !== 0xf0 || m[1] !== 0x7d || m[2] !== 0x4e || m[3] !== 0x43 || m[4] !== 0x71 || m[m.length - 1] !== 0xf7) {
    return null;
  }
  const body = unpack7(m.subarray(5, m.length - 1));
  if (body.length < 8 || body[0] !== 2) return null;
  const len = u16(body, 6);
  if (body.length !== 8 + len) return null;
  return { seq: u16(body, 1), op: u16(body, 3), status: body[5], payload: body.slice(8, 8 + len) };
}

export class ResonaBridgeClient {
  constructor(send, { chunkSize = 600, timeoutScale = 1 } = {}) {
    this.send = send;
    this.chunkSize = chunkSize;
    this.timeoutScale = timeoutScale;
    this.seq = 0;
    this.waiting = null;
    this.chain = Promise.resolve();
    this.closed = false;
  }

  close() {
    this.closed = true;
    if (this.waiting) {
      clearTimeout(this.waiting.timer);
      this.waiting.reject(new Error('Resona Bridge disconnected.'));
      this.waiting = null;
    }
  }

  handleMessage(bytes) {
    const reply = parseReply(bytes);
    const w = this.waiting;
    if (!reply || !w || reply.seq !== w.seq || reply.op !== w.op) return false;
    try {
      if (reply.status === 0x10 || reply.status === 0x11) {
        const b = reply.payload;
        if (b.length < 4) throw new Error('Truncated BLE reply chunk');
        const total = u16(b, 0), offset = u16(b, 2), part = b.subarray(4);
        if (total > 65535 || offset + part.length > total) throw new Error('Invalid BLE reply bounds');
        if (!w.assembly) w.assembly = { total, bytes: new Uint8Array(total), seen: new Uint8Array(total), count: 0, done: false };
        const a = w.assembly;
        for (let i = 0; i < part.length; i++) {
          const at = offset + i;
          if (!a.seen[at]) { a.seen[at] = 1; a.count++; }
          a.bytes[at] = part[i];
        }
        if (reply.status === 0x11) a.done = true;
        if (!a.done || a.count !== total) return true;
        this.waiting = null;
        clearTimeout(w.timer);
        w.resolve({ status: 0, payload: a.bytes });
        return true;
      }
      this.waiting = null;
      clearTimeout(w.timer);
      w.resolve({ status: reply.status, payload: reply.payload });
      return true;
    } catch (e) {
      this.waiting = null;
      clearTimeout(w.timer);
      w.reject(e);
      return true;
    }
  }

  request(op, payload = new Uint8Array(), timeoutMs = 4000) {
    const run = () => new Promise((resolve, reject) => {
      if (this.closed) return reject(new Error('Disconnected'));
      this.seq = (this.seq + 1) & 0xffff;
      const seq = this.seq;
      const frame = encodeRequest(seq, op, payload);
      const timer = setTimeout(() => {
        if (this.waiting?.seq === seq) this.waiting = null;
        reject(new Error(`Resona Bridge timeout (op 0x${op.toString(16)})`));
      }, timeoutMs * this.timeoutScale);
      this.waiting = { seq, op, resolve, reject, timer };
      Promise.resolve(this.send(frame)).catch((e) => {
        if (this.waiting?.seq !== seq) return;
        clearTimeout(timer);
        this.waiting = null;
        reject(e);
      });
    });
    const p = this.chain.then(run, run);
    this.chain = p.catch(() => undefined);
    return p;
  }

  async program(sub, data = [], timeoutMs = 5000) {
    const r = await this.request(Op.PROGRAM, concat([sub], data), timeoutMs);
    if (r.status !== 0) {
      const code = r.payload.length === 4 ? i32(r.payload, 0) : 0;
      throw new Error(`Device refused operation (code ${code}, status 0x${r.status.toString(16)})`);
    }
    return r.payload;
  }

  async identify() {
    const r = await this.request(Op.IDENTIFY, new Uint8Array(), 2500);
    if (r.status !== 0) throw new Error(`Identify failed (${r.status})`);
    const d = r.payload;
    let o = 2;
    const s = [];
    for (let i = 0; i < 5; i++) {
      const n = d[o];
      s.push(new TextDecoder().decode(d.subarray(o + 1, o + 1 + n)));
      o += 1 + n;
    }
    return { mode: d[0] === 1 ? 'app' : d[0] === 2 ? 'safe' : 'starting', platformApi: d[1], firmware: s[0], appId: s[1], appName: s[2], appVersion: s[3] };
  }

  async modelSlots(kind) {
    const out = [];
    for (let guard = 0; guard < 4; guard++) {
      const b = await this.program(Sub.MODELS, [kind, out.length, 16]);
      const total = u32(b, 0), count = u32(b, 8);
      for (let i = 0; i < count; i++) {
        const r = b.subarray(12 + i * 28, 40 + i * 28);
        out.push({ slot: out.length, used: r[0] !== 0, sealed: r[1] !== 0, bytes: u32(r, 4), crc32: u32(r, 8), name: cString(r.subarray(12, 28)) });
      }
      if (out.length >= total || count === 0) break;
    }
    return out;
  }

  async poolFiles() {
    const out = [];
    for (let start = 0, guard = 0; guard < 64; guard++) {
      const b = await this.program(Sub.ASSETS, [...le32(start), ...le32(16)]);
      const total = u32(b, 0), count = u32(b, 8);
      for (let i = 0; i < count; i++) {
        const r = b.subarray(12 + i * 36, 48 + i * 36);
        out.push({ id: r[0], kind: r[1], system: r[2] !== 0, bytes: u32(r, 4), crc32: u32(r, 8), name: cString(r.subarray(12, 36)) });
      }
      start += count;
      if (start >= total || count === 0) break;
    }
    return out;
  }

  async readModel(kind, slot, onProgress) {
    const bank = kind === 10 ? 'EAD' : kind === 11 ? 'NAM' : 'IR';
    const want = `${bank} ${String(slot).padStart(2, '0')}`;
    const file = (await this.poolFiles()).find((f) => f.kind === kind && f.name === want);
    if (!file) throw new Error(t('err.slotEmpty', { slot: slot + 1, want }));
    const parts = [];
    let have = 0;
    for (let guard = 0; guard < 2000; guard++) {
      const b = await this.program(Sub.READ_ASSET, [file.id, ...le32(have), ...le32(file.crc32)]);
      const total = u32(b, 4);
      parts.push(b.subarray(12));
      have += b.length - 12;
      if (onProgress && total) onProgress(have / total);
      if (have === total) return concat(...parts);
      if (have > total || b.length === 12) throw new Error('Invalid model read.');
    }
    throw new Error('Model read timed out.');
  }

  async uploadModel(kind, slot, name, bytes, onProgress) {
    if (slot < 0 || slot >= 30) throw new Error(t('err.slotRange'));
    if (!bytes.length || bytes.length > MODEL_CAPACITY[kind]) throw new Error(t('err.modelTooLarge'));
    const field = new Uint8Array(24);
    field.set(utf8(name).subarray(0, 23));
    const crc = crc32(bytes);
    const token = await this.program(Sub.BEGIN, concat([kind, slot, 0, 0], le32(bytes.length), le32(crc), le32(0), field), 8000);
    if (token.length !== 4) throw new Error('Invalid upload token.');
    try {
      for (let off = 0; off < bytes.length; off += this.chunkSize) {
        const chunk = bytes.subarray(off, off + this.chunkSize);
        const b = await this.program(Sub.CHUNK, concat(token, le32(off), chunk), 8000);
        if (b.length !== 4 || u32(b, 0) !== off + chunk.length) throw new Error('Upload chunk mismatch.');
        if (onProgress) onProgress((off + chunk.length) / bytes.length);
      }
      const r = await this.program(Sub.COMMIT, token, 15000);
      return r;
    } catch (e) {
      await this.program(Sub.ABORT, token, 3000).catch(() => {});
      throw e;
    }
  }
}
