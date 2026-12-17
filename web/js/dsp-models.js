// LiteAmp NAM (A2-Lite -> NA2L) 変換、IR デコード／リサンプル／トリム、ブラウザ内ゲインマッチ & FFT

const KERNELS = [6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 15, 15, 6, 6, 6, 6, 6, 6, 6];
const DILATIONS = [1, 3, 7, 17, 41, 101, 239, 1, 3, 7, 17, 41, 101, 239, 1, 13, 1, 3, 7, 17, 41, 101, 239];
const EXPECTED_WEIGHTS = 1871;
export const TARGET_SR = 48000;
export const IR_SAMPLES = 1024;

// IEEE CRC32 テーブル
const CRC_TABLE = (() => {
  const t = new Uint32Array(256);
  for (let n = 0; n < 256; n++) {
    let c = n;
    for (let k = 0; k < 8; k++) c = (c & 1) ? (0xedb88320 ^ (c >>> 1)) : (c >>> 1);
    t[n] = c >>> 0;
  }
  return t;
})();

export function crc32(bytes) {
  let c = 0xffffffff;
  for (let i = 0; i < bytes.length; i++) {
    c = CRC_TABLE[(c ^ bytes[i]) & 0xff] ^ (c >>> 8);
  }
  return (c ^ 0xffffffff) >>> 0;
}

function arrEq(a, b) {
  if (!Array.isArray(a) || a.length !== b.length) return false;
  for (let i = 0; i < b.length; i++) {
    if (a[i] !== b[i]) return false;
  }
  return true;
}

function validateA2LiteModel(model) {
  const config = model?.config;
  if (!config || config.head != null || config.condition_dsp != null || !Array.isArray(config.layers) || config.layers.length !== 1) {
    throw new Error('A2-Lite (1レイヤー WaveNet) 以外のトポロジーには対応していません。');
  }
  const layer = config.layers[0];
  if (
    layer.input_size !== 1 ||
    layer.condition_size !== 1 ||
    layer.channels !== 3 ||
    layer.bottleneck !== 3 ||
    !layer.head || layer.head.out_channels !== 1 || layer.head.kernel_size !== 16 || layer.head.bias !== true ||
    !arrEq(layer.kernel_sizes, KERNELS) ||
    !arrEq(layer.dilations, DILATIONS) ||
    !Array.isArray(layer.gating_mode) || layer.gating_mode.length !== KERNELS.length ||
    layer.gating_mode.some((g) => g !== 'none') ||
    layer.groups_input !== 1 ||
    layer.groups_input_mixin !== 1 ||
    !layer.layer1x1 || layer.layer1x1.active !== true || layer.layer1x1.groups !== 1
  ) {
    throw new Error('RESONA BOX 非互換の A2-Lite レイヤー構造です（A2-Lite 3ch/1871重みが必要です）。');
  }
  if (
    !Array.isArray(layer.activation) || layer.activation.length !== KERNELS.length ||
    layer.activation.some((a) => a?.type !== 'LeakyReLU' || Math.abs((a?.negative_slope ?? 0) - 0.01) > 1e-6) ||
    layer.head1x1?.active || layer.slimmable != null
  ) {
    throw new Error('サポート外の活性化関数またはレイヤー拡張が含まれています。');
  }
  if (!Array.isArray(model.weights) || model.weights.length !== EXPECTED_WEIGHTS) {
    throw new Error(`重み数が一致しません（期待: ${EXPECTED_WEIGHTS}, 実際: ${model.weights?.length ?? 0}）。`);
  }
  for (let i = 0; i < EXPECTED_WEIGHTS; i++) {
    if (!Number.isFinite(model.weights[i])) throw new Error('非数 (NaN/Inf) の重みが含まれています。');
  }
}

/**
 * .na2l バイナリまたは .nam (JSON) を解析し、RESONA BOX 格納用 NA2L バイト列 (7516 B) を返す。
 */
export function parseNamToNa2l(arrayBuffer, fileName = '') {
  const bytes = arrayBuffer instanceof Uint8Array ? arrayBuffer : new Uint8Array(arrayBuffer);

  // 既に NA2L ヘッダを持つバイナリの場合
  if (bytes.length >= 32 && bytes[0] === 0x4e && bytes[1] === 0x41 && bytes[2] === 0x32 && bytes[3] === 0x4c) {
    const dv = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
    const ver = dv.getUint16(4, true);
    const hdrSize = dv.getUint16(6, true);
    const sr = dv.getUint32(8, true);
    const count = dv.getUint32(12, true);
    const wbytes = dv.getUint32(16, true);
    const expectedCrc = dv.getUint32(20, true);
    if (ver !== 1 || hdrSize !== 32 || sr !== TARGET_SR || count !== EXPECTED_WEIGHTS || wbytes !== EXPECTED_WEIGHTS * 4) {
      throw new Error(`NA2L ヘッダ仕様が不一致です (sr=${sr}, weights=${count})。`);
    }
    if (bytes.length < 32 + wbytes) throw new Error('NA2L ファイルが途中で切れています。');
    const body = bytes.subarray(32, 32 + wbytes);
    if (crc32(body) !== expectedCrc) throw new Error('NA2L の CRC32 が一致しません。');
    return {
      bytes: bytes.slice(0, 32 + wbytes),
      meta: { format: 'NA2L', sampleRate: sr, weights: count, sizeBytes: 32 + wbytes, name: fileName.replace(/\.na2l$/i, '') },
    };
  }

  // .nam JSON テキストとして解析
  const text = new TextDecoder('utf-8').decode(bytes);
  let doc;
  try {
    doc = JSON.parse(text);
  } catch {
    throw new Error('有効な .nam (JSON) または .na2l ファイルではありません。');
  }
  if (doc.sample_rate && doc.sample_rate !== TARGET_SR) {
    throw new Error(`サンプルレート ${doc.sample_rate} Hz は非対応です（48000 Hz が必要）。`);
  }

  let liteModel = null;
  let sourceKind = doc.architecture || 'unknown';
  if (doc.architecture === 'SlimmableContainer' && Array.isArray(doc.config?.submodels)) {
    const cands = doc.config.submodels
      .map((e) => e?.model)
      .filter((m) => m?.architecture === 'WaveNet' && Array.isArray(m.weights) && m.weights.length === EXPECTED_WEIGHTS);
    if (cands.length !== 1) {
      throw new Error('SlimmableContainer 内に 1871 重みの A2-Lite サブモデルが見つかりません。');
    }
    liteModel = cands[0];
    sourceKind = 'SlimmableContainer (A2-Lite + Full)';
  } else if (doc.architecture === 'WaveNet') {
    liteModel = doc;
    sourceKind = 'WaveNet A2-Lite';
  } else {
    throw new Error(`非対応の NAM アーキテクチャです: ${doc.architecture}`);
  }

  validateA2LiteModel(liteModel);

  const wBytesLen = EXPECTED_WEIGHTS * 4;
  const out = new Uint8Array(32 + wBytesLen);
  const dv = new DataView(out.buffer);
  for (let i = 0; i < EXPECTED_WEIGHTS; i++) {
    dv.setFloat32(32 + i * 4, liteModel.weights[i], true);
  }
  const weightCrc = crc32(out.subarray(32));
  out[0] = 0x4e; out[1] = 0x41; out[2] = 0x32; out[3] = 0x4c; // 'NA2L'
  dv.setUint16(4, 1, true);
  dv.setUint16(6, 32, true);
  dv.setUint32(8, TARGET_SR, true);
  dv.setUint32(12, EXPECTED_WEIGHTS, true);
  dv.setUint32(16, wBytesLen, true);
  dv.setUint32(20, weightCrc, true);
  dv.setUint32(24, 1, true);
  dv.setUint32(28, 0, true);

  return {
    bytes: out,
    meta: {
      format: sourceKind,
      sampleRate: TARGET_SR,
      weights: EXPECTED_WEIGHTS,
      sizeBytes: out.length,
      name: (doc.metadata?.name || fileName.replace(/\.(nam|na2l)$/i, '')).slice(0, 23),
    },
  };
}

/**
 * 生の WAV ファイルを簡易パース（Web Audio 非存在環境および IEEE Float WAV のフォールバック用）
 */
export function decodeWavFallback(arrayBuffer) {
  const bytes = arrayBuffer instanceof Uint8Array ? arrayBuffer : new Uint8Array(arrayBuffer);
  const dv = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
  const tag = (o) => String.fromCharCode(bytes[o], bytes[o + 1], bytes[o + 2], bytes[o + 3]);
  if (bytes.length < 44 || tag(0) !== 'RIFF' || tag(8) !== 'WAVE') {
    throw new Error('有効な WAV ファイルではありません。');
  }
  let fmt = null;
  let dataOff = -1;
  let dataLen = 0;
  let pos = 12;
  while (pos + 8 <= bytes.length) {
    const id = tag(pos);
    const sz = dv.getUint32(pos + 4, true);
    const body = pos + 8;
    if (id === 'fmt ' && sz >= 16) {
      fmt = {
        format: dv.getUint16(body, true),
        channels: dv.getUint16(body + 2, true),
        sampleRate: dv.getUint32(body + 4, true),
        bitsPerSample: dv.getUint16(body + 14, true),
      };
    } else if (id === 'data') {
      dataOff = body;
      dataLen = Math.min(sz, bytes.length - body);
      break;
    }
    pos = body + sz + (sz & 1);
  }
  if (!fmt || dataOff < 0) throw new Error('WAV チャンク (fmt/data) が見つかりません。');
  const step = fmt.channels * (fmt.bitsPerSample >> 3);
  const frames = Math.floor(dataLen / step);
  const mono = new Float32Array(frames);
  for (let i = 0; i < frames; i++) {
    const base = dataOff + i * step;
    if (fmt.format === 3 && fmt.bitsPerSample === 32) {
      mono[i] = dv.getFloat32(base, true);
    } else if (fmt.format === 1 && fmt.bitsPerSample === 16) {
      mono[i] = dv.getInt16(base, true) / 32768.0;
    } else if (fmt.format === 1 && fmt.bitsPerSample === 24) {
      let v = bytes[base] | (bytes[base + 1] << 8) | (bytes[base + 2] << 16);
      if (v & 0x800000) v |= 0xff000000;
      mono[i] = v / 8388608.0;
    } else if (fmt.format === 1 && fmt.bitsPerSample === 32) {
      mono[i] = dv.getInt32(base, true) / 2147483648.0;
    } else {
      throw new Error(`未対応の WAV フォーマットです (tag=${fmt.format}, ${fmt.bitsPerSample}bit)。`);
    }
  }
  return { samples: mono, sampleRate: fmt.sampleRate, channels: fmt.channels };
}

/**
 * 線形補間リサンプリング（Web Audio API が使えない場合の軽量フォールバック）
 */
export function resampleLinear(samples, srcRate, dstRate = TARGET_SR) {
  if (srcRate === dstRate) return new Float32Array(samples);
  const outLen = Math.max(1, Math.round((samples.length * dstRate) / srcRate));
  const out = new Float32Array(outLen);
  const ratio = srcRate / dstRate;
  for (let i = 0; i < outLen; i++) {
    const pos = i * ratio;
    const idx = Math.floor(pos);
    const frac = pos - idx;
    const s0 = samples[idx] ?? 0;
    const s1 = samples[Math.min(idx + 1, samples.length - 1)] ?? 0;
    out[i] = s0 + frac * (s1 - s0);
  }
  return out;
}

/**
 * ブラウザ上で WAV/Audio ファイルをデコードし、48 kHz・モノラル・先頭トリム済み 1024 サンプルへ整形する
 */
export async function decodeAndProcessIr(arrayBuffer, { autoTrim = true, trimThresholdDb = -36, tailFade = true } = {}) {
  let rawSamples;
  let origRate = TARGET_SR;
  let origChannels = 1;

  if (typeof AudioContext !== 'undefined' && typeof OfflineAudioContext !== 'undefined') {
    const ctx = new (window.AudioContext || window.webkitAudioContext)();
    try {
      const decoded = await ctx.decodeAudioData(arrayBuffer.slice(0));
      origRate = decoded.sampleRate;
      origChannels = decoded.numberOfChannels;
      const ch0 = decoded.getChannelData(0);
      if (origRate === TARGET_SR) {
        rawSamples = new Float32Array(ch0);
      } else {
        const targetFrames = Math.max(IR_SAMPLES, Math.ceil((decoded.length * TARGET_SR) / origRate));
        const off = new OfflineAudioContext(1, targetFrames, TARGET_SR);
        const monoBuf = off.createBuffer(1, decoded.length, origRate);
        monoBuf.getChannelData(0).set(ch0);
        const src = off.createBufferSource();
        src.buffer = monoBuf;
        src.connect(off.destination);
        src.start(0);
        const rendered = await off.startRendering();
        rawSamples = new Float32Array(rendered.getChannelData(0));
      }
    } finally {
      await ctx.close().catch(() => {});
    }
  } else {
    const parsed = decodeWavFallback(arrayBuffer);
    origRate = parsed.sampleRate;
    origChannels = parsed.channels;
    rawSamples = resampleLinear(parsed.samples, origRate, TARGET_SR);
  }

  let peak = 0;
  for (let i = 0; i < rawSamples.length; i++) {
    const a = Math.abs(rawSamples[i]);
    if (a > peak) peak = a;
  }

  let startIdx = 0;
  if (autoTrim && peak > 1e-8) {
    const thr = peak * Math.pow(10, trimThresholdDb / 20);
    for (let i = 0; i < rawSamples.length; i++) {
      if (Math.abs(rawSamples[i]) >= thr) {
        startIdx = i;
        break;
      }
    }
  }

  const out = new Float32Array(IR_SAMPLES);
  const copyLen = Math.min(IR_SAMPLES, Math.max(0, rawSamples.length - startIdx));
  for (let i = 0; i < copyLen; i++) out[i] = rawSamples[startIdx + i];

  // 1024 サンプル切り出し末尾が急峻な場合の微小フェード (末尾 32 サンプル)
  if (tailFade && copyLen >= IR_SAMPLES) {
    for (let i = 0; i < 32; i++) {
      const g = (31 - i) / 31;
      out[IR_SAMPLES - 32 + i] *= g;
    }
  }

  return {
    samples: out,
    origRate,
    origChannels,
    origFrames: rawSamples.length,
    trimmedSamples: startIdx,
    peak,
  };
}

export function encodeIrToBin(samples) {
  const out = new Uint8Array(IR_SAMPLES * 4);
  const dv = new DataView(out.buffer);
  for (let i = 0; i < IR_SAMPLES; i++) dv.setFloat32(i * 4, samples[i] ?? 0, true);
  return out;
}

export function decodeBinToIr(bytes) {
  const n = Math.min(IR_SAMPLES, Math.floor(bytes.length / 4));
  const dv = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
  const out = new Float32Array(IR_SAMPLES);
  for (let i = 0; i < n; i++) out[i] = dv.getFloat32(i * 4, true);
  return out;
}

export function encodeFloatWav(samples, sampleRate = TARGET_SR) {
  const dataBytes = samples.length * 4;
  const buf = new ArrayBuffer(44 + dataBytes);
  const dv = new DataView(buf);
  const writeStr = (off, s) => { for (let i = 0; i < s.length; i++) dv.setUint8(off + i, s.charCodeAt(i)); };
  writeStr(0, 'RIFF');
  dv.setUint32(4, 36 + dataBytes, true);
  writeStr(8, 'WAVE');
  writeStr(12, 'fmt ');
  dv.setUint32(16, 16, true);
  dv.setUint16(20, 3, true); // IEEE float
  dv.setUint16(22, 1, true); // mono
  dv.setUint32(24, sampleRate, true);
  dv.setUint32(28, sampleRate * 4, true);
  dv.setUint16(32, 4, true);
  dv.setUint16(34, 32, true);
  writeStr(36, 'data');
  dv.setUint32(40, dataBytes, true);
  for (let i = 0; i < samples.length; i++) dv.setFloat32(44 + i * 4, samples[i], true);
  return new Uint8Array(buf);
}

// 2次 Biquad フィルタ（ギター帯域 100 Hz - 5 kHz 評価用）
function makeBiquad(type, freq, q, sr = TARGET_SR) {
  const w0 = (2 * Math.PI * freq) / sr;
  const cos = Math.cos(w0);
  const sin = Math.sin(w0);
  const alpha = sin / (2 * q);
  let b0, b1, b2, a0, a1, a2;
  if (type === 'hpf') {
    b0 = (1 + cos) / 2; b1 = -(1 + cos); b2 = (1 + cos) / 2;
    a0 = 1 + alpha; a1 = -2 * cos; a2 = 1 - alpha;
  } else {
    b0 = (1 - cos) / 2; b1 = 1 - cos; b2 = (1 - cos) / 2;
    a0 = 1 + alpha; a1 = -2 * cos; a2 = 1 - alpha;
  }
  return { b0: b0 / a0, b1: b1 / a0, b2: b2 / a0, a1: a1 / a0, a2: a2 / a0 };
}

function runBiquad(samples, c) {
  const out = new Float32Array(samples.length);
  let x1 = 0, x2 = 0, y1 = 0, y2 = 0;
  for (let i = 0; i < samples.length; i++) {
    const x = samples[i];
    const y = c.b0 * x + c.b1 * x1 + c.b2 * x2 - c.a1 * y1 - c.a2 * y2;
    x2 = x1; x1 = x; y2 = y1; y1 = y;
    out[i] = y;
  }
  return out;
}

export function measureEnergy(samples, bandMode = 'guitar') {
  let s = samples;
  if (bandMode === 'guitar') {
    s = runBiquad(s, makeBiquad('hpf', 100, 0.707));
    s = runBiquad(s, makeBiquad('lpf', 5000, 0.707));
  }
  let sum = 0;
  let peak = 0;
  for (let i = 0; i < samples.length; i++) {
    const v = s[i];
    sum += v * v;
    const a = Math.abs(samples[i]);
    if (a > peak) peak = a;
  }
  return { energy: sum, rmsDb: 10 * Math.log10(Math.max(sum / samples.length, 1e-12)), peak };
}

/**
 * ターゲット IR を基準 IR（または基準エネルギー値）にゲインマッチする
 * @param {Float32Array} targetSamples
 * @param {Float32Array|{energy:number}} reference
 * @param {{mode?:'guitar'|'broadband', trimDb?:number, preventClip?:boolean}} opts
 */
export function computeIrGainMatch(targetSamples, reference, opts = {}) {
  const mode = opts.mode || 'guitar';
  const trimDb = Number.isFinite(opts.trimDb) ? opts.trimDb : 0;
  const preventClip = opts.preventClip ?? false;

  const targetStats = measureEnergy(targetSamples, mode);
  const refStats = (reference instanceof Float32Array)
    ? measureEnergy(reference, mode)
    : { energy: reference.energy, rmsDb: 10 * Math.log10(Math.max(reference.energy / IR_SAMPLES, 1e-12)), peak: 0 };

  const matchDb = (targetStats.energy > 1e-12 && refStats.energy > 1e-12)
    ? 10 * Math.log10(refStats.energy / targetStats.energy)
    : 0;
  let appliedDb = matchDb + trimDb;
  let gainLin = Math.pow(10, appliedDb / 20);
  let predictedPeak = targetStats.peak * gainLin;
  let clipped = predictedPeak > 0.995;

  if (preventClip && clipped && targetStats.peak > 1e-8) {
    gainLin = 0.985 / targetStats.peak;
    appliedDb = 20 * Math.log10(gainLin);
    predictedPeak = targetStats.peak * gainLin;
    clipped = false;
  }

  const matchedSamples = new Float32Array(targetSamples.length);
  for (let i = 0; i < targetSamples.length; i++) {
    matchedSamples[i] = targetSamples[i] * gainLin;
  }
  const afterStats = measureEnergy(matchedSamples, mode);

  return {
    samples: matchedSamples,
    targetEnergy: targetStats.energy,
    refEnergy: refStats.energy,
    matchDb,
    appliedDb,
    gainLin,
    beforePeak: targetStats.peak,
    afterPeak: afterStats.peak,
    afterEnergy: afterStats.energy,
    energyRatio: refStats.energy > 1e-12 ? afterStats.energy / refStats.energy : 1,
    clipped,
  };
}

/**
 * 1024 点 Radix-2 FFT で周波数特性 dB カーブを算出 (0..512 ビン)
 */
export function computeIrSpectrumDb(samples) {
  const N = IR_SAMPLES;
  const re = new Float32Array(N);
  const im = new Float32Array(N);
  for (let i = 0; i < Math.min(N, samples.length); i++) re[i] = samples[i];

  // Bit-reversal permutation
  for (let i = 1, j = 0; i < N; i++) {
    let bit = N >> 1;
    for (; j & bit; bit >>= 1) j ^= bit;
    j ^= bit;
    if (i < j) {
      const tr = re[i]; re[i] = re[j]; re[j] = tr;
    }
  }
  for (let len = 2; len <= N; len <<= 1) {
    const ang = (-2 * Math.PI) / len;
    const wlenRe = Math.cos(ang);
    const wlenIm = Math.sin(ang);
    for (let i = 0; i < N; i += len) {
      let wRe = 1, wIm = 0;
      const half = len >> 1;
      for (let j = 0; j < half; j++) {
        const uRe = re[i + j], uIm = im[i + j];
        const vRe = re[i + j + half] * wRe - im[i + j + half] * wIm;
        const vIm = re[i + j + half] * wIm + im[i + j + half] * wRe;
        re[i + j] = uRe + vRe;
        im[i + j] = uIm + vIm;
        re[i + j + half] = uRe - vRe;
        im[i + j + half] = uIm - vIm;
        const nxtRe = wRe * wlenRe - wIm * wlenIm;
        wIm = wRe * wlenIm + wIm * wlenRe;
        wRe = nxtRe;
      }
    }
  }

  const bins = new Float32Array(N / 2);
  for (let k = 0; k < N / 2; k++) {
    const mag = Math.hypot(re[k], im[k]);
    bins[k] = 20 * Math.log10(Math.max(mag, 1e-6));
  }
  return bins;
}
