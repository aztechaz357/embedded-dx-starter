# spec — 要求仕様（USDM）とトレーサビリティ

C 言語版（`embedded-inverter-blueprint-c`）と Rust 版（`embedded-inverter-blueprint-rs`）に共通の要求と仕様を、
XDDP の USDM（Universal Specification Describing Manner）形式で管理する。
要求仕様書・仕様書・トレーサビリティマトリクスは、ここにある YAML とソースコードのタグから自動生成する。

```mermaid
flowchart LR
    Y["spec/usdm/*.yaml<br>要求・理由・説明・仕様"] --> T["spec/tools/trace.py"]
    S["ソースコード・テストコード<br>@trace / @verifies"] --> T
    T --> R["要求仕様書（USDM）"]
    T --> P["仕様書"]
    T --> M["トレーサビリティマトリクス"]
    T --> D["設計書の生成ブロック"]
    T --> X["Excel（任意）"]
    T --> C{"--check（CI）"}
```

| 生成物 | 内容 |
|---|---|
| [generated/requirements-spec.md](generated/requirements-spec.md) | 要求仕様書。要求 → 理由 → 説明 → 下位要求 → 仕様の階層（USDM の表形式） |
| [generated/specification.md](generated/specification.md) | 仕様書。仕様ごとのパラメータ・種別・対象・検証方法 |
| [generated/traceability-matrix.md](generated/traceability-matrix.md) | トレーサビリティマトリクス。カバレッジ、縦のトレース（仕様 → 実装 → テスト）、XDDP 形式（仕様 × モジュール）、逆引き |
| 各実装の `docs/design/*.md` | `<!-- usdm:… -->` で囲んだ部分（要求一覧・テストケース表・トレース表） |
| Excel（`--xlsx`） | USDM シート、実装ごとのマトリクス、パラメータ。GitHub Pages の `/spec/` から取得できる |

## 期待値

[expected/standard-scenario.csv](expected/standard-scenario.csv) は、標準シナリオ（SPEC-SIM-002）の期待値（ヘッダ ＋ 251 行）。
C 言語版と Rust 版のシステムテスト（ST-01〜06）が、`sim_inv` の出力をこのファイルと比べる。
値は `sim_inv` の出力の写しではなく、仕様の式から別に計算したもの。仕様を変えたときは、出力を写して上書きせず、変更後の仕様から値を求め直す。

[acceptance/](acceptance/) は、受け入れテスト（AT-01〜05）で操作者が行う操作（`sim_inv --commands` の指令ファイル）。C 言語版と Rust 版に共通。

## テストレベル

テストは JSTQB Foundation Level シラバス V4.0 のテストレベルで分類し、ケース ID の接頭辞で示す。対応は `trace.yaml` の `test_levels` に書く。

| 接頭辞 | レベル | 置き場所（C 言語版 / Rust 版 / 波形表示ツール） |
|---|---|---|
| `UT-` | コンポーネントテスト | `tests/component/` / `mod tests`・`tests/component_*.rs` / `tests/test_<モジュール>.py` |
| `IT-` | コンポーネント統合テスト | `tests/integration/` / `tests/integration_*.rs`・`mod integration_tests` / `tests/test_integration.py` |
| `ST-`・`VB-`・`TN-`・`RT-` | システムテスト | `tests/system/` / `tests/system_*.rs` / `tests/test_system.py`（`VB-`・`TN-`・`RT-` は `tools/virtual-board/tests/`） |
| `SIT-` | システム統合テスト | `tools/waveform-viewer/tests/test_system_integration.py`（C 言語版・Rust 版を相手にする） |
| `AT-` | 受け入れテスト | `tests/acceptance/` / `tests/acceptance.rs` / `tests/test_acceptance.py` |
| `SA-` | 静的な検査（テストレベルではない） | `tests/arch/`・CMake / `tests/static_*.rs` / — |

各レベルで何を確かめるかは、[C 言語版](../embedded-inverter-blueprint-c/docs/design/test-design.md)と [Rust 版](../embedded-inverter-blueprint-rs/docs/design/test-design.md)のテスト設計書の 2 章にある。
受け入れテストのコメントには、仕様 ID のほかに、確かめる要求（REQ）を「要求」の項目に書く。

## 使い方

```sh
uv run --script spec/tools/trace.py           # 生成（just trace）
uv run --script spec/tools/trace.py --check   # 検査だけ。CI の trace ジョブと同じ（just trace-check）
uv run --script spec/tools/trace.py --xlsx build/spec/usdm.xlsx   # Excel も出力（just trace-xlsx）
```

`--check` は次のどれかがあると失敗する。

- YAML の ID の形式違い・重複、未定義のパラメータ・制御方式・実装の参照
- タグが存在しない仕様 ID を参照している
- 実装済の仕様に、実装（`kind: constraint` を除く）または検証のトレースがない
- テスト（`TEST_F` / `TEST` / `#[test]`）に、検証する仕様のタグがない
- テストのケース ID が、どのテストレベルにも属さない、置き場所のレベルと違う、または重複している
- 生成物が YAML・ソースと食い違っている（生成し直してコミットしていない）

## フォルダ構成

```text
spec/
├── trace.yaml            ツールの設定（制御方式・トレース対象の実装・生成ブロックを差し込む文書）
├── usdm/
│   ├── _template.yaml    雛形（読み込まれない）
│   ├── 10_command.yaml   CMD  運転指令と状態管理（共通）
│   ├── 20_vf_control.yaml VF  V/f 制御
│   ├── 25_vector_control.yaml VEC ベクトル制御
│   ├── 30_protection.yaml PROT 保護（共通）
│   ├── 40_architecture.yaml ARCH ソフトウェア構造（共通）
│   ├── 50_simulation.yaml SIM  シミュレーション（共通）
│   ├── 60_tool.yaml      TOOL 波形表示ツール
│   ├── 70_stm32_driver.yaml HW 実機の HAL（STM32G474）
│   ├── 80_control_task.yaml TASK 制御周期の割り込みと共有データ
│   ├── 85_param.yaml     PARAM 設定値と変数を動作中に扱う
│   └── 90_firmware.yaml  FW   ファームウェアと仮想評価ボード
├── expected/             標準シナリオの期待値
├── acceptance/           受け入れテストの操作（指令ファイル）
├── generated/            生成物（直接編集しない）
├── site/index.html       GitHub Pages 用のビューア
└── tools/trace.py        生成・検査ツール（PEP 723。依存は uv が自動で用意する）
```

## USDM の書き方

| 階層 | ID | 書くこと |
|---|---|---|
| 要求 | `REQ-<グループ>-NN` | 「〜できること」。利用者・システムにとっての目的 |
| 理由 | — | なぜその要求が必要か（`reason`） |
| 説明 | — | 前提・用語・範囲の補足（`description`、任意） |
| 下位要求 | `REQ-<グループ>-NN-NN` | 要求を分割したもの（`children`）。ID は上位の ID から始める |
| 仕様 | `SPEC-<グループ>-NNN` | 「〜のとき、〜する」。実装とテストで確かめられる粒度 |

- 仕様 ID はグループ内で通し番号にする。下位要求をまたいでも番号は振り直さない。
- 一度使った ID は再利用しない。仕様を廃止するときは、要求の `status: deprecated` にする。
- 数値は仕様の本文に直接書かず、`parameters` に定義して `params` で参照する。
- 一部の実装だけが対象の仕様は `targets` で限定し、`note` に理由を書く（例: SPEC-CMD-009）。
- 構造・性質の制約（依存方向、`no_std`、C と Rust の出力一致など）は `kind: constraint` にする。
  実装へのトレースは不要になり、検証（テストのタグ、または `verification`）だけが必須になる。

## ソースコードへのタグの書き方

関数・型・テストの直前のドキュメントコメントに、その記号が実装・検証する**仕様 ID** を書く（要求 ID は書かない）。

| 対象 | 実装 | 検証 |
|---|---|---|
| C / C++（Doxygen） | `@trace SPEC-VF-001 SPEC-VF-002` | `@verifies SPEC-VF-001` |
| Rust（rustdoc） | `/// Trace: SPEC-VF-001, SPEC-VF-002` | `/// - **Verifies**: SPEC-VF-001` |
| CMake・Cargo.toml・justfile | `# @trace SPEC-ARCH-002` / `# Trace: …` | `# @verifies …` / `# Verifies: …` |

- タグは直後の宣言（関数・構造体・トレイト・`TEST_F` など）に結び付く。
  ビルド設定ファイル（CMake・Cargo.toml）ではファイル全体、justfile では直後のレシピに結び付く。
- Rust のモジュール先頭（`//!`）に書いたタグは、クレート全体に結び付く。
- C の `@trace` / `@verifies` は Doxyfile の `ALIASES` で定義しており、Doxygen の出力に「仕様トレース」「検証する仕様」の一覧ページができる。
- テストのコメントに書いたケース ID・目的・技法・前提・手順・期待値は、テスト設計書のテストケース表に自動で反映される。
  書式は各テストファイルの既存のコメントに合わせる。

## 制御方式を追加する（例: ベクトル制御）

ベクトル制御は、この手順で追加してある（[25_vector_control.yaml](usdm/25_vector_control.yaml)）。ほかの方式を追加するときの例として読む。

1. `spec/trace.yaml` の `control_modes` に方式を追加する。

   ```yaml
   control_modes:
     - id: vector
       name: ベクトル制御
   ```

2. `usdm/_template.yaml` を `usdm/25_vector_control.yaml` にコピーし、`group: VEC`、`control_modes: [vector]` にする。
   電流制御・座標変換・速度推定などを要求と仕様に分けて書く。
   まだ実装していない要求は `status: planned` にする。計画中の仕様はトレース漏れとして扱わず、要求仕様書に 📝 で表示する。
3. 方式に依存しない要求（運転指令・保護など）は既存の共通グループに残す。
   方式によって振る舞いが違う仕様だけを、方式ごとのグループに書く。
   たとえば V/f の SPEC-VF-004（PWM 指令）に相当するものを、ベクトル制御では SPEC-VEC-xxx として書く。
4. 実装したら、関数とテストに `@trace` / `@verifies` を付け、要求の `status` を `implemented`、`since` を版にする。
5. `uv run --script spec/tools/trace.py` で生成し、生成物ごとコミットする。CI の `trace` ジョブが漏れを検査する。

制御方式の一覧と、どのグループがどの方式に属するかは、要求仕様書の「要求グループの一覧」に表示される。

## 実装（ターゲット）を追加する

`spec/trace.yaml` の `targets` に、ルートフォルダ・収集するファイルのパターン・コンポーネント（マトリクスの列）の決め方を追加する。
トレーサビリティマトリクスの列と Excel のシートが自動で増える。

特定の実装だけが対象の道具（例: 波形表示ツール `tool`）は `default: false` を付ける。`targets` を省略した仕様の対象に含まれなくなり、`targets: [tool]` と書いた仕様だけが対象になる。ルートフォルダが未作成の間は、タグ 0 件として扱われる。
