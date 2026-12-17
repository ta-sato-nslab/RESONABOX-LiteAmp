# RESONABOX-LiteAmp

NAM ベースのアンプシミュレータ **LiteAmp** を LIVTRA RESONA BOX 向け Box App として再構成したプロジェクトです。

## 構成
| パス | 内容 |
|---|---|
| `projects/liteamp-box` | Box App 本体（UI・操作・2ch 切替・LED 連動） |
| `projects/liteamp-pre` | Pre モジュール（Gate / Input / Pre-NAM EQ / チャンネルフェード） |
| `projects/liteamp-post` | Post モジュール（Cab 補正 / COLOR / Analog Delay / Output / Mute） |
| `projects/liteamp-tuner` | クロマチック・チューナーの試作用 DSP モジュール |
| `library/nam/liteamp` | LiteAmp NAM モデル 7 種 |
| `library/ir/liteamp` | Cab IR 3 種（Rock / Straight / Vintage） |
| `library/rpk/custom` | ビルド済み `.rpk` |
| `scripts` | 起動 / 純正 App 復帰 / Pre・Post 更新 / Webユーティリティ起動 |
| `web` | ブラウザ用ユーティリティ（USB/BLE MIDI・リアルタイム編集・NAM/IR 入替・ゲインマッチ） |
| `docs/liteamp-box-spec.md` | 仕様と実機検証結果 |
| `docs/liteamp-midi.md` | 外部 MIDI CC/PC アサイン一覧・SysEx・Web ユーティリティ仕様 |

## 使い方（Creator Lab / `resona-lab` 必須、FW v1.06 で確認）
1. NAM 24〜30、IR 28〜30 に付属モデルを取り込み、Preset 49 に LiteAmp Pre、Preset 50 に LiteAmp Post を入れる
2. `scripts/use-liteamp.ps1` で Box App を起動
3. 純正 App に戻す: `scripts/use-factory.ps1`
4. Pre / Post を更新: `scripts/update-liteamp-post.ps1 pre|post`
5. PC ユーティリティ起動:
   - **ローカル**: `scripts/start-utility.ps1`（`http://localhost:8765/`）
   - **GitHub Pages (HTTPS)**: リポジトリの `Settings → Pages → Source: GitHub Actions` を有効にすると [`.github/workflows/pages.yml`](.github/workflows/pages.yml) により `web/` が自動公開され、ブラウザだけで Web MIDI / Chrome Bluetooth MIDI がそのまま動作します（`?demo=1` で実機なしデモ可）

詳細は [docs/liteamp-box-spec.md](docs/liteamp-box-spec.md) を参照。`ResonaLab/` 本体と実機バックアップは含みません。

LiteAmp 1.2.0 は、2基の NAM を常駐できる場合はそれを優先し、チャンネルの切り替えに短いフェードを使います。Enc2 長押しはギター出力のミュートです。新しいフェードには LiteAmp Pre 1.1.0 を使用します。

実装変更後は [`scripts/deploy-liteamp.ps1`](scripts/deploy-liteamp.ps1) で、PC テスト、プリセットの退避、実機導入、更新対象外プリセットと音声グラフの確認まで行います。導入後の再照合は `-Action Verify`、NAM の数と DSP 負荷の取得は `-Action Measure` を使います。
