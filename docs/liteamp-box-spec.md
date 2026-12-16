# LiteAmp for RESONA BOX 再構成・仕様検討書

`F:\Codex\LiteAmp` の要求仕様・現行ソースコード（VST3 / Standalone / Pro）および内蔵アセットを調査し、**LIVTRA RESONA BOX** 向けの専用 Box App として再構成するための仕様と実装方針をまとめました。

---

## 1. 現行 LiteAmp の調査サマリと実機互換性

### 1.1 コンセプトと現行実装の特徴
`REQUIREMENTS.md` の初期仕様から、実際のコード（[LiteAmp.cpp](file:///F:/Codex/LiteAmp/src/LiteAmp/LiteAmp.cpp) / [LiteAmp.h](file:///F:/Codex/LiteAmp/src/LiteAmp/LiteAmp.h)）ではさらに実用的な進化が入っています。

- **世界観**: 4U ラック機材を思わせる横長ダーク UI、`Chakra Petch` フォント統一、選択 AMP ごとに変化するネオンアクセントカラー。
- **現行の信号経路（`LiteAmp.cpp` 準拠）**:
  1. **Input Peak 計測 ＆ 1ノブ Gate**（入力ゲイン前段で判定することで、`INPUT` を変えてもゲート閾値がズレない設計。Attack 2ms / Release 80ms、閉鎖時に赤ランプ点灯）
  2. **Input / Gain**（`-24` 〜 `+12 dB`）
  3. **Input 連動 Pre-NAM EQ**（ベース用の `GreatBasspre` を除く 6 モデルで動作。`0 dB` でフラット、`+12 dB` に向けて 200 Hz HPF + 2 kHz ピーク + 5.8 kHz LPF が掛かり歪み前のロー膨らみを自動制御。マイナス時は 2 kHz を軽く補ってハイ落ちを防止）
  4. **NAM 推論**（48 kHz・7 モデル）
  5. **IR 固定レベル補正 ＆ CAB IR**（`Rock: 0 dB` / `Straight: 0 dB` / `Vintage: -2 dB` / **`CAB OFF`** 対応）
  6. **正負双方向 COLOR EQ**（`-100%` 〜 `+100%`、`0%` は完全ハードバイパス。`+` 側は HPF + 420 Hz カット + 3.2 kHz ブーストですっきり、`−` 側は LPF + HPF でウォーム／ローファイ寄り）
  7. **1ノブ Analog-style Delay**（`0` 〜 `100%`、`0%` は完全バイパス。Time 250〜650ms・フィードバック・ハイカット減衰・Wet 量を 1 ノブで音楽的に連動）
  8. **セーフティトリム ＆ 非線形 Output Taper**（常時 `-5 dB` ＋ CAB ON 時は追加 `-5 dB`＝計 `-10 dB`、CAB OFF 時は `-5 dB`。`-24 〜 0 dB` の実用域を広く取った `OutputTaper`）
  9. **スタンドアロン機能**: クロマチック・チューナー（ミュート連動）、プリセット管理、レイテンシ表示。

### 1.2 アセットの実機変換テスト結果（検証済み）
手元の `resona-lab models convert` でオフライン変換テストを実施し、**全アセットが RESONA BOX ネイティブ形式へそのまま変換可能** であることを確認しました。

| アセット種別 | 内蔵数 | 元形式 | 実機変換後サイズ | 合計容量 |
| :--- | :---: | :--- | :---: | :---: |
| **NAM アンプモデル** | 7 種 | `SlimmableContainer` v0.7.0 (48 kHz, ~308 KB) | **7,516 B** (`.na2l`) | **約 51.4 KiB** |
| **CAB IR** | 3 種 | Mono WAV (48 kHz / 32-bit float / 1s, 192 KB) | **4,096 B** (`.ir`) | **12.0 KiB** |
| **フォント** | 1 系統 | `ChakraPetch-*.ttf` (SIL OFL 1.1) | `sdk/tools/font.py` で C ヘッダ化可能 | App 内蔵 |

> [!TIP]
> 320 × 172 px の横長カラー液晶は、もともと「4U ラック風の横長プロポーション」で作られた LiteAmp のレイアウト比率と非常に相性が良く、`Chakra Petch` フォントとネオンアクセントカラーをそのまま実機画面上で再現できます。

---

## 2. システムアーキテクチャ方針（2ch アンプヘッド ＋ 共通 Cab 即時切替）

RESONA SDK の **App Effect Graph（`<resona/effects.hpp>`）** を活かし、**「CH A / CH B 独立の Pre + NAM（同一アンプモデルの重複選択も可）」→「共通 Cab IR（または OFF）」→「後段 Post」** という、実機の 2ch アンプヘッド＋単一キャビネットと同じ合理的アーキテクチャを採用します。

```mermaid
flowchart LR
    IN["Guitar In"] --> T["Tuner Tap\n(Mute Switch)"]

    T --> PRE_A["CH A: liteamp-pre\n(Gate A / Input A / PreEQ A)"]
    PRE_A --> NAM_A["CH A: Factory NAM\n(同一AMP選択も可)"]

    T --> PRE_B["CH B: liteamp-pre\n(Gate B / Input B / PreEQ B)"]
    NAM_B["CH B: Factory NAM\n(同一AMP選択も可)"]
    PRE_B --> NAM_B

    NAM_A -->|"Active / Crossfade"| CAB["共通 Factory Cab\n(Rock / Straight / Vintage\nまたは Bypass)"]
    NAM_B -->|"Standby / Crossfade"| CAB

    CAB --> POST["共通 liteamp-post\n(IR補正 / Ch別 COLOR・DELAY・OUTPUT\nスムーズ補間 / Safety Trim / Out Peak)"]
    POST --> OUT["Main Out (L/R)\n& USB Capture"]
```

### Cab・Post 共通化のメリット
- **DSP / RAM 負荷の大幅削減**: 重い Cab IR 畳み込みとディレイバッファが 1 基分で済むため、`NAM × 2` のフル並列常時駆動が CPU バジェット内に収まる余裕が大きく広がります。
- **同一アンプヘッドでの 2ch 運用**: CH A と CH B に **同じアンプモデル（例：両方 `SonicDrive`）** を選び、「CH A＝Input 低めのクランチ」「CH B＝Input 高め＋Delay 付きのリード」のように本物の 2ch アンプヘッド感覚で瞬時に切り替えられます。
- **自然なディレイ残響（スピルオーバー）**: 後段 `liteamp-post` を共通にし、CH 切替時に `COLOR / DELAY / OUTPUT` パラメータをスムーズ補間して切り替えることで、切替前のディレイ残響がブツ切れにならず自然に残ります。

### DSP 負荷に応じた 2 段階の即時切替エンジン（実機ベンチマークで最適選択）
Phase 1 で `NAM×2 + Cab×1 + Pre×2 + Post×1` の実機 DSP バジェットを実測し、以下の二段構えで確実な即時切替を実現します：

1. **モード A：フル並列常時駆動（第一目標・CPU 実測がバジェット内の場合）**
   - CH A / CH B 両方の `Pre + NAM` を常時演算し、共通 `Cab`（CAB OFF 時は `Post`）への入力ルートゲインで瞬時に切替。**切替レイテンシ 0 ms（完全ギャップレス）**。
2. **モード B：RAM 常駐ホットスタンバイ並列（フォールバック）**
   - CH A / CH B 両方の NAM インスタンスを RAM 上に生成・保持したまま、非アクティブ側のみ `fx.enable(false)` で演算休止。フラッシュ読込ゼロで **CPU 負荷 1ch 分のまま数 ms 級のほぼ即時切替**。

---

## 3. PC 版から実機（ストンプ App）への機能マッピング

| PC 版 LiteAmp の要素 | 実機（LiteAmp Box App）での扱い・方針案 |
| :--- | :--- |
| **AMP（7種・CH A/B 独立）** | 実機 NAM スロット（例：Slot 24〜30）に 7 モデルを導入。CH A / CH B でそれぞれ独立に選択でき、**両チャンネルに同じ AMP を選ぶことも可能**。 |
| **CAB IR（3種 + OFF・2ch 共通）** | 実機 IR スロット（例：Slot 28〜30）に `Rock / Straight / Vintage` を導入し、**CH A / CH B 共通のキャビネット** として動作。`OFF` 時は Cab をバイパスし追加 `-5 dB` トリムを自動解除。 |
| **メイン 5 ノブ（CH A/B 独立記憶）** | `GATE` / `INPUT` / `OUTPUT` / `COLOR`（`-100..+100%`） / `DELAY`（`0..100%`）を CH A・CH B それぞれに記憶し、切替時に即反映。 |
| **ネオンアクセントカラー** | 選択中 AMP の 6 色（Ochre / Yellow / Blue / Orange / Red / Emerald）を **画面 UI の枠・リング・メーター** に加え、**本体の物理 RGB ステータス LED（`P->rgb_set`）にも連動発光**。 |
| **IN / OUT メーター & GATE / CLIP** | 画面左端に `IN` メーター、右端に `OUT` メーター（AMP カラー連動＋赤 CLIP ホールド）、下部に赤固定の `GATE` 閉鎖インジケータを配置。 |
| **QUALITY (`ECO / HIGH`)** | 実機の `.na2l` 変換時に単一のハードウェア最適モデルとなるため **省略**（その分の画面スペースを視認性やシーン表示に活用）。 |
| **LATENCY (`LIVE / BALANCED / MIX`) & 簡易常時表示** | 実機の `RESONA_SETTING_BLOCK_FRAMES`（`64 / 128 / 256`）へマッピング。画面右上ヘッダに簡易推定値（例：`64f ~3.8ms`）を控えめに常時表示し、不要なら描画フラグ 1 つで即非表示にできる分離構造とする（優先度：低）。 |
| **2ch 構成 & バンク保存** | アプリ独自の 4 KB 不揮発ストレージ（`app_store_read/write`）に **CH A / CH B のペア設定（複数バンク保存可）** を保持。起動直後から前回の A/B 状態で即演奏可能。 |
| **クロマチック・チューナー** | Standalone 版の `TunerPitchDetector` アルゴリズムを移植し、**Enc2 長押しでミュート連動チューナー画面** を即起動。 |

---

## 4. 画面レイアウト ＆ 2 エンコーダ操作 UX 案（320 × 172 px）

### 4.1 メイン画面レイアウト（1画面完結・ページめくり不要）
PC 版の「左右端メーター＋上段 AMP/CAB＋中段ノブ一列＋下段ステータス」をそのまま 320 × 172 px に凝縮します。

```text
+------------------------------------------------------------------+
| [I]  LITEAMP       [>CH A< | CH B]         64f ~3.8ms (LIVE) [O] |
| [N]  +----------------------+  +--------------------------+  [U] |
| [ ]  | AMP(A): SonicDrive   |  | CAB(ALL): Straight       |  [T] |
| [M]  +----------------------+  +--------------------------+  [ ] |
| [E]                                                          [M] |
| [T]    ( GATE )     ( INPUT )    ( OUTPUT )   ( COLOR ) (DLY)[E] |
| [E]      OFF         +0.0 dB       0.0 dB        0%      0%  [T] |
| [R]                                                          [R] |
| [ ]  ● GATE         E1:SEL  E2-CLK:A/B  HOLD:TUNER    CLIP ■ [ ] |
+------------------------------------------------------------------+
```
- 上部中央に **`[>CH A< | CH B]`** インジケータを配置し、切替と同時に画面全体のネオンアクセントカラーと **本体の物理 RGB LED** がアクティブ側の AMP カラーへ瞬時に切り替わります。
- フォーカス中の項目（`AMP` / `CAB` / 各ノブ）がネオンカラーでハイライトされ、**押し込み確定なしで下ノブを回すだけで即座に値・モデルが切り替わる** 軽快な UX にします。

### 4.2 エンコーダ＆ストンプ操作の割り当て（確定方針）

| 操作子 | アクション | 動作 |
| :--- | :--- | :--- |
| **Enc1（上）** | **回す** | 操作対象のフォーカス移動（`AMP` → `CAB` → `GATE` → `INPUT` → `OUTPUT` → `COLOR` → `DELAY`） |
| **Enc1（上）** | **短押し** | 選択中のノブを初期値（0 dB / OFF）へワンタッチリセット |
| **Enc1（上）** | **ダブルクリック** | 現在の CH A / CH B セッティングを不揮発ストレージへセーブ |
| **Enc1（上）** | **長押し** | サブメニュー（`2ch 動作モード確認` / `LATENCY: 64・128・256` / `BANK 切替` / `Help & Licenses`） |
| **Enc2（下）** | **回す** | **フォーカス中のパラメータ／AMP／CAB を即座に変更** |
| **Enc2（下）** | **短押し（ストンプ動作）** | **CH A ⇔ CH B 即時音色切替**（ネオンカラー＆物理 RGB LED も即連動） |
| **Enc2（下）** | **長押し（ストンプ動作）** | **クロマチック・チューナー（出力ミュート連動）ON / OFF** |

> [!NOTE]
> **外部 MIDI フットスイッチ連携**: `RESONA_APP_EV_MIDI` を受け取れるため、Bluetooth / USB MIDI フットコントローラーからの SCENE 切替（PC）や各ノブ・バイパス操作（CC）にも標準対応できます。

---

## 5. ストレージ影響と共存方針

現在の実機ストレージ（`1,320 KiB` 中 `24 KiB` 空き）に LiteAmp 一式（7 NAM = `51.4 KiB`、3 IR = `12.0 KiB`、`liteamp-pre/post` = 約 `25 KiB`、Box App 本体 = 約 `80〜120 KiB`）を導入する場合の整理方針です：

- Box App 本体は既存の `com.resona.factory`（`68 KiB`）と置き換わるため、差分は `+20〜50 KiB` 程度です。
- 7 NAM + 3 IR は、工場出荷 30 スロットの末尾（NAM Slot 24〜30、IR Slot 28〜30）を上書きすることで **追加容量ほぼゼロ**（工場出荷モデルと入れ替え、元の工場出荷ファイルはすでに完全バックアップ済み）で収まります。
- `liteamp-pre` / `liteamp-post` 用の約 `30 KiB` 分だけ、先にテスト用に入れた SDK スターター `.rpk` を 2〜3 個整理すれば余裕をもって共存可能です。
- いつでも `resona-lab app restore-factory` で通常のマルチ画面に戻せます（その際も入れた LiteAmp の 7 NAM・3 IR は標準アプリ側からそのまま使えます）。

---

## 6. 開発の進め方（段階的マイルストーン案）

1. **Phase 1: 2ch 並列 DSP ベンチマーク ＆ アセット／DSP モジュール（`liteamp-pre` / `liteamp-post`）構築**
   - 実機上で `NAM×2 + Cab×2 + Pre/Post×2` のフル並列 CPU/RAM 使用率を実測し、「フル並列常時駆動（0ms クロスフェード）」か「RAM 常駐ホットスタンバイ並列（1ch 負荷で瞬時切替）」かを確定。
   - 7 NAM / 3 IR の変換と、LiteAmp 固有 DSP（Gate・Pre-NAM EQ・COLOR・1ノブ Delay・OutputTaper・Tuner 検出）の実装＆検証。
2. **Phase 2: `LiteAmp Box` アプリ本体の実装（2ch UI ＆ Chakra Petch フォント ＆ RGB LED）**
   - `tools/font.py` による `Chakra Petch` フォント組み込み、1画面ラック風 UI、`CH A ⇔ CH B` 即時切替＋AMP 別ネオンカラー＆物理 RGB LED 連動、不揮発セーブ。
3. **Phase 3: ミュート連動チューナー画面・LATENCY 切替・実機サウンド最終調整**
   - `Enc2` 長押しチューナー、MIDI フットスイッチ A/B 切替対応、実機試聴による音量補正の最終微調整。

---

## 実機検証結果（2026-12-16 / FW v1.06）

| 項目 | 値 |
|---|---|
| グラフ | Pre A + Pre B → NAM ×1 → Cab ×1（OFF時はバイパス）→ Post（5インスタンス / 14ルート / faults 0） |
| 総CPU（chain status） | 約 70〜78%（DSP 上限 80%） |
| 内訳 | NAM 36% / Cab 13% / Post 10% / Pre(アクティブ) 5% / Pre(待機) 1% |
| 空き | Fast RAM 210/488 KiB、PSRAM 2671/3766 KiB、code 11/128 KiB |
| スロット | NAM 24〜30＝LiteAmp 7モデル、IR 28〜30＝Rock/Straight/Vintage、Preset 49＝Pre、Preset 50＝Post |

### 実装上の判明事項
- NAM エンジンは実機で 1 インスタンスのみ → CH A/B が同一ヘッドなら 0 ms で無音切替、別ヘッドなら NAM ノードのみ差し替え（Post のディレイ余韻は維持）。
- Post のディレイは 24 kHz ハーフレート + int16 格納（3系統 × 16384 × 2 B ≈ 96 KiB）で 682 ms を確保。48 kHz float 384 KiB は生成に失敗した。
- 旧 rpk が残ると PACK_AMBIGUOUS で Post が生成されない。更新は `scripts/update-liteamp-post.ps1 [pre|post]` を使うこと。
- Pre の非アクティブ側は処理スキップ、Post は Delay=0 で高速パス。

### 運用スクリプト
- [use-liteamp.ps1](../scripts/use-liteamp.ps1): LiteAmp Box を起動
- [use-factory.ps1](../scripts/use-factory.ps1): 純正Appに復帰（スマホ Lab Control / 通常プリセット運用）
- [update-liteamp-post.ps1](../scripts/update-liteamp-post.ps1): Pre/Post 差し替えと再インストール
