# embedded-inverter-blueprint-c

組込み C 開発のモダン化（DX）を提案するための、ミニマムモデルケース
「**汎用インバータ模擬ソフトウェア**」です。
PC 上で動く模擬モータを使って、レイヤード設計・TDD・カバレッジ計測・設計書自動生成までを
**完全無料・企業利用 OK の OSS だけ** で一気通貫に回せることを示します。

## 目的

- 物理フォルダ分割 + CMake ターゲットで **層間の依存方向を機械的に強制** する
- HAL を関数ポインタで抽象化し、**依存性注入（DI）** で実機ドライバと模擬ドライバを差し替える
- GoogleTest + gcovr で **TDD とカバレッジ（行 / 分岐）** を日常化する
- Doxygen + Graphviz + Mermaid で **コードから設計書を自動生成** する

## 4層アーキテクチャ

```text
layers/
├── 01_app/          [アプリ層]       状態遷移（STOP/RUN/FAULT）・制御ループ統括
├── 02_middleware/   [ミドルウェア層] 加減速ランプ・V/f 一定制御・過電流判定（純粋ロジック）
├── 03_hal/          [HAL層]          HalInverter（関数ポインタ + ctx）ヘッダのみ
└── 04_driver/sim/   [ドライバ層]     RL 一次遅れ模擬モータ（オイラー法）
app_main/main.c      DI とシミュレーション実行のみ
```

| CMake ターゲット | 参照できる層 |
|---|---|
| `layer_hal` (INTERFACE) | なし |
| `layer_middleware` (STATIC) | なし |
| `layer_app` (STATIC) | `layer_middleware`, `layer_hal` |
| `layer_driver_sim` (STATIC) | `layer_hal` |
| `sim_inv` (実行ファイル) | `layer_app`, `layer_driver_sim` |

許可されていない `#include`（例：App 層から `sim_motor.h`）は include パスが見えないため
コンパイルエラーになります。`01_app`〜`03_hal` は `<stdbool.h>` 以外の標準ヘッダ禁止で、
`ctest` の `arch.no_stdlib_in_upper_layers` が検査します。詳細は [docs/architecture.md](docs/architecture.md)。

## 使用ツールとライセンス

すべて無料・商用 / 企業利用可能な OSS です。

| ツール | 用途 | ライセンス |
|---|---|---|
| GCC / MinGW-w64 (MSYS2 UCRT64) | C/C++ コンパイラ・gcov | GPL-3.0（ランタイム例外付き。生成物に制約なし） |
| CMake / CTest | ビルド・テスト実行 | BSD-3-Clause |
| Ninja（Windows 推奨） | ビルドジェネレータ | Apache-2.0 |
| just | タスクランナー | CC0-1.0 |
| GoogleTest v1.15.2 | 単体テスト（FetchContent で取得） | BSD-3-Clause |
| gcovr（`uvx` で実行） | カバレッジレポート（HTML / LCOV） | BSD-3-Clause |
| uv / uvx | Python ツール実行 | Apache-2.0 / MIT |
| Doxygen | 設計書生成 | GPL-2.0（生成ドキュメントに制約なし） |
| Graphviz | 呼び出し / include グラフ | EPL-1.0 |
| Mermaid v11 | 構造図・状態遷移図・シーケンス図 | MIT |
| VS Code + Coverage Gutters | エディタ上のカバレッジ表示 | MIT |

## セットアップ

### WSL2 (Ubuntu)

```bash
sudo apt install -y build-essential cmake doxygen graphviz
curl -LsSf https://astral.sh/uv/install.sh | sh   # uv / uvx
uv tool install rust-just                          # just
```

### Windows (MSYS2 UCRT64 / PowerShell)

```bash
# MSYS2 UCRT64 シェルで
pacman -S --needed mingw-w64-ucrt-x86_64-{gcc,cmake,ninja,doxygen,graphviz,just}
```

PowerShell から使う場合は `C:\msys64\ucrt64\bin` を PATH に追加し、
uv（`winget install astral-sh.uv`）を導入してください。Windows では justfile が
`CMAKE_GENERATOR=Ninja` を既定にします（環境変数で上書き可）。

## 実行手順

```bash
just run    # ビルドして模擬インバータを実行（CSV を標準出力）
just test   # GoogleTest をビルド・実行
just cov    # カバレッジ計測 → build-cov/html/index.html, build-cov/lcov.info
just docs   # 設計書生成 → build-docs/html/index.html
just all    # test → cov → docs
just clean  # build / build-cov / build-docs を削除
```

`just run` の出力例（`time_s,state,freq_hz,voltage_v,current_a`）:

```text
0.10,RUN,0.50,2.00,0.000        # 0.1 s 運転開始（50 Hz/s で加速）
1.09,RUN,50.00,200.00,9.750     # 50 Hz 到達・200 V クリップ
1.51,RUN,50.00,200.00,13.000    # 1.5 s 負荷急変（20 Ω → 5 Ω）
1.52,FAULT,0.00,0.00,15.700     # 過電流 → FAULT ＆ ゲート遮断
```

VS Code では [Coverage Gutters](https://marketplace.visualstudio.com/items?itemName=ryanluker.vscode-coverage-gutters)
拡張が `build-cov/lcov.info` を自動監視し、ガターとルーラーにカバレッジを色分け表示します。
