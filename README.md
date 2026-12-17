# RESONABOX-LiteAmp

NAM ベースのアンプシミュレータ **LiteAmp** を LIVTRA RESONA BOX 向け Box App（`v1.2.0`）として構成したリポジトリです。Resona Lab 標準構成（同梱アルゴリズム＋内蔵 Mobile/Web コントローラ＋Community 用 README/カバー画像）に対応しています。

![LiteAmp](projects/liteamp-box/images/hero.png)

- **オンライン Web コントロールツール（GitHub Pages）**: <https://ta-sato-nslab.github.io/RESONABOX-LiteAmp/>（アプリ不要でブラウザからリアルタイム編集・16 プリセット管理・NAM/IR 入替・IR ゲインマッチ・グローバル設定が可能、`?demo=1` で実機なしデモ可）

## 構成

| パス | 内容 |
| --- | --- |
| `projects/liteamp-box` | Box App 本体（2ch UI・16 プリセット・切替バナー/白色 LED・MIDI/SysEx・Creator Lab プロジェクト） |
| `projects/liteamp-box/algorithms/liteamp-pre` | 同梱 Pre モジュール `1.2.0`（Gate / Input / Pre-NAM EQ / チャンネルフェード） |
| `projects/liteamp-box/algorithms/liteamp-post` | 同梱 Post モジュール `1.2.0`（10 Hz DC ブロッカー / 18 kHz LPF / 4-Band EQ / COLOR / Delay / Output / Gain Match / Mute） |
| `projects/liteamp-box/controller` | Creator Lab 同梱コントローラ（モバイル Bluetooth MIDI / デスクトップ Web MIDI） |
| `projects/liteamp-box/images` | Resona Lab 用カバー画像（`cover.png`）および画面スクリーンショット |
| `library/nam/liteamp` | LiteAmp NAM モデル 7 種 |
| `library/ir/liteamp` | Cab IR 3 種（Rock / Straight / Vintage） |
| `library/rpk/custom` | ビルド済み `.rpk` |
| `scripts` | 一括検証・実機導入 / 起動 / 純正 App 復帰 / Pre・Post 更新 / Web ユーティリティ起動 |
| `web` | スタンドアロン Web ユーティリティ（USB/BLE MIDI・NAM/IR 入替・IR ゲインマッチ・グローバル設定） |
| `docs/liteamp-box-spec.md` | 仕様と実機検証結果 |
| `docs/liteamp-midi.md` | 外部 MIDI CC/PC アサイン一覧・SysEx・Web ユーティリティ仕様 |

## 注意事項（事前バックアップ推奨）

LiteAmp は専用モデルストレージを持たず、**RESONA BOX 本体の NAM スロット（既定: 24〜30）および Cab IR スロット（既定: 28〜30）** を参照・共有します。LiteAmp 用に NAM や IR を入れ替えると本体のスロットを上書きするため、導入・モデル入替の前に **Resona Lab 等でモデルおよびプリセット一式を事前にバックアップ** してください。

## 使い方（Creator Lab / `resona-lab` 必須、FW v1.06 で確認）

1. NAM 24〜30、IR 28〜30 に付属モデル（または任意のモデル）を取り込む。
2. **Resona Lab GUI で導入する場合**:
   - Resona Lab で `projects/liteamp-box` を開いてビルド／実機インストールを実行すると、同梱アルゴリズム（`LiteAmp Pre` / `LiteAmp Post`）と Box App 本体がまとめて導入されます。
   - モバイルアプリ（Creator Lab Mobile）の **Control** タブから同梱コントローラ（Bluetooth MIDI）で操作できます。
3. **CLI / スクリプトで導入する場合**:
   - `resona-lab app prepare-install projects/liteamp-box` でプラン生成後、`resona-lab app install-plan` で一括導入（または `scripts/deploy-liteamp.ps1` で PC テスト・プリセット退避・実機導入・照合まで自動実行）。
   - 純正 App に戻す: `scripts/use-factory.ps1`
   - LiteAmp 再起動: `scripts/use-liteamp.ps1`
4. **オンライン Web ユーティリティ（NAM/IR 入替含む）**:
   - **公開 URL（GitHub Pages）**: <https://ta-sato-nslab.github.io/RESONABOX-LiteAmp/>（USB MIDI / Chrome Bluetooth MIDI に対応。インストール不要で全パラメータ・16 プリセット編集、NAM/IR の入れ替えとブラウザ側 IR ゲインマッチ計算、グローバル設定が可能です。実機なし確認は末尾に `?demo=1` を付与）
   - **ローカル起動**: `scripts/start-utility.ps1`（`http://localhost:8765/`）
   - **自動デプロイ**: [`.github/workflows/pages.yml`](.github/workflows/pages.yml) により `main` の `web/` 更新に合わせて GitHub Pages へ自動公開されます。

詳細は [projects/liteamp-box/README.md](projects/liteamp-box/README.md)（Community 公開用ドキュメント）、[docs/liteamp-box-spec.md](docs/liteamp-box-spec.md)、[docs/liteamp-midi.md](docs/liteamp-midi.md) を参照してください。`ResonaLab/` 本体と実機バックアップはリポジトリに含みません。

## ライセンス

- **ソフトウェア（Box App / Pre / Post / Controller / Web Utility）**: Copyright © 2026 n-s-lab.tokyo
  - Resona SDK を使用しているため **GNU General Public License v3.0（GPL-3.0）** の下で公開しています。ライセンス全文は [`LICENSE`](LICENSE) を参照してください。
- **サードパーティ・アセット通知**:
  - 組み込みフォント **Chakra Petch**（SIL Open Font License 1.1）および `library/` 配下のモデル／IR アセットの詳細は [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md) を参照してください。
