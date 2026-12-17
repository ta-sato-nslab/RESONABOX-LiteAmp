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
| **クロマチック・チューナー** | **断念**（経緯は [liteamp-tuner-plan.md](liteamp-tuner-plan.md)）。Enc2 長押しはギター出力のミュート。 |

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
| **Enc2（下）** | **短押し（ストンプ動作）** | **CH A ⇔ CH B を短いフェードで切り替え**。ネオンカラーと物理 RGB LED も連動 |
| **Enc2（下）** | **長押し（ストンプ動作）** | **ギター出力のミュート ON / OFF** |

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

> [!NOTE]
> **NAM 2基並列は断念（2026-12-17）**。実機は 2基目の NAM 生成を `-3`（`RESONA_ERR_NO_MEMORY`）で拒否するため、2基常駐は実現できない。現行（1.2.1 以降）は NAM 1基構成で、A/B が同一アンプなら配線を維持したまま設定のみ切り替える。以下の 1.2.0 の記述と実機結果は検討の記録。

### LiteAmp 1.2.0 のチャンネル切り替え

- A/B の NAM は2基の常駐を先に試す。通常は片側を休止し、切り替え時に DSP の余裕が見込める場合は2経路を重ねて、各 NAM の後段で約12 ms の相補フェードを行う。
- DSP に余裕がない場合も、2基を確保できていれば待機中の NAM を使う。旧 ch をフェードアウトし、NAM を再生成せずに経路を切り替え、新 ch をフェードインする。
- 2基目の生成を FW が拒否した場合は1基構成に戻る。同じ NAM は Pre 側でクロスフェードし、別の NAM はフェードアウト中に差し替える。共有 Post と USB／Bluetooth の再生経路は維持する。
- PC 上のテストで、2基の常駐、余裕があるときの重なり、余裕がない場合の差し替えなしの切り替え、1基へのフォールバックを確認した。

### LiteAmp 1.2.0 の実機結果（2026-12-17 / FW 1.06）

- Pre 1.1.0 と Box App 1.2.0 を導入。通常グラフは NAM 1基で動作し、更新対象の49番を除いたプリセット49件は退避時と一致した。通常動作の負荷を1回測定した値は 66.3%（予算 80%）。実際にギターを鳴らして切り替えると、音切れがまだ聞こえた。
- Pre／Cab／Post と音声配線をすべて外した診断 App で、NAM モデル index 28 の1基目を作成できた。index 29 の2基目は1基目の有効／無効どちらでも `-3` (`RESONA_ERR_NO_MEMORY`) で拒否され、同じ index 28 での2基目も `-3`。診断終了後は同一の LiteAmp 1.2.0 パッケージへ復元した。表示される空きメモリと拒否の内部要因の関係は未確認。
- Cab の生成と配線を削除した別ビルドでも実測した。通常版の Pre×2／NAM／Cab／Post と比較し、Cab なしでは Pre×2／NAM／Post が稼働し、Fast RAM の空きは 209 → 233 KiB。Cab なしでも2基目の NAM 作成は `-3` で拒否された。診断は `scripts/deploy-liteamp.ps1 -Action ProbeNoCab` で行い、測定後に通常版を復元する。
- NAM だけの診断で、index 28 と 29 はそれぞれ単独で処理コールを記録した。28 → 29、29 → 28 のどちらの順でも2基目の作成が `-3`。1基の作成後に Fast RAM の空きとして 282,376 B が報告されたが、2基同時の確保には至らなかった。単独動作時の出力先は USB Capture のみ。Pre／Cab／Post は生成していない。

### LiteAmp 1.2.1 の同一 NAM 切り替え

- A/B で同じアンプを選ぶと、共通の Pre から1基の NAM に配線する。A/B 切り替えでは Pre の Gate・Input と Post の Color・Delay・Output を更新し、グラフと各エフェクトの内部状態を維持する。別のアンプを選んだときは 1.2.0 の切り替え経路を使う。
- PC テストで、A/B の往復や B 側の入力設定変更を行っても、同一モデル間の切り替えでグラフ再設定や NAM の再生成が発生しないことを確認した。
- FW 1.06 の実機に導入し、1.2.1 の安定起動、音声グラフのエラー 0、退避したプリセット50件のファイル内容の一致を確認した。
- 同じ NAM を使った実機の A/B 切り替えでは、ユーザーの試奏で聴感上の音切れは感じられなかった。

### コンフィグメニュー 1.2.2

- Enc2 長押しで開く。メニュー内は Enc1 の回転で選択、短押しで実行、長押しで閉じる。ギターの音声状態はメニューを開閉しても維持する。
- PC の入力イベントテストで開閉、Enc1 での項目操作、メニュー内での Enc2 無効化を確認した。FW 1.06 の実機で 1.2.2 の安定起動と音声グラフのエラー 0、プリセット50件の一致を確認した。
- 1.2.2 は実機で設定画面を開くと `APP CRASHED`（`frame stopped: bad platform call`）で停止した。1.2.3 では設定専用の描画経路を設け、アンプ画面の重ね描きと設定内の `P->format` 呼び出しを取り除いた。Creator Lab のプレビューで Enc2 長押しから設定画面の描画までを確認した。実機は 1.2.3 の導入でセーフモードから復帰し、音声グラフのエラーは 0、プリセット50件は導入前と一致した。
- ユーザーが実機の Enc2 長押しで設定画面を開き、Enc1 の回転で選択行が移動し、Enc1 長押しでアンプ画面に戻ることを確認した。USB 経由の状態照会でもアプリは通常モードを維持していた。

### LiteAmp 1.3.0 のコンフィグ機能

- Enc2 長押しで設定を開閉する。設定メニューの項目選択と決定は Enc1 で行い、EQ 編集画面だけ Enc2 の回転で値を調整する。
- `CONFIG AUDIO` はギターをドライで出す `BYPASS` とギターを消音する `MUTE` を切り替える。初期値は `MUTE`。閉じると元の出力状態へ戻り、USB・Bluetooth の伴奏は継続する。
- `GLOBAL EQ` と `EQ SETTINGS` は A/B 共通の LiteAmp Post EQ を設定する。Low Shelf と High Shelf は周波数とゲイン、2つのパラメトリックバンドは周波数・ゲイン・Q を変更できる。`SAVE STATE` で EQ とコンフィグの音声設定を保存する。
- `AUTO GAIN MATCH` は、画面の合図に合わせて A/B で同じフレーズを弾いたときの出力 RMS を LiteAmp Post 内で測定する。測定点は EQ・Delay・Output 後、設定時のミュートとマッチ補正の前。十分な信号が両方にある場合は音量が大きいほうを最大 18 dB 下げる。補正は再起動まで有効で、`CLEAR` で解除できる。
- PC テストでは設定の開閉、バイパス／ミュート配線、EQ の操作、測定の完了とキャンセル、既存の設定データの読み込みを確認した。Post のテストでは、出力をミュートしたまま測定し、既知の 6 dB 差を補正できることを確認した。
- FW 1.06 の実機に Box App 1.3.0 と Post 1.1.0 を導入し、Post の18パラメータと音声グラフのエラー 0 を確認した。プリセット50番の Post を更新し、ほか49件は退避時と一致した。
- 実機操作で Enc2 長押しによる開閉、`MUTE` の消音、`BYPASS` のドライ音、EQ 画面での Enc1 による選択と Enc2 による値変更を確認した。`AUTO GAIN MATCH` で A/B を試奏した結果、聴感上の音量差が小さくなった。

### LiteAmp 1.3.1 の自動待機と Delay の残響

- `2CH ENGINE` の手動設定を廃止する。同じアンプでは Pre と NAM を共用する。別のアンプでは確保できる待機 NAM を保持し、1基構成では両方の Pre をあらかじめ接続する。グラフの適用に失敗した場合や DSP で障害が報告された場合は、待機側の Pre の接続を外して負荷を抑える。
- Post は A/B 別の Delay 履歴を使う。切り替え後は新しい入力を選択先へ送り、切り替え前の Delay は元のチャンネルのレベルで残響を続ける。ミュートは両方の残響に適用する。
- 設定メニューと EQ 編集は1ページ3項目とし、項目名・値・選択行を大きく表示する。Enc1 で選択行を進めるとページも切り替わる。
- Post 1.1.1 と 1.1.2 の 192 KiB の履歴は、FW 1.06 の実機で新規生成に失敗した。Post 1.1.3 では Delay のウェット処理を内部 12 kHz とし、同じ最長 650 ms の2チャンネル分の履歴を従来と同じ 96 KiB に収めた。ドライ音は 48 kHz のまま処理する。
- PC テストで、Delay が OFF で Output が最小のチャンネルへ切り替えた後も元の残響が出ることと、ミュート時に残響も消えることを確認した。実機は Box App 1.3.1 と Post 1.1.3 で安定起動し、1基の NAM と2基の Pre を含む音声グラフで障害は 0 件だった。
- 実機操作で文字が見やすくなり、Enc1 の回転でページをまたいで移動できることを確認した。Delay の残響は実機での試奏待ち。

### LiteAmp 1.3.2 の EQ 編集画面

- 上段に EQ の ON/OFF、4バンドのゲイン、編集中のバンドを表示する。下段に Low／High Shelf の周波数・ゲイン、または Mid の周波数・ゲイン・Q をツマミと値で表示する。周波数のツマミは対数目盛りを使う。
- Enc1 の回転で Low → Mid 1 → Mid 2 → High の順にツマミを選び、Enc2 の回転で値を調整する。Enc1 の短押しで設定一覧に戻る。
- PC で10項目の選択と値の反映をテストし、Creator Lab で Shelf と Mid の画面を確認した。1.3.2 の実機導入後に音声グラフの障害 0 件とプリセット50件の一致を確認した。
- 実機操作で4バンドのゲインとツマミの表示、Enc1 での選択、Enc2 を回したときのツマミと数値の連動を確認した。

### LiteAmp 1.3.3 の EQ 編集の操作

- Enc1 短押しは無効。Enc1 長押しで設定一覧、Enc2 長押しでアンプ画面に戻る。
- Enc1 と Enc2 のどちらをダブルタップしても、選択中のツマミだけを初期値に戻す。Enc2 のダブルタップは EQ 編集中に有効になる。
- PC のイベントテストで各操作と Enc2 の入力モード復帰を確認した。実機は 1.3.3 で正常に起動し、音声グラフの障害は 0 件で、プリセット50件は導入前と一致した。
- 実機操作で Enc1 短押しの無効化、両エンコーダーのダブルタップによる選択値の初期化、長押し時の戻り先を確認した。

### LiteAmp 1.3.4 の EQ オン／オフ

- EQ 編集中の Enc2 短押しで、A/B 共通の EQ をオン／オフする。画面上部の状態表示も切り替わる。Enc2 のダブルタップでは選択中のツマミを初期値に戻す。


### LiteAmp 0.9.1 全面 MIDI 連携・動的スロット & Web ユーティリティ
- 全パラメータ（CH A/B、Shared Cab、Mute、4-Band EQ、Global Settings、Global 5-Band EQ）を MIDI CC / PC およびカスタム SysEx (`F0 7D 4C 41`) に対応（詳細は [liteamp-midi.md](liteamp-midi.md)）。
- 実機 30 スロットの NAM / IR を動的にスキャンし、実機画面表示名・任意枠へのアサイン・`Bass` / `Vintage` 名称連動補正に対応。
- HTML ユーティリティ（`web/`）と起動スクリプト（[start-utility.ps1](../scripts/start-utility.ps1)）を追加。USB MIDI / Chrome Web Bluetooth BLE-MIDI で接続し、ブラウザ完結の `.nam` 変換と IR ゲインマッチ＋FFT 比較、実機スロット直接書き込みが可能。

### LiteAmp 0.9.2 / Post 0.9.1 Auto Gain Match 2通り基準選択対応
- 本体 `GAIN MATCH` 画面を 3 行（`MATCH B TO A` / `MATCH A TO B` / `MATCH TRIM CLEAR`）に変更し、どちらのチャンネルを基準にするか選択可能に。
- `LiteAmp Post 0.9.1` で `P_MATCH_COMMAND` に `3`（A基準→Bを±18 dB補正）と `6`（B基準→Aを±18 dB補正）を実装。
- MIDI `CC 16`（`64..95`: B調整、`96..127`: A調整）と `STATE_SNAPSHOT` の `raw[7]` によるリアルタイム状態同期を追加。HTML ユーティリティでも同様に本体処理を呼び出し、USB オーディオ併用時は対象 CH の `OUTPUT` 設定値自体を更新できるようにした。
### LiteAmp 0.9.3 16プリセット管理・チャンネル切替オーバーレイ・同一アンプ CH B 識別表示
- **16プリセット管理（`P01..P16`）**:
  - 2チャンネル分パラメータ（CH A / CH B の Amp/Gate/Input/Output/Color/Delay）、共有 Cab、アクティブ CH、および 12 文字 ASCII プリセット名のみを保持するプリセットバンクを導入（4-Band EQ・スロットマッピング・システム設定は共通維持）。
  - `app_store` オフセット `256`（計 4096 B 中、後方互換維持）に永続化し、`SETTINGS > PRESETS`（3行/ページ、Enc1 クリックで呼出、Enc2 クリックで上書き保存）、MIDI `CC 17` / `CC 18`、カスタム SysEx `0x06..0x09` / `0x12`、HTML ユーティリティ（JSON エクスポート/インポート含む）に対応。
- **1秒チャンネル切替オーバーレイ**:
  - CH A/B 切替時に中央へ大きな `CH A` / `CH B`＋アンプ名バナーを 1000 ms 表示（エンコーダの回転・押下で即座に非表示）。
- **同一アンプ CH B 時の白色強調**:
  - CH A と CH B で同一アンプが選択されており、かつ CH B がアクティブなとき、切替オーバーレイおよび本体物理 RGB LED を白色 `(255, 255, 255)` にする（メイン画面の CH B アクセント色は元アンプ色を維持）。

### LiteAmp Post 0.9.2 無音時の DC オフセット & 23.9 kHz 発振対策
- **現象**: 無入力・ノイズゲート動作状態でも、Output メーター下部が反応し可聴外発振（`23,915.8 Hz` 約 `-42 dBFS`、`Factory Cabinet` の `HIGH CUT = 1.0` 起因）および `CAB OFF` 時の直流オフセット（約 `-43.6 dBFS`、NAM 無音出力バイアス起因）が残っていた。
- **対策**:
  - `LiteAmp Post`（`0.9.2`）の入口へ **10 Hz 1次 DC ブロッカー** と **18 kHz 2次 Butterworth LPF** を常設し、DC オフセットとナイキスト直下の発振を `-120 dBFS` 以下へ遮断。
  - `LiteAmp Box` 側の `init_flat_cab()` でも `HIGH CUT` を `1.0f` → `0.92f` へ下げ、`Factory Cabinet` 自身のナイキスト境界発振を抑止。

### 運用スクリプト
- [use-liteamp.ps1](../scripts/use-liteamp.ps1): LiteAmp Box を起動
- [use-factory.ps1](../scripts/use-factory.ps1): 純正Appに復帰（スマホ Lab Control / 通常プリセット運用）
- [update-liteamp-post.ps1](../scripts/update-liteamp-post.ps1): Pre/Post 差し替えと再インストール
- [deploy-liteamp.ps1](../scripts/deploy-liteamp.ps1): PC テスト、実機導入、プリセットとグラフの照合。`-Action ProbeNam` で一時診断を行い、元の LiteAmp を復元

---

### 設計改訂（全 30 スロット直接選択・KNOB 即時 ON/OFF・5 色アクセント & 同梱バイナリ配布）
- **背景**: Resona Lab からの Box App 通常インストールでは既存の NAM / IR スロットは保護され、付属モデルが自動書き込みされない（本体既設スロットで起動する）制約を踏まえ、固定 7 NAM / 3 CAB 枠および `SlotMapSettings` を廃止して、本体ストレージ上の振る舞いと一致する設計へ刷新。
- **全 30 スロット直接選択 & KNOB クリック即時 ON/OFF**:
  - `FSW` 回転で実機に存在する全 NAM スロット（1〜30）／全 IR スロット（1〜30）を昇順に選択可能（空スロットは自動スキップ）。
  - `AMP` または `CAB` フォーカス中に **`KNOB` を短押しすると、現在スロットを保持したまま即座に `ON ↔ OFF` を切り替え**（内部ハンドルを維持するため復帰も即時）。
- **5 色アクセントパレット・チャンネル別色設定・スロット別デフォルト色**:
  - パレットを **赤 / 青 / 緑 / 黄色 / 紫** の 5 色に統一し、全 30 スロットへ擬似ランダム配列を初期割り当て（Web ユーティリティからスロット単位の変更・リセットが可能、`SET_NAM_COLOR 0x0A`）。
  - `SETTINGS` に **`CH A COLOR` / `CH B COLOR`**（`AUTO / RED / BLUE / GREEN / YELLOW / PURPLE`）を追加。`AUTO` かつ 1/2ch が同モデル（または両方 `AMP OFF`）のときは CH B を白色強調し、ユーザー側で明示的に色を設定した場合は同モデルでもユーザー設定色を優先表示する。
- **同梱モデルバイナリ管理**:
  - 生の `.nam` / `.wav` はリポジトリから除外し、変換済みバイナリ（`web/assets/models/nam/*.na2l` および `web/assets/models/ir/*.bin`、`manifest.json`）のみを Web ユーティリティに同梱。Web ツールから空きスロット自動配置または任意スロット上書きで個別／一括書き込み可能。
