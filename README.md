# embedded-dx-starter

[![CI](https://github.com/aztechaz357/embedded-dx-starter/actions/workflows/ci.yml/badge.svg)](https://github.com/aztechaz357/embedded-dx-starter/actions/workflows/ci.yml)
[![Publish docs & coverage to GitHub Pages](https://github.com/aztechaz357/embedded-dx-starter/actions/workflows/pages.yml/badge.svg)](https://github.com/aztechaz357/embedded-dx-starter/actions/workflows/pages.yml)

組込み C 開発のモダン化（DX）を提案するためのスターターリポジトリです。
完全無料・企業利用 OK の OSS だけで、レイヤード設計・TDD・カバレッジ計測・静的解析・
設計書の自動生成と公開までを一気通貫で回せることを示します。

## 🌐 公開サイト（GitHub Pages）

**https://aztechaz357.github.io/embedded-dx-starter/**

| ページ | 内容 |
|---|---|
| [トップ](https://aztechaz357.github.io/embedded-dx-starter/) | 最新のシミュレーション波形と各レポートへのリンク |
| [設計書](https://aztechaz357.github.io/embedded-dx-starter/docs/) | Doxygen + Graphviz + Mermaid（構造図・状態遷移図・シーケンス図・呼び出しグラフ） |
| [カバレッジ](https://aztechaz357.github.io/embedded-dx-starter/coverage/) | gcovr による行・分岐カバレッジ |

トップページには、毎日 JST 08:00 に自動更新されるプロジェクト進捗ダッシュボード（バーンダウン / バーンアップ / CFD / フィーバーチャート）も表示されます。

`main` への push ごとに GitHub Actions（[.github/workflows/pages.yml](.github/workflows/pages.yml)）が自動で再生成します。

## 📦 プロジェクト

### [embedded-inverter-blueprint-c](embedded-inverter-blueprint-c/)

汎用インバータ模擬ソフトウェア（C11）。PC 上の RL 模擬モータで V/f 運転と過電流トリップを再現します。

- 4 層レイヤード（app / middleware / hal / driver）＋ DIP。依存方向は CMake で機械的に強制
- GoogleTest による TDD（Fake HAL 注入）、gcovr で行・分岐カバレッジ 100%
- clang-format / cppcheck による品質ゲート
- matplotlib による波形グラフの自動生成
- イシュー駆動開発（Issue フォーム・PR テンプレート・GitHub Projects 自動追加）と CI（`just all`）
- GitHub Projects のステータスから日次 4 種チャート（バーンダウン / バーンアップ / CFD / フィーバー）を自動生成

![シミュレーション波形](embedded-inverter-blueprint-c/docs/metrics/waveform.png)

セットアップと実行手順は [embedded-inverter-blueprint-c/README.md](embedded-inverter-blueprint-c/README.md) を参照してください。

```bash
cd embedded-inverter-blueprint-c
just all   # fmt-check → lint → test → cov → wave → docs
```
