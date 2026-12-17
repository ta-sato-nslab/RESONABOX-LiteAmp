# LiteAmp Box 外部 MIDI アサイン & Web ユーティリティ仕様

対象: `LiteAmp Box v1.2.1` (`org.nslab.liteamp-box`) / `LiteAmp Post v1.2.1` / HTML ユーティリティ (`web/`)

## 1. 送受信・Thru 仕様
- **受信ポート**: USB MIDI・Bluetooth MIDI (BLE-MIDI)・UART MIDI すべてを受信。
- **受信チャンネル**: 本体設定 `RESONA_SETTING_MIDI_CHANNEL` に従う（`0 = OMNI` 全チャンネル受信、`1..16` = 指定チャンネルのみ）。カスタム SysEx はチャンネル非依存で常に受信。
- **MIDI 出力（CC 送信）**: 本体のエンコーダ操作・CH 切替・プリセット切替・EQ 編集等を行うと、該当 CC（`CC 10..19`, `30..35`, `40..45`, `50..60`, `98`）を USB / BLE / UART ポートへ出力します（送信チャンネルは `RESONA_SETTING_MIDI_CHANNEL`、`OMNI` 時は CH 1）。SysEx からの操作時は送信元以外のポートへ送信し、標準 MIDI 入力由来の変更では二重送信を抑止します。
- **MIDI Thru（`SETTINGS > MIDI THRU` / 既定 OFF）**: ON の場合、非 SysEx の通常 MIDI メッセージをチャンネルフィルタ前の状態で受信ポート以外の 2 ポートへそのまま転送します（受信元へのループバックおよび SysEx の転送は行いません）。
- **リアルタイム状態同期**: `GET_STATE (0x01)` または `CC 102` を送ったポート（USB / BLE 複数同時可）を購読登録し、パラメータ変化・メーター変化時に最新の `STATE_SNAPSHOT (0x11)` を自動配信します。また Creator Lab コントローラ／Web ユーティリティは標準 MIDI CC / PC の受信にも対応しています。

## 2. Program Change (PC) アサイン

| `PC 番号` | 動作 | 備考 |
|---:|---|---|
| `0` | CH A に切り替え | オートゲインマッチ測定中は無視 |
| `1` | CH B に切り替え | オートゲインマッチ測定中は無視 |
| `2`〜`31` | アクティブ CH の NAM スロット `1`〜`30` を選択（AMP ON） | `2`→Slot 1、`31`→Slot 30 |
| `32` | アクティブ CH の AMP を OFF | スロット番号は保持 |

## 3. Control Change (CC) アサイン

### 3-1. システム・共通コントロール
| CC# | パラメータ | 値域とマッピング | 備考 |
|---:|---|---|---|
| `10` | Active CH | `0..63`=CH A / `64..127`=CH B | `CC 64` / `CC 80` と互換 |
| `11` | Shared Cab | `0..29`=IR スロット `1..30` (CAB ON) / `30..127`=CAB OFF | A/B 共通（OFF 時はスロット保持） |
| `12` | Output Mute | `0..63`=解除 / `64..127`=MUTE | 状態指定 |
| `13` | Config Bypass | `0..63`=OFF / `64..127`=DRY BYPASS | |
| `14` | Persistent Save | `64..127` で現在状態を本体フラッシュへ保存 | |
| `15` | Copy Tone | `0..63`=A→B コピー / `64..127`=B→A コピー | |
| `16` | Auto Gain Match | `0`=キャンセル / `1`=補正解除 / `2`・`64..95`=A基準でB調整 / `3`・`96..127`=B基準でA調整 | |
| `17` | Preset Load | `0..15` でプリセット `P01..P16` を呼出（2ch + Cab + ActiveCH のみ） | 空スロット・Gain Match中は無視 |
| `18` | Preset Save | `0..15` で現在トーンを `P01..P16` へ保存（既存名維持/未命名時デフォルト） | |
| `19` | MIDI Thru | `0..63`=OFF / `64..127`=ON | 非 SysEx メッセージを他ポートへ透過転送 |
| `26` / `36` / `46` | AMP ON/OFF | `0..63`=OFF / `64..127`=ON | `26`: Active CH, `36`: CH A, `46`: CH B |
| `27` | Shared CAB ON/OFF | `0..63`=OFF / `64..127`=ON | A/B 共通 Cab バイパス |
| `28` / `29` | CH A / B アクセント色 | `0`=AUTO, `1`=RED, `2`=BLUE, `3`=GREEN, `4`=YELLOW, `5`=PURPLE | `28`: CH A, `29`: CH B（明示設定は同モデル白色より優先） |
| `64`, `80` | Active CH (互換) | `0..63`=CH A / `64..127`=CH B | `CC 10` の別名 |
| `81` | Mute トグル (互換) | `64..127` でトグル | |
| `102` | 全状態 SysEx 要求 | 任意の値で `STATE_SNAPSHOT (0x11)` を返信 | 双方向同期開始 |

### 3-2. チャンネル別パラメータ（Active CH: `20..26` / CH A 固定: `30..36` / CH B 固定: `40..46`）

| オフセット | Active CH | CH A | CH B | 項目 | 値域マッピング |
|---:|---:|---:|---:|---|---|
| `+0` | `20` | `30` | `40` | NAM スロット選択 | `0..29`=Slot `1..30` (AMP ON)、`30..127`=AMP OFF（スロット保持） |
| `+1` | `21` | `31` | `41` | Noise Gate | `0`=OFF、`1..127` → `-79..-0 dB` (`gate_tenths 0..800`) |
| `+2` | `22` | `32` | `42` | Input Gain | `0..127` → `-24.0..+12.0 dB` (`val=85` が `0.0 dB`) |
| `+3` | `23` | `33` | `43` | Output Level | `0..127` → OutputTaper `0..1000` permille (`val=102` が `0.0 dB`) |
| `+4` | `24` | `34` | `44` | Color | `0..127` → `-100..+100%` (`val=64` が `OFF (0%)`) |
| `+5` | `25` | `35` | `45` | Analog Delay | `0..127` → `0..100%` (`val=0` が `OFF`) |
| `+6` | `26` | `36` | `46` | AMP ON/OFF | `0..63`=OFF / `64..127`=ON |

### 3-3. Post 4-Band EQ (`50..60`, A/B 共通)
| CC# | 項目 | 範囲 | マッピング |
|---:|---|---|---|
| `50` | 4-Band EQ ON/OFF | ON / OFF | `0..63`=OFF / `64..127`=ON |
| `51` | Low Shelf Freq | `20..500 Hz` | 対数スケール |
| `52` | Low Shelf Gain | `-12.0..+12.0 dB` | `val=64` が `0.0 dB`（0.5 dB 単位） |
| `53` | High Shelf Freq | `1000..16000 Hz` | 対数スケール |
| `54` | High Shelf Gain | `-12.0..+12.0 dB` | `val=64` が `0.0 dB` |
| `55` | Mid 1 Freq | `40..12000 Hz` | 対数スケール |
| `56` | Mid 1 Gain | `-12.0..+12.0 dB` | `val=64` が `0.0 dB` |
| `57` | Mid 1 Q | `0.3..8.0` | リニア (`3..80`) |
| `58` | Mid 2 Freq | `40..12000 Hz` | 対数スケール |
| `59` | Mid 2 Gain | `-12.0..+12.0 dB` | `val=64` が `0.0 dB` |
| `60` | Mid 2 Q | `0.3..8.0` | リニア (`3..80`) |

### 3-4. 本体のグローバル設定 (`90..98`)
| CC# | プラットフォーム設定 ID | 項目 | 値域 |
|---:|---|---|---|
| `90` | `RESONA_SETTING_VOLUME` | Master Volume | `0..100` |
| `91` | `RESONA_SETTING_BYPASS` | Global Dry Bypass | `0..63`=OFF / `64..127`=ON |
| `92` | `RESONA_SETTING_INPUT_GAIN` | Hardware Input Gain | `0..127` → `-20..+20 dB` (`val=64` が `0 dB`) |
| `93` | `RESONA_SETTING_LOOPBACK` | USB Loopback | `0..63`=OFF / `64..127`=ON |
| `94` | `RESONA_SETTING_USB_VOLUME` | USB Audio Volume | `0..100` |
| `95` | `RESONA_SETTING_BT_ENABLE` | Bluetooth Enable | `0..63`=OFF / `64..127`=ON |
| `96` | `RESONA_SETTING_BT_VOLUME` | Bluetooth Volume | `0..100` |
| `97` | `RESONA_SETTING_MIDI_CHANNEL` | MIDI 受信チャンネル | `0`=OMNI、`1..16`=CH 1..16 |
| `98` | `RESONA_SETTING_BLOCK_FRAMES` | ブロックサイズ (遅延) | `0`=64 / `1`=128 / `2..127`=256 frames |

---

## 4. カスタム SysEx プロトコル (`F0 7D 4C 41 <cmd> ... F7`)
ファームウェア予約ヘッダ (`F0 7D 4E 43`) とは独立した非商用 ID `7D 4C 41` (`"LA"`) を使用。

| Cmd | 方向 | 名称 | ペイロードと動作 |
|---:|---|---|---|
| `0x01` | Host → Box | `GET_STATE` | 空。`0x11` で全状態を返送し、双方向自動プッシュ同期を有効化 |
| `0x02` | Host → Box | `SET_SLOT_MAP` *(非推奨)* | 30スロット直接選択への移行に伴い互換維持（`0x11` 返信のみ） |
| `0x03` | Host → Box | `SET_EXACT_PARAM` | `[target_id, lo7, hi7]` (14-bit 符号付き整数)。量子化誤差ゼロの精密設定 |
| `0x04` | Host → Box | `SET_GLOBAL_EQ` | `pack7([enabled, b0..b4(+30), level(+24), persist])` で本体 5-Band EQ を変更 |
| `0x05` | Host → Box | `RESCAN_MODELS` | モデル再スキャン＋音声エンジン再構築＋`0x11` 返信（モデル転送完了後に呼ぶ） |
| `0x06` | Host → Box | `GET_PRESETS` | 空。`0x12` (`PRESET_LIST`) で全 16 プリセット一覧を返送 |
| `0x07` | Host → Box | `SAVE_PRESET_NAMED` | `[idx(0..15), ascii...]`（最大12文字）。現在 2ch+Cab+ActiveCH を保存し `0x11` と `0x12` を返信 |
| `0x08` | Host → Box | `LOAD_PRESET` | `[idx(0..15)]`。保存済みプリセットを呼び出し `0x11` と `0x12` を返信（EQ/色設定は維持） |
| `0x09` | Host → Box | `DELETE_PRESET` | `[idx(0..15)]`。該当スロットを空に初期化し `0x12` を返信 |
| `0x0A` | Host → Box | `SET_NAM_COLOR` | `[slot(0..29), color(0..4)]` でスロット別デフォルト色を変更、または `[0x7F]` で全 30 スロットを初期値へリセット（フラッシュ保存後 `0x11` 返信） |
| `0x11` | Box → Host | `STATE_SNAPSHOT` | `pack7(91 bytes)` (protocol v3)。`raw[2]`=`cab_slot`, `raw[3]`=block/cab_en/amp0_en/amp1_en, `raw[50..53]`/`[54..57]`=`nam/ir_used_mask`, `raw[58..59]`=`ch_color[0..1]`, `raw[76..90]`=`nam_color[0..29]` (4-bit packed) 等 |
| `0x12` | Box → Host | `PRESET_LIST` | `pack7(257 bytes)`。`raw[0]`=`active_preset(0..15)`、以降 16×16B (`[flags(valid|cab_en<<1|amp0_en<<2|amp1_en<<3), active_ch|(ch1_amp<<1), cab_slot, ch0_amp, name[12]]`) |

### `SET_EXACT_PARAM (0x03)` の `target_id` 一覧
- `0..5`: CH A (`0:amp(0..29=ON, 30=OFF), 1:gate_tenths(0..800), 2:input_tenths(-240..120), 3:out_permille(0..1000), 4:color_pct(-100..100), 5:delay_pct(0..100)`)
- `6..11`: CH B（同順）
- `12`: Shared Cab Slot (`0..29=ON, 30=OFF`) / `13`: Active CH (`0..1`) / `14`: Mute (`0..1`) / `15`: Config Bypass (`0..1`) / `16`: 4-Band EQ Enable (`0..1`)
- `17..26`: Post 4-Band EQ (`eq[0..9]`, 実値そのまま)
- `27..35`: Global Settings (`RESONA_SETTING_VOLUME(1)..BLOCK_FRAMES(9)`)
- `36`: MIDI Thru (`0=OFF, 1=ON`)
- `37` / `38`: CH A / CH B `amp_enabled` (`0=OFF, 1=ON`)
- `39`: Shared `cab_enabled` (`0=OFF, 1=ON`)
- `40` / `41`: `ch_color[0]` / `ch_color[1]` (`0=AUTO, 1=RED, 2=BLUE, 3=GREEN, 4=YELLOW, 5=PURPLE`)

---

## 5. HTML ユーティリティアプリ (`web/`) の使い方

### 起動手順（ローカル / GitHub Pages）

#### GitHub Pages で使う場合（推奨）
- GitHub リポジトリの **Settings → Pages → Build and deployment → Source** を **GitHub Actions** に設定すると、[`.github/workflows/pages.yml`](../.github/workflows/pages.yml) により `web/` ディレクトリが自動公開されます。
- 公開 URL（`https://<user>.github.io/RESONABOX-LiteAmp/`）は HTTPS 配信となるため、ローカルサーバーを立てずに Chrome の Web MIDI / Bluetooth MIDI 機能をそのまま利用できます。

#### ローカルサーバーで起動する場合
Chrome の Web MIDI API / Web Bluetooth API は `localhost` または `https` 上でのみ動作するため、ローカルサーバー経由で開きます。

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File f:\ResonaBox\scripts\start-utility.ps1
```
（実機無しで UI・変換を試す場合は `-Demo` オプションを付けます）

### USB MIDI / Bluetooth MIDI 接続
- **USB MIDI**: 「USB MIDI 接続」をクリック（`Resona Box` ポートを自動選択、システム MIDI 許可を「許可」）。
- **Bluetooth MIDI (Chrome)**: 本体の Bluetooth が ON の状態で「Bluetooth MIDI (Chrome)」をクリックし、一覧から `Resona Box Midi` を選択してペアリング。

### 同梱モデル導入・NAM / IR 入れ替えとブラウザ内ゲインマッチ
1. **同梱 7 NAM / 3 IR のインストール (`web/assets/models/`)**:
   - リポジトリには変換済みの `.na2l` (7,516 B × 7) および `.bin` (4,096 B × 3) のみを保持しており、Web ユーティリティの「LiteAmp 同梱モデル インストール」カードから **任意スロット上書き（個別）／空きスロット自動配置／開始スロット指定連番上書き（一括）** で実機へ書き込めます。
2. **カスタム NAM 入れ替え**: `.nam`（48 kHz A2-Lite 1871重み / `SlimmableContainer` 対応）または `.na2l` をドロップするとブラウザ内で即時に `NA2L (7,516 B)` へ変換し、`ResonaBridge` 経由で任意スロットへ直接転送します。
3. **IR 入れ替え & ゲインマッチ**:
   - `.wav` をドロップするとブラウザ内で 48 kHz モノラル変換＋先頭無音自動トリム＋1024 サンプル切り出しを実行。
   - **基準 IR**（標準 Rock 基準 / 実機任意スロットから直接取得 / ローカル WAV）とのエネルギー差を「ギター帯域 (100Hz–5kHz)」または「広帯域 RMS」で自動算出し、波形と FFT 周波数特性を重ねて確認できます。
   - そのまま任意スロットへ書き込み、全 30 スロットから即座に選択できます（NAM スロットごとの 5 色デフォルトカラー設定も同画面の「実機 30 スロット一覧」から変更可能）。
