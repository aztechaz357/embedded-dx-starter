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
| clang-format (LLVM) | コードフォーマッタ | Apache-2.0 with LLVM Exception |
| Cppcheck | 静的解析 | GPL-3.0（解析対象コードに制約なし） |
| matplotlib | 波形グラフ生成（`uv run` で自動導入） | PSF 互換（matplotlib License） |
| GitHub Actions / Pages | 設計書・カバレッジの自動公開 | 公開リポジトリは無料 |
| VS Code + Coverage Gutters | エディタ上のカバレッジ表示 | MIT |

## セットアップ

### WSL2 (Ubuntu)

```bash
sudo apt install -y build-essential cmake doxygen graphviz clang-format cppcheck
curl -LsSf https://astral.sh/uv/install.sh | sh   # uv / uvx
uv tool install rust-just                          # just
```

### Windows (MSYS2 UCRT64 / PowerShell)

```bash
# MSYS2 UCRT64 シェルで
pacman -S --needed mingw-w64-ucrt-x86_64-{gcc,cmake,ninja,doxygen,graphviz,just,clang-tools-extra,cppcheck}
```

PowerShell から使う場合は `C:\msys64\ucrt64\bin` を PATH に追加し、
uv（`winget install astral-sh.uv`）を導入してください。Windows では justfile が
`CMAKE_GENERATOR=Ninja` を既定にします（環境変数で上書き可）。

## 実行手順

```bash
just run        # ビルドして模擬インバータを実行（CSV を標準出力）
just test       # GoogleTest をビルド・実行
just cov        # カバレッジ計測 → build-cov/html/index.html, build-cov/lcov.info
just wave       # シミュレーション波形 → docs/metrics/waveform.png
just docs       # 設計書生成 → build-docs/html/index.html
just fmt        # clang-format で layers/ と app_main/ を整形
just fmt-check  # フォーマット違反の検知（違反があれば失敗）
just lint       # cppcheck による静的解析（警告があれば失敗）
just charts     # 進捗 4 種チャートを metrics/history.csv から再描画（オフライン）
just charts-live  # GitHub Projects から当日分を取得して再描画（GH_TOKEN / PROJECT_URL 必須）
just site       # GitHub Pages 用の _site/ を組み立て（cov / wave / docs の後）
just all        # fmt-check → lint → test → cov → wave → docs
just clean      # build / build-cov / build-docs / _site を削除
```

`just run` の出力例（`time_s,state,freq_hz,voltage_v,current_a`）:

```text
0.10,RUN,0.50,2.00,0.000        # 0.1 s 運転開始（50 Hz/s で加速）
1.09,RUN,50.00,200.00,9.750     # 50 Hz 到達・200 V クリップ
1.51,RUN,50.00,200.00,13.000    # 1.5 s 負荷急変（20 Ω → 5 Ω）
1.52,FAULT,0.00,0.00,15.700     # 過電流 → FAULT ＆ ゲート遮断
```

## シミュレーション波形（過電流トリップ検証）

`just wave` が `sim_inv` の CSV を [scripts/plot_waveform.py](scripts/plot_waveform.py)
（PEP 723 インラインメタデータ付き。`uv run` が matplotlib を自動導入）に渡して生成します。
上段は周波数と出力電圧（2軸）、下段は電流と過電流しきい値 15 A（赤破線）で、
FAULT 区間は背景を薄い赤で表示しています。

![シミュレーション波形](docs/metrics/waveform.png)

## プロジェクト進捗ダッシュボード

GitHub Projects (v2) のステータス件数（Todo / In Progress / In Review / Done）を
[daily-metrics.yml](../.github/workflows/daily-metrics.yml) が毎日 JST 08:00 に収集して
[metrics/history.csv](metrics/history.csv) に追記し、
[scripts/generate_charts.py](scripts/generate_charts.py) で 4 種のチャートを再生成して自動コミットします。
計画期間とバッファは [metrics/config.yaml](metrics/config.yaml) で設定します。

| バーンダウン | バーンアップ |
|:---:|:---:|
| ![Burndown](docs/metrics/burndown.png) | ![Burnup](docs/metrics/burnup.png) |
| **累積フロー図 (CFD)** | **フィーバーチャート** |
| ![CFD](docs/metrics/cfd.png) | ![Fever](docs/metrics/fever.png) |

- **バーンダウン**: 残作業（総スコープ − 完了）の実績と、開始日〜目標日の理想線
- **バーンアップ**: 完了数と総スコープ。スコープ追加（途中の増加）が一目で分かる
- **CFD**: 下から Done → In Review → In Progress → Todo の積み上げ。帯の太りはボトルネックの兆候
- **フィーバーチャート**: 横軸＝進捗率、縦軸＝バッファ消費率（計画に対する遅延日数 ÷ バッファ日数）。緑＝安全・黄＝注意・赤＝危険

> 現在の `metrics/history.csv` は動作確認用のダミーデータ（20 日計画・途中でスコープ +4）です。
> 実運用を始めるときはヘッダ行だけを残して中身を消し、`metrics/config.yaml` の期間を実際の計画に合わせてください。

## イシュー駆動開発と GitHub 連携

1. Issue は **機能追加・改善** フォーム（対象レイヤー選択・受入条件必須）で起票する
2. Issue / PR は [project-auto-add.yml](../.github/workflows/project-auto-add.yml) により GitHub Projects へ自動追加される
3. PR は [テンプレート](../.github/PULL_REQUEST_TEMPLATE.md) に沿って `Closes #<番号>` を書き、[CI](../.github/workflows/ci.yml)（`just all`）の通過を確認してマージする
4. マージで Issue がクローズされ、Projects 上で Done に移動 → 翌朝のチャートに反映される

**初期設定（初回のみ）**

1. GitHub Projects (v2) を作成し、Status 列を `Todo` / `In Progress` / `In Review` / `Done` にする（既定の 3 列に **In Review** を追加）
2. Project の **Workflows** で標準ワークフロー **Item closed → Done**（あわせて **Pull request merged → Done**）を ON にする
3. classic PAT（スコープ: `project`, `repo`）を作成し、リポジトリの **Settings → Secrets and variables → Actions → Secrets** に `ADD_TO_PROJECT_PAT` として登録する
4. 同じ画面の **Variables** に `PROJECT_URL`（例: `https://github.com/users/<ユーザー名>/projects/<番号>`）を登録する
   - 2 つのワークフロー（project-auto-add / daily-metrics）はこの 1 つの変数を共有するため、YAML の書き換えは不要です
   - 未登録の間、project-auto-add はスキップされ、daily-metrics は history.csv だけからチャートを描き直します
5. **Actions → Daily project metrics → Run workflow** で初回の収集を手動実行して確認する

## 品質ゲート（フォーマット・静的解析）

- `.clang-format`：LLVM スタイルベース、4 スペースインデント、関数ブレース改行（clang-format 18 で検証）
- `just fmt-check` / `just lint` は違反があると非 0 で終了するため、CI やコミット前チェックにそのまま使えます
- ツールのパスは環境変数 `CLANG_FORMAT` / `CPPCHECK` で差し替えられます

## GitHub Pages への自動公開

`main` ブランチへの push（または手動実行）で
[.github/workflows/pages.yml](../.github/workflows/pages.yml) が
`just cov` → `just wave` → `just docs` → `just site` を実行し、次の構成で公開します。

| パス | 内容 |
|---|---|
| `/` | ランディングページ（設計書・カバレッジへのリンクと最新波形） |
| `/docs/` | Doxygen 設計書 |
| `/coverage/` | gcovr カバレッジレポート |
| `/metrics/` | 波形などのチャート画像 |

**初期設定（初回のみ）**

1. GitHub のリポジトリで **Settings → Pages** を開く
2. **Build and deployment → Source** を **GitHub Actions** に切り替える
3. `main` へ push するか、**Actions → Publish docs & coverage to GitHub Pages → Run workflow** で手動実行する
4. 完了後、`https://<ユーザー名>.github.io/<リポジトリ名>/` で閲覧できます

VS Code では [Coverage Gutters](https://marketplace.visualstudio.com/items?itemName=ryanluker.vscode-coverage-gutters)
拡張が `build-cov/lcov.info` を自動監視し、ガターとルーラーにカバレッジを色分け表示します。
