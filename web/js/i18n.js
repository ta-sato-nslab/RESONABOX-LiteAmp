// JA / EN bilingual dictionary & helpers for LiteAmp Web Utility.

const STORAGE_KEY = 'liteamp.lang';

export const DICT = {
  ja: {
    'title.midiIn': 'USB MIDI 入力ポート',
    'title.midiOut': 'USB MIDI 出力ポート',
    'title.refreshPorts': 'MIDIポート再検索',
    'btn.connUsb': 'USB MIDI 接続',
    'btn.connBle': 'Bluetooth MIDI (Chrome)',
    'btn.connDemo': 'デモ起動',
    'btn.disconnect': '切断',
    'status.disconnected': '未接続（USB MIDI / Chrome Bluetooth MIDI / デモから選択）',
    'status.connected': '{label} 接続中',
    'status.noPort': '(ポート無し)',
    'btn.quickSave': '本体へ保存',

    'tab.tone': 'TONE 編集',
    'tab.eq': '4-BAND EQ',
    'tab.models': 'NAM / IR 入れ替え & ゲインマッチ',
    'tab.global': 'グローバル設定 & 5-Band EQ',

    'preset.barLabel': 'PRESETS (2CH + CAB / EQ共通)',
    'preset.selectTitle': 'プリセットスロット (P01..P16)',
    'preset.namePlaceholder': 'プリセット名 (ASCII 12文字)',
    'preset.load': '呼出',
    'preset.save': '保存',
    'preset.delete': '削除',
    'preset.export': 'JSON出力',
    'preset.import': 'JSON読込',
    'preset.emptyOption': 'P{num} (EMPTY)',
    'preset.confirmDelete': 'プリセット {label} を削除（空スロットに戻す）しますか？',
    'preset.importErrNoCh': 'ch[2] が見つかりません',
    'preset.importFail': 'JSON プリセット読込失敗: {msg}',

    'tone.sharedCab': 'SHARED CAB (A/B共通)',
    'tone.copyAB': 'A → B コピー',
    'tone.copyBA': 'B → A コピー',
    'tone.matchToggle': 'Auto Gain Match ▾',
    'tone.activateCh': 'アクティブにする',

    'match.title': 'AUTO GAIN MATCH（基準チャンネルを選んで本体処理を連動実行）',
    'match.close': '閉じる',
    'match.hint': '本体の Gain Match シーケンス（CH A 演奏 → CH B 演奏）を呼び出します。調整したい基準を選んでください。',
    'match.bToA': 'A を基準に B の Output を合わせる',
    'match.aToB': 'B を基準に A の Output を合わせる',
    'match.cancel': '中断 (Cancel)',
    'match.clear': '本体トリム解除 (Clear)',
    'match.useUsbAudio': 'USB オーディオ計測を併用し、対象 CH の OUTPUT 設定値を直接調整する',
    'match.audioInTitle': 'USB オーディオ録音入力 (RESONA BOX)',
    'match.refreshAudio': '入力更新',
    'match.noAudioIn': '(入力デバイスなし)',
    'match.audioInDefault': 'オーディオ入力 {idx}',
    'match.audioInFail': '(取得失敗)',
    'match.connectFirst': '先に RESONA BOX へ接続してください。',
    'match.dirLabelB': 'A基準 → BのOutput調整',
    'match.dirLabelA': 'B基準 → AのOutput調整',
    'match.started': '開始 ({label}): 本体の案内どおりに CH A → CH B を演奏してください...',
    'match.phase.0': '待機中',
    'match.phase.1': 'CH A を準備してください...',
    'match.phase.2': 'CH A 計測中（フレーズを演奏）',
    'match.phase.3': 'CH B へ切替中...',
    'match.phase.4': 'CH B 計測中（同じフレーズを演奏）',
    'match.phase.5': '計測完了',
    'match.phase.6': '計測失敗（入力/出力を確認）',
    'match.statusRunning': '[{target} 調整 / {ref} 基準] {phase}',
    'match.doneUsb': '完了: {target} の OUTPUT 設定値を {curDb} dB → {nextDb} dB (補正 {sign}{adjDb} dB) に調整しました。「本体へ保存」で永続化できます。',
    'match.doneUsbSilent': 'USB入力が無音だったため、本体内部トリム補正のみで完了しました（{target} を {ref} に調整）。',
    'match.doneBoxOnly': '完了: 本体側で {target} を {ref} 基準に合わせて調整しました（OUTPUT 設定値自体を変えるには USB オーディオ併用を有効にしてください）。',
    'match.failed': '計測に失敗またはキャンセルされました（入力信号または出力レベルを確認してください）。',
    'match.cleared': '本体 Gain Match トリムを解除しました。',

    'eq.title': 'POST 4-BAND EQ (A/B 共通 · LiteAmp Post)',
    'eq.enable': 'EQ 有効',
    'eq.reset': 'フラットに戻す',

    'models.slotsTitle': '実機 30 スロット & LiteAmp 枠割当',
    'models.reload': '再読込',
    'models.slotsHint': '実機の任意スロットにモデルを入れたあと、LiteAmp 内の 7 AMP枠 / 3 CAB枠 に割り当てられます。',
    'models.thSlot': 'Slot',
    'models.thName': 'モデル名',
    'models.thSize': 'サイズ',
    'models.thAction': '枠へ割当 / 操作',
    'models.unnamed': '(無名)',
    'models.empty': '(空き)',
    'models.assignPlaceholder': '枠へ割当...',
    'models.assignSlot': '{kind}枠 {num}',
    'models.useAsRef': '基準に',
    'models.namTitle': 'NAM 変換 & 入れ替え (.nam / .na2l)',
    'models.namBadge': 'A2-Lite 1871重み / 7,516 B',
    'models.namDrop': 'ここに <code>.nam</code> (A2-Lite) または <code>.na2l</code> をドロップ / クリックして選択',
    'models.labelName': '名前',
    'models.labelTargetSlot': '転送先 Slot',
    'models.labelAssign': '同時アサイン',
    'models.noAssign': '割当変更しない',
    'models.ampFrame1': 'AMP枠 1',
    'models.ampFrame2': 'AMP枠 2',
    'models.ampFrame3': 'AMP枠 3',
    'models.ampFrame4': 'AMP枠 4',
    'models.ampFrame5': 'AMP枠 5',
    'models.ampFrame6': 'AMP枠 6',
    'models.ampFrame7': 'AMP枠 7',
    'models.cabFrame1': 'CAB枠 1',
    'models.cabFrame2': 'CAB枠 2',
    'models.cabFrame3': 'CAB枠 3',
    'models.uploadNam': '実機 NAM スロットへ書き込む',
    'models.namInfo': '<strong>{format}</strong> · 48 kHz · {weights} 重み · <strong>{size} B</strong>',
    'models.errorPrefix': 'エラー: {msg}',
    'models.namUploadOk': 'Slot {slot} ({name}) への NAM 書き込みが完了しました。',
    'models.namUploadFail': 'NAM アップロード失敗: {msg}',
    'models.irTitle': 'IR 入れ替え & ブラウザ・ゲインマッチ (.wav)',
    'models.irDrop': 'ここにキャビネット IR (<code>.wav</code>) をドロップ / クリックして選択',
    'models.irTrimLabel': '先頭無音トリム',
    'models.irTrim36': '自動 (-36 dB 閾値 · 標準)',
    'models.irTrim48': '自動 (-48 dB 閾値 · 弱め)',
    'models.irTrimOff': 'トリムなし (先頭維持)',
    'models.irRefLabel': '基準 IR（ゲインマッチ比較元）',
    'models.irRefRock': '標準 Rock 基準 (E=4.7224)',
    'models.irRefDevice': '実機 IR スロットから読込',
    'models.irRefLocal': 'ローカル基準 WAV を指定',
    'models.irRefSlotLabel': '基準スロット',
    'models.irLoadRefBtn': '実機から基準 IR を読込む',
    'models.irMatchModeLabel': 'マッチ方式',
    'models.irMatchGuitar': 'ギター帯域 (100Hz–5kHz)',
    'models.irMatchBroad': '広帯域 RMS',
    'models.irManualTrimLabel': '手動微調整',
    'models.irPreventClip': 'ピーク 0 dBFS 未満に制限',
    'models.uploadIr': 'ゲインマッチ済み IR を実機へ書き込む',
    'models.downloadIrWav': '変換後 WAV 保存',
    'models.irStats': '変換: {origRate}Hz → 48kHz (先頭トリム {trimmed} smp) | 基準: {ref} | 計算マッチ: <strong>{mSign}{matchDb} dB</strong> → 適用: <strong>{aSign}{appliedDb} dB</strong> | 補正後Peak: <strong>{peak}</strong> {clipNote}',
    'models.clipWarn': '⚠ 0dBFS超過!',
    'models.refRockName': 'Rock (標準基準)',
    'models.refSlotName': '実機 Slot {slot} ({name})',
    'models.refLocalName': 'ローカル ({name})',
    'models.refLoadFail': '基準 IR の読込に失敗: {msg}',
    'models.irUploadOk': 'Slot {slot} ({name}) への IR 書き込みが完了しました。',
    'models.irUploadFail': 'IR アップロード失敗: {msg}',

    'global.title': 'RESONA BOX グローバル設定',
    'global.geqTitle': 'システム GLOBAL 5-BAND EQ',
    'global.enable': '有効',
    'global.persist': '実機へ保存 (Persist)',
    'global.btEnable': 'Bluetooth 有効',
    'global.midiChannel': '受信 MIDI チャンネル',
    'global.omni': 'OMNI (全チャンネル)',
    'global.blockFrames': 'レイテンシ (Block Frames)',

    'log.title': 'MIDI / SysEx トラフィックログ',
    'log.clear': 'クリア',

    'err.webMidiUnsupported': 'このブラウザは Web MIDI API に対応していません（Google Chrome / Edge を推奨）。',
    'err.noMidiPort': 'RESONA BOX の MIDI ポートが見つかりません。USB 接続とブラウザの MIDI 許可を確認してください。',
    'err.bleUnsupported': 'Web Bluetooth API が利用できません。Chrome / Edge で localhost または HTTPS から開いてください。',
    'demo.label': 'デモモード (仮想 RESONA BOX)',
    'err.slotEmpty': 'Slot {slot} ({want}) は空です。',
    'err.slotRange': 'スロットは 1〜30 で指定してください。',
    'err.modelTooLarge': 'モデル容量が上限を超えています。',
    'err.namNotA2Lite': 'A2-Lite (1レイヤー WaveNet) 以外のトポロジーには対応していません。',
    'err.namLayerStruct': 'RESONA BOX 非互換の A2-Lite レイヤー構造です（A2-Lite 3ch/1871重みが必要です）。',
    'err.namUnsupportedExt': 'サポート外の活性化関数またはレイヤー拡張が含まれています。',
    'err.namWeightCount': '重み数が一致しません（期待: {expected}, 実際: {actual}）。',
    'err.namNanWeight': '非数 (NaN/Inf) の重みが含まれています。',
    'err.na2lHeader': 'NA2L ヘッダ仕様が不一致です (sr={sr}, weights={count})。',
    'err.na2lTruncated': 'NA2L ファイルが途中で切れています。',
    'err.na2lCrc': 'NA2L の CRC32 が一致しません。',
    'err.namInvalidFile': '有効な .nam (JSON) または .na2l ファイルではありません。',
    'err.namSampleRate': 'サンプルレート {sr} Hz は非対応です（48000 Hz が必要）。',
    'err.namNoSubmodel': 'SlimmableContainer 内に 1871 重みの A2-Lite サブモデルが見つかりません。',
    'err.namArch': '非対応の NAM アーキテクチャです: {arch}',
    'err.wavInvalid': '有効な WAV ファイルではありません。',
    'err.wavNoChunks': 'WAV チャンク (fmt/data) が見つかりません。',
    'err.wavFormat': '未対応の WAV フォーマットです (tag={tag}, {bits}bit)。',
  },
  en: {
    'title.midiIn': 'USB MIDI Input Port',
    'title.midiOut': 'USB MIDI Output Port',
    'title.refreshPorts': 'Refresh MIDI ports',
    'btn.connUsb': 'Connect USB MIDI',
    'btn.connBle': 'Bluetooth MIDI (Chrome)',
    'btn.connDemo': 'Demo Mode',
    'btn.disconnect': 'Disconnect',
    'status.disconnected': 'Disconnected (Choose USB MIDI, Chrome Bluetooth MIDI, or Demo)',
    'status.connected': 'Connected: {label}',
    'status.noPort': '(No ports)',
    'btn.quickSave': 'Save to Box',

    'tab.tone': 'TONE',
    'tab.eq': '4-BAND EQ',
    'tab.models': 'NAM / IR & Gain Match',
    'tab.global': 'Global Settings & 5-Band EQ',

    'preset.barLabel': 'PRESETS (2CH + Shared CAB / EQ)',
    'preset.selectTitle': 'Preset Slot (P01..P16)',
    'preset.namePlaceholder': 'Preset Name (12 ASCII chars)',
    'preset.load': 'Load',
    'preset.save': 'Save',
    'preset.delete': 'Delete',
    'preset.export': 'Export JSON',
    'preset.import': 'Import JSON',
    'preset.emptyOption': 'P{num} (EMPTY)',
    'preset.confirmDelete': 'Delete preset {label} (reset to empty slot)?',
    'preset.importErrNoCh': 'Missing ch[2] array',
    'preset.importFail': 'Failed to import JSON preset: {msg}',

    'tone.sharedCab': 'SHARED CAB (CH A/B)',
    'tone.copyAB': 'Copy A → B',
    'tone.copyBA': 'Copy B → A',
    'tone.matchToggle': 'Auto Gain Match ▾',
    'tone.activateCh': 'Activate',

    'match.title': 'AUTO GAIN MATCH (Run Box Sequence from Reference Channel)',
    'match.close': 'Close',
    'match.hint': 'Starts the Box Gain Match sequence (Play CH A → Play CH B). Choose which channel to use as reference.',
    'match.bToA': 'Use CH A as Ref → Adjust CH B Output',
    'match.aToB': 'Use CH B as Ref → Adjust CH A Output',
    'match.cancel': 'Cancel',
    'match.clear': 'Clear Trim',
    'match.useUsbAudio': 'Measure via USB Audio and update target CH OUTPUT parameter directly',
    'match.audioInTitle': 'USB Audio Input (RESONA BOX)',
    'match.refreshAudio': 'Refresh Audio',
    'match.noAudioIn': '(No audio inputs)',
    'match.audioInDefault': 'Audio Input {idx}',
    'match.audioInFail': '(Unavailable)',
    'match.connectFirst': 'Connect to RESONA BOX first.',
    'match.dirLabelB': 'Ref CH A → Adjust CH B',
    'match.dirLabelA': 'Ref CH B → Adjust CH A',
    'match.started': 'Started ({label}): Follow prompts on Box and play CH A → CH B...',
    'match.phase.0': 'Idle',
    'match.phase.1': 'Get ready for CH A...',
    'match.phase.2': 'Measuring CH A (play phrase)',
    'match.phase.3': 'Switching to CH B...',
    'match.phase.4': 'Measuring CH B (play same phrase)',
    'match.phase.5': 'Complete',
    'match.phase.6': 'Failed (check I/O)',
    'match.statusRunning': '[Adjust {target} / Ref {ref}] {phase}',
    'match.doneUsb': 'Done: Adjusted {target} OUTPUT from {curDb} dB to {nextDb} dB ({sign}{adjDb} dB). Click "Save to Box" to store.',
    'match.doneUsbSilent': 'USB audio was silent; applied internal Box trim only ({target} matched to {ref}).',
    'match.doneBoxOnly': 'Done: Applied internal Box trim ({target} matched to {ref}). Enable USB audio capture to update the OUTPUT knob.',
    'match.failed': 'Measurement failed or was cancelled (check input signal or output level).',
    'match.cleared': 'Cleared Box Gain Match trim.',

    'eq.title': 'POST 4-BAND EQ (Shared CH A/B · LiteAmp Post)',
    'eq.enable': 'EQ Enabled',
    'eq.reset': 'Reset Flat',

    'models.slotsTitle': 'Device 30 Slots & LiteAmp Mapping',
    'models.reload': 'Reload',
    'models.slotsHint': 'Upload models to any of the 30 device slots, then assign them to LiteAmp\'s 7 AMP / 3 CAB slots.',
    'models.thSlot': 'Slot',
    'models.thName': 'Model Name',
    'models.thSize': 'Size',
    'models.thAction': 'Assign / Actions',
    'models.unnamed': '(Unnamed)',
    'models.empty': '(Empty)',
    'models.assignPlaceholder': 'Assign...',
    'models.assignSlot': '{kind} {num}',
    'models.useAsRef': 'Use as Ref',
    'models.namTitle': 'NAM Convert & Upload (.nam / .na2l)',
    'models.namBadge': 'A2-Lite 1871 weights / 7,516 B',
    'models.namDrop': 'Drop or click to select <code>.nam</code> (A2-Lite) or <code>.na2l</code>',
    'models.labelName': 'Name',
    'models.labelTargetSlot': 'Target Slot',
    'models.labelAssign': 'Auto-Assign',
    'models.noAssign': 'Do not reassign',
    'models.ampFrame1': 'AMP Slot 1',
    'models.ampFrame2': 'AMP Slot 2',
    'models.ampFrame3': 'AMP Slot 3',
    'models.ampFrame4': 'AMP Slot 4',
    'models.ampFrame5': 'AMP Slot 5',
    'models.ampFrame6': 'AMP Slot 6',
    'models.ampFrame7': 'AMP Slot 7',
    'models.cabFrame1': 'CAB Slot 1',
    'models.cabFrame2': 'CAB Slot 2',
    'models.cabFrame3': 'CAB Slot 3',
    'models.uploadNam': 'Upload NAM to Box Slot',
    'models.namInfo': '<strong>{format}</strong> · 48 kHz · {weights} weights · <strong>{size} B</strong>',
    'models.errorPrefix': 'Error: {msg}',
    'models.namUploadOk': 'Uploaded NAM to Slot {slot} ({name}).',
    'models.namUploadFail': 'NAM upload failed: {msg}',
    'models.irTitle': 'IR Upload & Browser Gain Match (.wav)',
    'models.irDrop': 'Drop or click to select Cabinet IR (<code>.wav</code>)',
    'models.irTrimLabel': 'Leading Silence Trim',
    'models.irTrim36': 'Auto (-36 dB threshold · Standard)',
    'models.irTrim48': 'Auto (-48 dB threshold · Gentle)',
    'models.irTrimOff': 'Off (Keep start)',
    'models.irRefLabel': 'Reference IR (for Gain Match)',
    'models.irRefRock': 'Standard Rock Ref (E=4.7224)',
    'models.irRefDevice': 'Load from Box IR Slot',
    'models.irRefLocal': 'Local Reference WAV',
    'models.irRefSlotLabel': 'Ref Slot',
    'models.irLoadRefBtn': 'Load Ref IR from Box',
    'models.irMatchModeLabel': 'Match Mode',
    'models.irMatchGuitar': 'Guitar Band (100Hz–5kHz)',
    'models.irMatchBroad': 'Broadband RMS',
    'models.irManualTrimLabel': 'Manual Trim',
    'models.irPreventClip': 'Limit peak below 0 dBFS',
    'models.uploadIr': 'Upload Gain-Matched IR to Box',
    'models.downloadIrWav': 'Download Matched WAV',
    'models.irStats': 'Converted: {origRate}Hz → 48kHz (trimmed {trimmed} smp) | Ref: {ref} | Computed: <strong>{mSign}{matchDb} dB</strong> → Applied: <strong>{aSign}{appliedDb} dB</strong> | Post Peak: <strong>{peak}</strong> {clipNote}',
    'models.clipWarn': '⚠ >0dBFS!',
    'models.refRockName': 'Rock (Standard Ref)',
    'models.refSlotName': 'Box Slot {slot} ({name})',
    'models.refLocalName': 'Local ({name})',
    'models.refLoadFail': 'Failed to load reference IR: {msg}',
    'models.irUploadOk': 'Uploaded IR to Slot {slot} ({name}).',
    'models.irUploadFail': 'IR upload failed: {msg}',

    'global.title': 'RESONA BOX Global Settings',
    'global.geqTitle': 'System GLOBAL 5-BAND EQ',
    'global.enable': 'Enabled',
    'global.persist': 'Save to Box (Persist)',
    'global.btEnable': 'Bluetooth Enabled',
    'global.midiChannel': 'Receive MIDI Channel',
    'global.omni': 'OMNI (All Channels)',
    'global.blockFrames': 'Latency (Block Frames)',

    'log.title': 'MIDI / SysEx Traffic Log',
    'log.clear': 'Clear',

    'err.webMidiUnsupported': 'This browser does not support Web MIDI API (Google Chrome / Edge recommended).',
    'err.noMidiPort': 'No RESONA BOX MIDI port found. Check USB connection and browser MIDI permission.',
    'err.bleUnsupported': 'Web Bluetooth API is unavailable. Open via localhost or HTTPS in Chrome / Edge.',
    'demo.label': 'Demo Mode (Virtual RESONA BOX)',
    'err.slotEmpty': 'Slot {slot} ({want}) is empty.',
    'err.slotRange': 'Slot must be between 1 and 30.',
    'err.modelTooLarge': 'Model size exceeds slot capacity.',
    'err.namNotA2Lite': 'Only A2-Lite (1-layer WaveNet) topology is supported.',
    'err.namLayerStruct': 'Incompatible A2-Lite layer structure (requires 3ch / 1871 weights).',
    'err.namUnsupportedExt': 'Unsupported activation function or layer extension.',
    'err.namWeightCount': 'Weight count mismatch (expected {expected}, got {actual}).',
    'err.namNanWeight': 'Model contains non-finite (NaN/Inf) weights.',
    'err.na2lHeader': 'NA2L header mismatch (sr={sr}, weights={count}).',
    'err.na2lTruncated': 'NA2L file is truncated.',
    'err.na2lCrc': 'NA2L CRC32 mismatch.',
    'err.namInvalidFile': 'Not a valid .nam (JSON) or .na2l file.',
    'err.namSampleRate': 'Unsupported sample rate {sr} Hz (48000 Hz required).',
    'err.namNoSubmodel': 'No 1871-weight A2-Lite submodel found inside SlimmableContainer.',
    'err.namArch': 'Unsupported NAM architecture: {arch}',
    'err.wavInvalid': 'Not a valid WAV file.',
    'err.wavNoChunks': 'Missing WAV fmt/data chunks.',
    'err.wavFormat': 'Unsupported WAV format (tag={tag}, {bits}-bit).',
  },
};

function detectInitialLang() {
  try {
    if (typeof location !== 'undefined') {
      const q = new URLSearchParams(location.search).get('lang');
      if (q === 'ja' || q === 'en') return q;
    }
  } catch {}
  try {
    if (typeof localStorage !== 'undefined') {
      const saved = localStorage.getItem(STORAGE_KEY);
      if (saved === 'ja' || saved === 'en') return saved;
    }
  } catch {}
  try {
    if (typeof navigator !== 'undefined' && navigator.language) {
      return /^ja/i.test(navigator.language) ? 'ja' : 'en';
    }
  } catch {}
  return 'ja';
}

let currentLang = detectInitialLang();
const listeners = new Set();

export function getLang() {
  return currentLang;
}

export function setLang(lang) {
  const next = lang === 'en' ? 'en' : 'ja';
  const changed = next !== currentLang;
  currentLang = next;
  try {
    if (typeof localStorage !== 'undefined') localStorage.setItem(STORAGE_KEY, next);
  } catch {}
  try {
    if (typeof document !== 'undefined' && document.documentElement) {
      document.documentElement.lang = next;
    }
  } catch {}
  if (changed) {
    listeners.forEach((fn) => {
      try { fn(next); } catch {}
    });
  }
  return next;
}

export function onLangChange(fn) {
  listeners.add(fn);
  return () => listeners.delete(fn);
}

export function t(key, params = {}) {
  const table = DICT[currentLang] || DICT.ja;
  const fallback = DICT.ja;
  let tpl = table[key] ?? fallback[key] ?? key;
  return String(tpl).replace(/\{(\w+)\}/g, (_, k) => (k in params ? String(params[k]) : `{${k}}`));
}

export function applyStaticI18n(root = typeof document !== 'undefined' ? document : null) {
  if (!root) return;
  try {
    if (typeof document !== 'undefined' && document.documentElement) {
      document.documentElement.lang = currentLang;
    }
  } catch {}
  root.querySelectorAll('[data-i18n]').forEach((el) => {
    el.textContent = t(el.dataset.i18n);
  });
  root.querySelectorAll('[data-i18n-html]').forEach((el) => {
    el.innerHTML = t(el.dataset.i18nHtml);
  });
  root.querySelectorAll('[data-i18n-title]').forEach((el) => {
    el.title = t(el.dataset.i18nTitle);
  });
  root.querySelectorAll('[data-i18n-placeholder]').forEach((el) => {
    el.placeholder = t(el.dataset.i18nPlaceholder);
  });
}
