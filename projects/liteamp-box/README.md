# LiteAmp

<!--
  This README is the project's page in Creator Lab. Resona Lab uploads it with every
  release, so write it for players, not developers (developer notes go in DEVELOPING.md).
  Keep it current: when controls or behaviour change, update "How to use it" and "Controls".
  Images: put them in images/ and add a Markdown image link to a relative path such as images/screen.png.
  Comments like this one are not shown on the page.
-->

RESONA BOX 向けの2チャンネル NAM アンプシミュレーターです。各チャンネルの音色と入出力を個別に調整できます。

## How to use it

1. LiteAmp Pre 1.1.0 と LiteAmp Post 1.1.3 を用意して、LiteAmp を Box App としてインストールします。
2. Enc2 を短押しするとチャンネルを切り替えます。両チャンネルで同じアンプを選ぶと、演奏中の NAM を使い続けながら Gate・Input・Color・Delay・Output を切り替えます。
3. 別のアンプを選ぶと、LiteAmp は実機で確保できる待機経路を自動で使います。2基の NAM が常駐できて DSP に余裕があればクロスフェードします。切り替え前の Delay は、切り替え先の Delay が OFF でも残響が自然に減衰します。
4. Enc2 を長押しすると設定を開きます。Enc1 でそのまま次のページへ移動できます。`CONFIG AUDIO` で、設定中のギターをミュートするか、アンプ処理をバイパスしてドライ音にするかを選びます。USB と Bluetooth の伴奏は流れ続けます。
5. `GLOBAL EQ` で A/B 共通の EQ をオン・オフできます。`EQ SETTINGS` では Enc1 でツマミを選び、Enc2 を回して値を調整します。Enc2 短押しで EQ をオン・オフし、どちらかのダブルタップで選択中のツマミを初期値に戻します。Enc1 長押しで設定一覧、Enc2 長押しでアンプ画面へ戻ります。`SAVE STATE` で設定を保存します。
6. `AUTO GAIN MATCH` で `START` を選び、画面の A/B の合図に合わせて同じフレーズを弾きます。測定した音量が大きいほうを最大 18 dB 下げます。補正を解除するには `CLEAR` を選びます。補正は現在のセッションに適用されます。

## Controls

| Control | What it does |
| --- | --- |
| Enc1 | アンプ画面の項目を選択。設定一覧では回して選択、短押しで実行。EQ 編集では回して選択、長押しで設定一覧へ戻る |
| Enc2 | アンプ画面の値を調整。短押しで A/B 切り替え。長押しで設定を開閉。EQ 編集では回して調整、短押しで EQ のオン・オフ、長押しでアンプ画面へ戻る |

## Changes

- 0.9.0 — プレリリース版（Box App / Pre / Post のバージョンを 0.9.0 に統一）。
- 1.3.4 — EQ 編集中の Enc2 短押しで EQ 全体をオン・オフできるようにした。
- 1.3.3 — EQ 編集の戻る操作を長押しに変更し、ダブルタップで選択値を初期化できるようにした。
- 1.3.2 — EQ 編集をバンドごとのツマミ表示に変更。EQ の ON/OFF と4バンドのゲインを同じ画面に表示する。
- 1.3.1 — 待機経路を自動で決め、A/B 切り替え時に Delay の残響を保持。設定と EQ の表示を3項目ずつに分けて文字を拡大した。
- 1.3.0 — 設定中のバイパス／ミュート、A/B 共通4バンド EQ、オートゲインマッチングを追加。設定を Enc2 長押しでも閉じられる。
- 1.2.3 — 設定を独立した画面として描画する。
- 1.2.2 — Enc2 長押しで設定を開き、設定内は Enc1 だけで操作する。
- 1.2.1 — 同じアンプを選んだ A/B 間で、NAM と音声経路を維持したまま設定を切り替える。
- 1.2.0: 2基の NAM の常駐を優先し、短いフェードでチャンネルを切り替える。Enc2 長押しをギター出力のミュートに戻す。
- 1.1.0: 基準ピッチを調整できる試作チューナーを追加。
- 1.0.0: 初版。
