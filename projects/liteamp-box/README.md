# LiteAmp

<!--
  This README is the project's page in Creator Lab. Resona Lab uploads it with every
  release, so write it for players, not developers (developer notes go in DEVELOPING.md).
  Keep it current: when controls or behaviour change, update "How to use it" and "Controls".
  Images: put them in images/ and add a Markdown image link to a relative path such as images/screen.png.
  Comments like this one are not shown on the page.
-->

RESONA BOX 向けの 2 チャンネル NAM アンプシミュレーター Box App です。**LiteAmp Pre**（`0.9.0`）と **LiteAmp Post**（`0.9.2`）を同梱し、Creator Lab モバイル／デスクトップコントローラおよび外部 MIDI 連携にも対応しています。

![LiteAmp メイン画面](images/main.png)

## How to use it

1. **チャンネル切り替え（CH A / CH B）**: `FSW` を短押しすると CH A / CH B を切り替えます。切替時には約 1 秒間大きなチャンネルバナーが表示され、CH A と CH B で同じアンプを選んでいる場合は CH B 側のバナーと本体 LED が白色（`WHITE`）で強調表示されます。
2. **トーン調整**: `KNOB` を回して `AMP` / `CAB` / `GATE` / `INPUT` / `OUTPUT` / `COLOR` / `DELAY` にフォーカスし、`FSW` を回して値を調整します。同じアンプを両チャンネルで選ぶと演奏中の NAM を維持したままパラメータを切り替え、別のアンプを選んだ場合も待機経路と自然な Delay 残響を保持します。
3. **16 プリセット（P01〜P16）**: `FSW` 長押しで `SETTINGS` を開き、`PRESETS` から 2ch の音色設定（AMP / CAB / 5 ノブ）を 16 スロットに保存・呼び出し・削除できます。
4. **4-Band Post EQ / ユーティリティ**: `SETTINGS` から A/B 共通の `GLOBAL EQ`（ON/OFF・4 バンド Freq/Gain/Q 編集）、`COPY CH`（A→B / B→A）、`LATENCY`（64 / 128 / 256 frames）、`CONFIG AUDIO`（設定中の Mute / Dry Bypass）を操作できます。
5. **Auto Gain Match**: `SETTINGS` の `AUTO GAIN MATCH` で「A 基準で B を調整（`MATCH A->B`）」または「B 基準で A を調整（`MATCH B->A`）」を選び、同じフレーズを弾くだけで対象の `OUTPUT` 値を自動補正します。`CLEAR` で解除できます。
6. **Creator Lab Controller / MIDI**: Creator Lab モバイルアプリ（Bluetooth MIDI）および Web MIDI コントローラから全パラメータ・プリセット・4-Band EQ・Auto Gain Match をリアルタイム編集できます。

![CH B 切り替えバナー（同アンプ白アクセント）](images/channel-switch.png)

![SETTINGS メニュー](images/settings.png)

![4-Band EQ 編集画面](images/eq.png)

## Controls

| Control | Main View | Settings (`SETTINGS`) | 4-Band EQ (`GLOBAL EQ`) |
| --- | --- | --- | --- |
| `KNOB`（上段エンコーダ） | 回転: 項目選択 / 短押し: 初期値リセット（AMP・CAB は送り）/ ダブルクリック: 本体保存 | 回転: 項目選択・ページ移動 / 短押し: 決定・実行 | 回転: パラメータ選択 / 長押し: `SETTINGS` へ戻る / ダブルクリック: 初期値リセット |
| `FSW`（下段エンコーダ） | 回転: 値・モデル変更 / 短押し: CH A/B 切替 / 長押し: `SETTINGS` を開く | 長押し: メイン画面へ戻る | 回転: 値調整 / 短押し: EQ ON/OFF / 長押し: メイン画面へ戻る / ダブルクリック: 初期値リセット |

## Changes

- **0.9.3** — 2ch 専用 16 プリセット管理（`P01..P16`）、1 秒チャンネル切替バナー＆同アンプ CH B 白アクセント表示、操作表記を `KNOB` / `FSW` へ刷新。同梱モジュールを Resona Lab 標準構成（`org.nslab.liteamp-box.fx.pre` / `.fx.post`）へ統合し、Creator Lab モバイル／Web コントローラを内蔵。`LiteAmp Post 0.9.2` に 10 Hz DC ブロッカーと 18 kHz LPF を追加し、無入力時の残留ノイズを解消。
- **0.9.2** — Auto Gain Match を「A 基準で B 調整 / B 基準で A 調整」の 2 モードに拡張。外部 MIDI CC / SysEx 全機能対応と Creator Lab / Web ユーティリティ対応を実装。
- **0.9.0** — プレリリース版として Box App / Pre / Post のバージョン体系を統一。2ch NAM（待機経路自動判定＋クロスフェード）、共通 Cab IR（OFF 可）、4-Band EQ、設定画面および安全機能を統合。
