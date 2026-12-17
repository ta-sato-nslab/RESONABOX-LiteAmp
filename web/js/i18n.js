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
    'tab.models': 'NAM / IR & カラー管理',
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
    'tone.cabOn': 'CAB: ON',
    'tone.cabOff': 'CAB: OFF',
    'tone.ampOn': 'AMP: ON',
    'tone.ampOff': 'AMP: OFF',
    'tone.copyAB': 'A → B コピー',
    'tone.copyBA': 'B → A コピー',
    'tone.activateCh': 'アクティブにする',
    'tone.activeBadge': 'ACTIVE',
    'tone.listOpen': '一覧 ({count}) ▾',
    'tone.listClose': '閉じる ▴',
    'tone.prevSlot': '前のスロット',
    'tone.nextSlot': '次のスロット',
    'tone.noModelsHint': '実機に保存されたモデルが見つかりません（全30スロットから番号指定で選択できます）。',

    'eq.title': 'POST 4-BAND EQ (A/B 共通 · LiteAmp Post)',
    'eq.enable': 'EQ 有効',
    'eq.reset': 'フラットに戻す',

    'models.slotsTitle': '実機 30 スロット一覧 & スロット別カラー',
    'models.reload': '再読込',
    'models.resetColors': '色を初期値に戻す',
    'models.slotsHint': '実機全30スロットの NAM / IR を直接選択できます。NAM スロットごとのデフォルト色（赤/青/緑/黄/紫）もここから変更可能です。',
    'models.thSlot': 'Slot',
    'models.thName': 'モデル名',
    'models.thSize': 'サイズ',
    'models.thColor': 'デフォルト色',
    'models.thAction': '操作',
    'models.unnamed': '(無名)',
    'models.empty': '(空き)',
    'models.setChA': 'CH A へ',
    'models.setChB': 'CH B へ',
    'models.setCab': 'CAB へ',
    'models.useAsRef': '基準に',
    'models.bundledTitle': 'LiteAmp 同梱モデル インストール (7 NAM / 3 IR)',
    'models.bundledBadge': '変換済み .na2l / .bin',
    'models.subtabBundled': '同梱モデル (10)',
    'models.subtabNam': 'カスタム NAM',
    'models.subtabIr': 'カスタム IR & ゲインマッチ',
    'models.bundledSingleSection': '単体スロット書き込み',
    'models.bundledBatchSection': '一括インストール',
    'models.badgeA': 'A',
    'models.badgeB': 'B',
    'models.badgeCab': 'CAB',
    'models.bundledHint': 'Creator Lab からのアプリ通常インストールでは実機 NAM / IR は自動書き込みされません。以下から任意のスロットへ同梱モデルをインストールできます（既存スロットを上書きする場合は事前バックアップを推奨）。',
    'models.bundledOneNamLabel': '同梱 NAM (7種)',
    'models.bundledOneIrLabel': '同梱 IR (3種)',
    'models.bundledOverwriteOne': '指定スロットへ上書き',
    'models.bundledPlacement': '一括配置方式',
    'models.bundledModeEmpty': '空きスロットへ自動配置（既存モデル保護）',
    'models.bundledModeRange': '開始スロットから連番上書き',
    'models.bundledNamStart': 'NAM 開始 Slot',
    'models.bundledIrStart': 'IR 開始 Slot',
    'models.bundledInstallNams': '同梱 NAM 一括 (7)',
    'models.bundledInstallIrs': '同梱 IR 一括 (3)',
    'models.bundledInstallAll': 'すべて一括 (7 NAM + 3 IR)',
    'models.bundledConfirmOverwrite': '以下の既存スロットを上書きします。よろしいですか？\n{list}',
    'models.bundledNotEnoughEmpty': '空きスロットが不足しています（必要: {need}、空き: {avail}）。空きを作るか「開始スロットから連番上書き」を選択してください。',
    'models.bundledInstalling': '転送中 ({done}/{total}): {name} → Slot {slot}...',
    'models.bundledDone': 'インストール完了 ({count} 件)',
    'models.bundledFail': '同梱モデル転送失敗: {msg}',
    'models.namTitle': 'NAM 変換 & 入れ替え (.nam / .na2l)',
    'models.namBadge': 'A2-Lite 1871重み / 7,516 B',
    'models.namDrop': 'ここに <code>.nam</code> (A2-Lite) または <code>.na2l</code> をドロップ / クリックして選択',
    'models.labelName': '名前',
    'models.labelTargetSlot': '転送先 Slot',
    'models.selectAfterUpload': '書込後に選択する',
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
    'global.secApp': 'LiteAmp アプリ設定',
    'global.secDevice': 'RESONA BOX 本体設定',
    'global.geqTitle': 'システム GLOBAL 5-BAND EQ',
    'global.enable': '有効',
    'global.persist': '実機へ保存 (Persist)',
    'global.btEnable': 'Bluetooth 有効',
    'global.midiChannel': '受信 MIDI チャンネル',
    'global.midiThru': 'MIDI Thru (USB ⇄ BLE ⇄ UART)',
    'global.omni': 'OMNI (全チャンネル)',
    'global.blockFrames': 'レイテンシ (Block Frames)',
    'global.chAColor': 'CH A アクセント色',
    'global.chBColor': 'CH B アクセント色',
    'color.auto': 'AUTO (スロット色 / 同モデルCH B白)',
    'color.red': 'RED (赤)',
    'color.blue': 'BLUE (青)',
    'color.green': 'GREEN (緑)',
    'color.yellow': 'YELLOW (黄)',
    'color.purple': 'PURPLE (紫)',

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
    'tab.models': 'NAM / IR & Colors',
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
    'tone.cabOn': 'CAB: ON',
    'tone.cabOff': 'CAB: OFF',
    'tone.ampOn': 'AMP: ON',
    'tone.ampOff': 'AMP: OFF',
    'tone.copyAB': 'Copy A → B',
    'tone.copyBA': 'Copy B → A',
    'tone.activateCh': 'Activate',
    'tone.activeBadge': 'ACTIVE',
    'tone.listOpen': 'List ({count}) ▾',
    'tone.listClose': 'Hide ▴',
    'tone.prevSlot': 'Previous slot',
    'tone.nextSlot': 'Next slot',
    'tone.noModelsHint': 'No stored models reported yet (you can still choose slots 1–30 from the dropdown).',

    'eq.title': 'POST 4-BAND EQ (Shared CH A/B · LiteAmp Post)',
    'eq.enable': 'EQ Enabled',
    'eq.reset': 'Reset Flat',

    'models.slotsTitle': 'Device 30 Slots & Per-Slot Accent Colors',
    'models.reload': 'Reload',
    'models.resetColors': 'Reset Default Colors',
    'models.slotsHint': 'LiteAmp can pick any model across all 30 device NAM/IR slots. Customize each NAM slot\'s default accent color (Red/Blue/Green/Yellow/Purple) here.',
    'models.thSlot': 'Slot',
    'models.thName': 'Model Name',
    'models.thSize': 'Size',
    'models.thColor': 'Default Color',
    'models.thAction': 'Actions',
    'models.unnamed': '(Unnamed)',
    'models.empty': '(Empty)',
    'models.setChA': 'Set CH A',
    'models.setChB': 'Set CH B',
    'models.setCab': 'Set CAB',
    'models.useAsRef': 'Use as Ref',
    'models.bundledTitle': 'Install Bundled LiteAmp Models (7 NAM / 3 IR)',
    'models.bundledBadge': 'Pre-converted .na2l / .bin',
    'models.subtabBundled': 'Bundled Models (10)',
    'models.subtabNam': 'Custom NAM',
    'models.subtabIr': 'Custom IR & Gain Match',
    'models.bundledSingleSection': 'Single Slot Install',
    'models.bundledBatchSection': 'Batch Install',
    'models.badgeA': 'A',
    'models.badgeB': 'B',
    'models.badgeCab': 'CAB',
    'models.bundledHint': 'Normal Creator Lab app installs do not write NAM/IR models automatically. Install any bundled model to any Box slot below (back up existing models before overwriting).',
    'models.bundledOneNamLabel': 'Bundled NAM (7)',
    'models.bundledOneIrLabel': 'Bundled IR (3)',
    'models.bundledOverwriteOne': 'Write to Slot',
    'models.bundledPlacement': 'Batch Placement',
    'models.bundledModeEmpty': 'Auto-place in empty slots (preserve existing)',
    'models.bundledModeRange': 'Sequential overwrite from start slot',
    'models.bundledNamStart': 'NAM Start Slot',
    'models.bundledIrStart': 'IR Start Slot',
    'models.bundledInstallNams': 'Install All NAMs (7)',
    'models.bundledInstallIrs': 'Install All IRs (3)',
    'models.bundledInstallAll': 'Install All (7 NAM + 3 IR)',
    'models.bundledConfirmOverwrite': 'Overwrite the following populated slots on your Box?\n{list}',
    'models.bundledNotEnoughEmpty': 'Not enough empty slots (need {need}, available {avail}). Free slots or switch to sequential overwrite.',
    'models.bundledInstalling': 'Uploading ({done}/{total}): {name} → Slot {slot}...',
    'models.bundledDone': 'Installed {count} model(s).',
    'models.bundledFail': 'Bundled install failed: {msg}',
    'models.namTitle': 'NAM Convert & Upload (.nam / .na2l)',
    'models.namBadge': 'A2-Lite 1871 weights / 7,516 B',
    'models.namDrop': 'Drop or click to select <code>.nam</code> (A2-Lite) or <code>.na2l</code>',
    'models.labelName': 'Name',
    'models.labelTargetSlot': 'Target Slot',
    'models.selectAfterUpload': 'Select on active CH/CAB after upload',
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
    'global.secApp': 'LiteAmp App Settings',
    'global.secDevice': 'RESONA BOX Device Settings',
    'global.geqTitle': 'System GLOBAL 5-BAND EQ',
    'global.enable': 'Enabled',
    'global.persist': 'Save to Box (Persist)',
    'global.btEnable': 'Bluetooth Enabled',
    'global.midiChannel': 'Receive MIDI Channel',
    'global.midiThru': 'MIDI Thru (USB ⇄ BLE ⇄ UART)',
    'global.omni': 'OMNI (All Channels)',
    'global.blockFrames': 'Latency (Block Frames)',
    'global.chAColor': 'CH A Accent Color',
    'global.chBColor': 'CH B Accent Color',
    'color.auto': 'AUTO (Slot Color / White if Same-Amp CH B)',
    'color.red': 'RED',
    'color.blue': 'BLUE',
    'color.green': 'GREEN',
    'color.yellow': 'YELLOW',
    'color.purple': 'PURPLE',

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
