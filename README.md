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
| [アーキテクチャ設計書・テスト設計書](https://aztechaz357.github.io/embedded-dx-starter/design/) | クラス図・アクティビティ図・シーケンス図・タイミングチャート・状態遷移図、テストケースとトレーサビリティ（[Rust 版](https://aztechaz357.github.io/embedded-dx-starter/rs/design/)） |
| [要求仕様書（USDM）・トレーサビリティ](https://aztechaz357.github.io/embedded-dx-starter/spec/) | USDM 形式の要求仕様書・仕様書・トレーサビリティマトリクス（XDDP 形式）、Excel のダウンロード（C・Rust 共通） |
| [進捗（アイテム別・ダッシュボード）](https://aztechaz357.github.io/embedded-dx-starter/progress/) | 親 Issue ごとの今日・今週の目標と、バーンダウン・バーンアップ・CFD・フィーバーチャート（毎朝更新） |
| [Rust 版](https://aztechaz357.github.io/embedded-dx-starter/rs/) | Rust 版の波形・設計書（cargo doc）・カバレッジ（cargo-llvm-cov） |

トップページには、毎日 JST 08:00 に自動更新されるプロジェクト進捗ダッシュボード（バーンダウン / バーンアップ / CFD / フィーバーチャート）も表示されます。

`main` への push ごとに GitHub Actions（[.github/workflows/pages.yml](.github/workflows/pages.yml)）が自動で再生成します。

## 📋 アイテム別の進捗（今日・今週どれだけ進めればよいか）

[GitHub Projects「embedded-dx-starter 開発ロードマップ」](https://github.com/users/aztechaz357/projects/11) の親 Issue（`epic` ラベル）ごとに、営業日ベースの計画と実績・次の 1 日 / 1 週で必要な伸びを毎朝 JST 08:00 に自動更新します。
列の意味は [embedded-inverter-blueprint-c/README.md](embedded-inverter-blueprint-c/README.md#アイテム別の進捗今日今週どれだけ進めればよいか) を参照してください。

<!-- item-progress:start -->
**基準日: 2026-12-14（朝の時点）**

| No. | アイテム | 担当者 | 開始日 | 完了予定日 | 累計 計画 | 累計 実績 | 差 | 日次 計画 | 日次 実績 | 次の1日で必要 | 週次 計画 | 週次 実績 | 次の1週で必要 | Action |
|---:|---|---|---|---|---:|---:|---|---:|---:|---:|---:|---:|---:|---|
| 1 | [#1](https://github.com/aztechaz357/embedded-dx-starter/issues/1) C 版インバータ模擬ソフトウェア（4 層アーキテクチャ） | @aztechaz357 | 2026-12-13 | 2026-12-13 | 100.0% | 100.0% | 🟢 +0.0 | +0.0 | - | +0.0 | +0.0 | - | +0.0 | - |
| 2 | [#6](https://github.com/aztechaz357/embedded-dx-starter/issues/6) Rust 版（C 版と CSV 完全一致） | @aztechaz357 | 2026-12-13 | 2026-12-13 | 100.0% | 100.0% | 🟢 +0.0 | +0.0 | - | +0.0 | +0.0 | - | +0.0 | - |
| 3 | [#10](https://github.com/aztechaz357/embedded-dx-starter/issues/10) アーキテクチャ設計書・テスト設計書 | @aztechaz357 | 2026-12-14 | 2026-12-14 | 0.0% | 100.0% | 🟢 +100.0 | +0.0 | - | +0.0 | +0.0 | - | +0.0 | - |
| 4 | [#14](https://github.com/aztechaz357/embedded-dx-starter/issues/14) 要求仕様（USDM）とトレーサビリティの自動生成 | @aztechaz357 | 2026-12-14 | 2026-12-14 | 0.0% | 100.0% | 🟢 +100.0 | +0.0 | - | +0.0 | +0.0 | - | +0.0 | - |
| 5 | [#18](https://github.com/aztechaz357/embedded-dx-starter/issues/18) テストの拡充（テスト設計書 9 章の追加候補） | @aztechaz357 | 2026-12-15 | 2026-12-18 | 0.0% | 0.0% | 🟢 +0.0 | +0.0 | - | +0.0 | +0.0 | - | +100.0 | - |
| 6 | [#24](https://github.com/aztechaz357/embedded-dx-starter/issues/24) 過電流フィルタ（連続 N 回超過でトリップ） | @aztechaz357 | 2026-12-21 | 2026-12-25 | 0.0% | 0.0% | 🟢 +0.0 | +0.0 | - | +0.0 | +0.0 | - | +0.0 | - |
| 7 | [#29](https://github.com/aztechaz357/embedded-dx-starter/issues/29) CI に MISRA-C チェックを追加 | @aztechaz357 | 2026-12-24 | 2026-12-28 | 0.0% | 0.0% | 🟢 +0.0 | +0.0 | - | +0.0 | +0.0 | - | +0.0 | - |
| 8 | [#32](https://github.com/aztechaz357/embedded-dx-starter/issues/32) ベクトル制御の追加 | @aztechaz357 | 2027-01-04 | 2027-01-29 | 0.0% | 0.0% | 🟢 +0.0 | +0.0 | - | +0.0 | +0.0 | - | +0.0 | - |
| 9 | [#39](https://github.com/aztechaz357/embedded-dx-starter/issues/39) 実機ドライバ層（STM32）の追加 | @aztechaz357 | 2027-02-01 | 2027-02-19 | 0.0% | 0.0% | 🟢 +0.0 | +0.0 | - | +0.0 | +0.0 | - | +0.0 | - |

差: 🟢 計画どおりか先行 / 🟡 10 ポイント未満の遅れ / 🔴 10 ポイント以上の遅れ。計画は営業日（土日・祝日・設定した休日を除く）で計算。日次・週次の実績は前の営業日（5 営業日前）の記録があるときに出ます。
<!-- item-progress:end -->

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

### [embedded-inverter-blueprint-rs](embedded-inverter-blueprint-rs/)

同じインバータ模擬ソフトウェアの Rust 版です。シミュレーション CSV は C 言語版と完全一致します（CI で毎回確認）。

- Cargo Workspace の 4 クレート。依存方向は各クレートの `Cargo.toml` で強制（違反すると `use` がコンパイルエラー）
- app / middleware / hal は `#![no_std]`。Cortex-M4F（`thumbv7em-none-eabihf`）向けにクロスビルドを確認
- `trait HalInverter` ＋ ジェネリクスによる静的ディスパッチの DI、`FakeHal` によるテスト
- rustfmt / clippy（`-D warnings`）、cargo-llvm-cov でカバレッジ 100%、cargo doc ＋ Mermaid の設計書
- 公開サイト: [/rs/](https://aztechaz357.github.io/embedded-dx-starter/rs/)。C 言語版との比較表は [embedded-inverter-blueprint-rs/README.md](embedded-inverter-blueprint-rs/README.md#c-言語版との比較) にあります

```bash
cd embedded-inverter-blueprint-rs
just all      # fmt-check → lint → test → cov → wave → docs
just parity   # C 言語版と CSV が完全一致するか確認
```

### [spec](spec/) — 要求仕様（USDM）とトレーサビリティ

C 言語版・Rust 版に共通の要求と仕様を、XDDP の USDM 形式の YAML で一元管理します。
要求仕様書・仕様書・トレーサビリティマトリクス・設計書のテストケース表は、YAML とソースコードのタグ（`@trace` / `@verifies`）から自動生成します。

- 要求 → 仕様 → 実装（関数）→ テストを双方向にたどれる。XDDP 形式の「仕様 × モジュール」マトリクスで変更の影響範囲を確認できる
- CI の `trace` ジョブが、トレース漏れ（実装・テストのない仕様、仕様を書いていないテスト）と生成物の古さを検出する
- 制御方式（V/f 制御など）ごとに YAML を分けている。ベクトル制御などを追加する手順は [spec/README.md](spec/README.md#制御方式を追加する例-ベクトル制御) にあります

```bash
just trace         # 要求仕様書・仕様書・トレーサビリティマトリクスを生成（リポジトリのルートで実行）
just trace-check   # トレース漏れ・生成物の古さを検査（CI と同じ）
```
