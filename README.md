# embedded-dx-starter

[![CI](https://github.com/aztechaz357/embedded-dx-starter/actions/workflows/ci.yml/badge.svg)](https://github.com/aztechaz357/embedded-dx-starter/actions/workflows/ci.yml)
[![Publish docs & coverage to GitHub Pages](https://github.com/aztechaz357/embedded-dx-starter/actions/workflows/pages.yml/badge.svg)](https://github.com/aztechaz357/embedded-dx-starter/actions/workflows/pages.yml)

組込み C 開発のモダン化（DX）を提案するためのスターターリポジトリです。
完全無料・企業利用 OK の OSS だけで、レイヤード設計・TDD・カバレッジ計測・静的解析・
設計書の自動生成と公開までを一気通貫で回せることを示します。

文書で使う用語の意味は、[用語集](GLOSSARY.md) にまとめています。
開発は feature ブランチで行います。進め方は [開発のルール](CONTRIBUTING.md) を参照してください。

## 🌐 公開サイト（GitHub Pages）

**https://aztechaz357.github.io/embedded-dx-starter/**

| ページ | 内容 |
|---|---|
| [トップ](https://aztechaz357.github.io/embedded-dx-starter/) | 最新のシミュレーション波形と各レポートへのリンク |
| [設計書](https://aztechaz357.github.io/embedded-dx-starter/docs/) | Doxygen + Graphviz + Mermaid（構造図・状態遷移図・シーケンス図・呼び出しグラフ） |
| [動作の説明アニメーション](https://aztechaz357.github.io/embedded-dx-starter/animations/) | 制御周期の流れ・V/f 制御と異常停止・過電流の判定・ベクトル制御の動画（作り方は [tools/animations](tools/animations/README.md)） |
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
自動更新には、トークン `ADD_TO_PROJECT_PAT` の登録が必要です（[手順](#token-setup)）。

<!-- item-progress:start -->
**基準日: 2027-01-02（朝の時点）**

| No. | アイテム | 担当者 | 開始日 | 完了予定日 | 累計 計画 | 累計 実績 | 差 | 日次 計画 | 日次 実績 | 次の1日で必要 | 週次 計画 | 週次 実績 | 次の1週で必要 | Action |
|---:|---|---|---|---|---:|---:|---|---:|---:|---:|---:|---:|---:|---|
| 1 | [#1](https://github.com/aztechaz357/embedded-dx-starter/issues/1) C 版インバータ模擬ソフトウェア（4 層アーキテクチャ） | @aztechaz357 | 2026-12-13 | 2026-12-13 | 100.0% | 100.0% | 🟢 +0.0 | +0.0 | +0.0 | +0.0 | +0.0 | +0.0 | +0.0 | - |
| 2 | [#6](https://github.com/aztechaz357/embedded-dx-starter/issues/6) Rust 版（C 版と CSV 完全一致） | @aztechaz357 | 2026-12-13 | 2026-12-13 | 100.0% | 100.0% | 🟢 +0.0 | +0.0 | +0.0 | +0.0 | +0.0 | +0.0 | +0.0 | - |
| 3 | [#10](https://github.com/aztechaz357/embedded-dx-starter/issues/10) アーキテクチャ設計書・テスト設計書 | @aztechaz357 | 2026-12-14 | 2026-12-14 | 100.0% | 100.0% | 🟢 +0.0 | +0.0 | +0.0 | +0.0 | +0.0 | +0.0 | +0.0 | - |
| 4 | [#14](https://github.com/aztechaz357/embedded-dx-starter/issues/14) 要求仕様（USDM）とトレーサビリティの自動生成 | @aztechaz357 | 2026-12-14 | 2026-12-14 | 100.0% | 100.0% | 🟢 +0.0 | +0.0 | +0.0 | +0.0 | +0.0 | +0.0 | +0.0 | - |
| 5 | [#18](https://github.com/aztechaz357/embedded-dx-starter/issues/18) テストの拡充（テスト設計書 9 章の追加候補） | @aztechaz357 | 2026-12-15 | 2026-12-18 | 100.0% | 100.0% | 🟢 +0.0 | +0.0 | +0.0 | +0.0 | +0.0 | +0.0 | +0.0 | - |
| 6 | [#24](https://github.com/aztechaz357/embedded-dx-starter/issues/24) 過電流フィルタ（連続 N 回超過でトリップ） | @aztechaz357 | 2026-12-21 | 2026-12-25 | 100.0% | 100.0% | 🟢 +0.0 | +0.0 | +0.0 | +0.0 | +80.0 | +0.0 | +0.0 | - |
| 7 | [#29](https://github.com/aztechaz357/embedded-dx-starter/issues/29) CI に MISRA-C チェックを追加 | @aztechaz357 | 2026-12-24 | 2026-12-28 | 100.0% | 100.0% | 🟢 +0.0 | +33.3 | +0.0 | +0.0 | +100.0 | +0.0 | +0.0 | - |
| 8 | [#32](https://github.com/aztechaz357/embedded-dx-starter/issues/32) ベクトル制御の追加 | @aztechaz357 | 2027-01-04 | 2027-01-29 | 0.0% | 100.0% | 🟢 +100.0 | +0.0 | +0.0 | +0.0 | +0.0 | +0.0 | +0.0 | - |
| 9 | [#39](https://github.com/aztechaz357/embedded-dx-starter/issues/39) 実機ドライバ層（STM32）の追加 | @aztechaz357 | 2027-02-01 | 2027-02-19 | 0.0% | 80.0% | 🟢 +80.0 | +0.0 | +0.0 | +0.0 | +0.0 | +0.0 | +0.0 | - |
| 10 | [#44](https://github.com/aztechaz357/embedded-dx-starter/issues/44) リアルタイム波形表示エンジニアリングツール（Python） | @aztechaz357 | 2027-02-22 | 2027-03-12 | 0.0% | 100.0% | 🟢 +100.0 | +0.0 | +0.0 | +0.0 | +0.0 | +0.0 | +0.0 | - |
| 11 | [#87](https://github.com/aztechaz357/embedded-dx-starter/issues/87) [Epic] 波形を見ながら変数を選び、値を変えられるデバッグツール | - | - | - | - | 100.0% | 日付が未入力 | - | +0.0 | - | - | +0.0 | - | - |

差: 🟢 計画どおりか先行 / 🟡 10 ポイント未満の遅れ / 🔴 10 ポイント以上の遅れ。計画は営業日（土日・祝日・設定した休日を除く）で計算。日次・週次の実績は前の営業日（5 営業日前）の記録があるときに出ます。
<!-- item-progress:end -->

## 🔑 GitHub Projects 連携の設定（トークンの登録）<a id="token-setup"></a>

毎朝の進捗集計（[daily-metrics.yml](.github/workflows/daily-metrics.yml)）と、Issue / PR を Project に自動で入れる処理（[project-auto-add.yml](.github/workflows/project-auto-add.yml)）は、
[GitHub Projects「embedded-dx-starter 開発ロードマップ」](https://github.com/users/aztechaz357/projects/11) を読み書きします。
Actions が自動で使う `GITHUB_TOKEN` はリポジトリの中しか操作できず、ユーザーが持つ Project には触れられないため、
**個人のトークン（PAT）を Secret `ADD_TO_PROJECT_PAT` として登録**します。トークンも Actions も無料です（public リポジトリは Actions の実行時間が無制限）。

| 登録するもの | 場所 | 値 |
|---|---|---|
| Secret `ADD_TO_PROJECT_PAT` | Settings → Secrets and variables → Actions → **Secrets** | 手順 1 で作るトークン |
| Variable `PROJECT_URL` | Settings → Secrets and variables → Actions → **Variables** | `https://github.com/users/aztechaz357/projects/11` |

> **順番に注意**: 先に Secret を登録してから Variable を登録します。
> `PROJECT_URL` があると project-auto-add が動き始めるため、Secret がない状態だと Issue を作るたびにジョブが失敗します。

### 1. トークン（classic PAT）を作る

1. GitHub にログインし、[Settings → Developer settings → Personal access tokens → Tokens (classic)](https://github.com/settings/tokens) を開く
   （右上のアイコン → **Settings** → 左のメニューの一番下 **Developer settings**）
2. **Generate new token** → **Generate new token (classic)** を選ぶ
   - スコープを選んだ状態で開くリンク: [新しいトークンを作る（project・public_repo）](https://github.com/settings/tokens/new?scopes=project,public_repo&description=embedded-dx-starter%20ADD_TO_PROJECT_PAT)
3. 次のとおり入力して **Generate token** を押す

   | 項目 | 入力 |
   |---|---|
   | Note | `embedded-dx-starter ADD_TO_PROJECT_PAT`（何に使うかわかる名前） |
   | Expiration | `90 days` など（無期限は避ける） |
   | Select scopes | **`project`**（Project の読み書き）と **`public_repo`**（public リポジトリの Issue の読み取り）だけにチェック |

   リポジトリを private にした場合は、`public_repo` の代わりに `repo` を選びます。
4. 表示された `ghp_...` で始まる文字列をコピーする。**この画面を閉じると二度と表示されない**ので、次の手順まで閉じない

### 2. Secret `ADD_TO_PROJECT_PAT` を登録する

**.env で管理する場合（おすすめ）**

トークンをリポジトリ直下の `.env` に保存しておくと、GitHub への登録と、手元での集計（`just charts-live`）の両方で同じ値を使えます。
`.env` は [.gitignore](.gitignore) に入っているのでコミットされません（コミットされるのはひな形の [.env.example](.env.example) だけです）。

```powershell
Copy-Item .env.example .env
```

```powershell
notepad .env
```

`ADD_TO_PROJECT_PAT=` の後ろに手順 1 のトークンを貼り付けて保存し、次のコマンドで値が入っているかを確認します（GitHub には送りません）。

```powershell
just github-env-check
```

問題なければ、Secret `ADD_TO_PROJECT_PAT` と Variable `PROJECT_URL` を、この順にまとめて登録します（手順 3 も済みます）。
トークンは `gh` の標準入力に渡すので、コマンドの履歴には残りません。

```powershell
just github-env
```

**ブラウザで登録する場合**

1. [リポジトリの Settings → Secrets and variables → Actions](https://github.com/aztechaz357/embedded-dx-starter/settings/secrets/actions) を開く
2. **Secrets** タブの **New repository secret** を押す
3. **Name** に `ADD_TO_PROJECT_PAT`、**Secret** に手順 1 でコピーしたトークンを貼り付けて **Add secret** を押す

**gh コマンドで登録する場合**

```powershell
gh secret set ADD_TO_PROJECT_PAT -R aztechaz357/embedded-dx-starter
```

`? Paste your secret` と表示されたらトークンを貼り付けて Enter を押します（入力は画面に表示されません）。
トークンをコマンドの引数に直接書くと、シェルの履歴に残るので避けてください。

### 3. Variable `PROJECT_URL` を登録する

**ブラウザ**: 同じ画面の **Variables** タブ → **New repository variable** → Name `PROJECT_URL`、Value `https://github.com/users/aztechaz357/projects/11` → **Add variable**

**gh コマンド**:

```powershell
gh variable set PROJECT_URL -R aztechaz357/embedded-dx-starter --body "https://github.com/users/aztechaz357/projects/11"
```

### 4. 動作を確認する

1. [Actions → Daily project metrics](https://github.com/aztechaz357/embedded-dx-starter/actions/workflows/daily-metrics.yml) の **Run workflow** を押す（または下のコマンド）

   ```powershell
   gh workflow run daily-metrics.yml -R aztechaz357/embedded-dx-starter
   ```

2. 成功すると `chore(metrics): daily snapshot …` のコミットが自動で入り、README の表と [進捗ページ](https://aztechaz357.github.io/embedded-dx-starter/progress/) が更新される
3. Issue を 1 件作り、Project に自動で追加されることを確かめる

ログの `updated history.csv: …` と `updated items.json …` の行が、Project から読めた印です。
`running in offline mode` と出る場合は、Secret か Variable の名前が違っています。

### 自動コミット用の鍵の管理

`main` は直接 push できないように保護しています。毎朝の自動コミットだけは、専用の鍵（deploy key `daily-metrics`）で push します。
鍵は `.env` の `METRICS_DEPLOY_KEY` に保存します。GitHub からは読み戻せないので、`.env` を安全な場所に控えておいてください。

**鍵の作成から、毎朝の自動コミットまで**

```mermaid
flowchart TB
    NEW["just github-env-new-key<br/>鍵を作る"] --> ENV[("手元の .env<br/>METRICS_DEPLOY_KEY<br/>（Git の対象外）")]
    ENV -.->|控える| BACKUP[("安全な場所の控え")]
    ENV --> REG["just github-env<br/>GitHub に登録する"]
    subgraph GH["GitHub"]
        SECRET["秘密鍵<br/>Environment daily-metrics の Secret<br/>（main で動くときだけ読める）"]
        PUBLIC["公開鍵<br/>deploy key daily-metrics<br/>（書き込みを許可）"]
        DAILY["daily-metrics.yml<br/>毎朝の自動コミット"]
        MAIN["main<br/>（ruleset protect-main で保護）"]
        SECRET -->|秘密鍵を読む| DAILY
        DAILY -->|秘密鍵で push| MAIN
        PUBLIC -->|保護の例外として許可| MAIN
    end
    REG --> SECRET
    REG --> PUBLIC
```

**困ったときの復帰の手順**

```mermaid
flowchart TB
    START(["自動コミットが push できない<br/>または鍵が漏れた"]) --> LEAK{"鍵が漏れた？"}
    LEAK -->|はい| DEL["GitHub の deploy key<br/>daily-metrics を消す"]
    LEAK -->|いいえ| HAVE{".env か控えに<br/>鍵がある？"}
    HAVE -->|はい| REG["just github-env<br/>GitHub に登録する"]
    HAVE -->|いいえ| DEL
    DEL --> LINE["古い METRICS_DEPLOY_KEY の行が<br/>.env にあれば消す"]
    LINE --> NEW["just github-env-new-key<br/>新しい鍵を作る"]
    NEW --> REG
    REG --> RUN["gh workflow run daily-metrics.yml<br/>自動コミットを動かして確かめる"]
```

- **GitHub の設定が消えたとき**: `.env` がある状態で `just github-env` を実行すると、同じ鍵を登録し直します
- **`.env` をなくしたとき・鍵が漏れたとき**: [Deploy keys](https://github.com/aztechaz357/embedded-dx-starter/settings/keys) で `daily-metrics` を消し、`.env` に `METRICS_DEPLOY_KEY` の行があれば消してから、新しい鍵を作って登録します

  ```powershell
  just github-env-new-key
  ```

  ```powershell
  just github-env
  ```

### トークンの期限が切れたとき・漏れたとき

- 期限の 1 週間ほど前に GitHub からメールが届きます。[Tokens (classic)](https://github.com/settings/tokens) でトークンを開き **Regenerate token** を押し、`.env` を書き換えて `just github-env` を実行します（手順 2 で Secret を上書きするのと同じです）
- 期限が切れると daily-metrics が `401 Client Error: Unauthorized` で失敗し、進捗が更新されなくなります
- `project not found or not accessible` や `GraphQL: … INSUFFICIENT_SCOPES` で失敗する場合は、トークンに `project` スコープが付いていません
- トークンを Issue・チャット・コミットに貼らないでください。漏れた場合は、すぐに [Tokens (classic)](https://github.com/settings/tokens) で **Delete** し、作り直して登録し直します
- Secret の値はログに表示されません（Actions が `***` に置き換えます）

## 📦 プロジェクト

### [embedded-inverter-blueprint-c](embedded-inverter-blueprint-c/)

汎用インバータ模擬ソフトウェア（C11）。PC 上の RL 模擬モータで V/f 運転と過電流トリップを再現します。

- 4 層レイヤード（app → middleware → hal → hardware）と共通の library ＋ DIP（Dependency Inversion Principle：依存性逆転の原則）。依存方向は CMake と ctest で機械的に強制
- GoogleTest による TDD（Fake HAL 注入）、gcovr で行・分岐カバレッジ 100%
- clang-format / cppcheck（MISRA C:2012 の検査を含む）による品質ゲート
- matplotlib による波形グラフの自動生成
- リアルタイム OS（TOPPERS/ASP3）を使うファームウェアもある。保護の判定を 1 ms、出力を 5 ms、記録を 10 ms のタスクに分けて、過電流を早く止める（[rtos/README.md](embedded-inverter-blueprint-c/rtos/README.md)）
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

- Cargo Workspace の 14 クレート（ライブラリ 11 個と実行ファイル 3 つ）。依存方向は各クレートの `Cargo.toml` で強制（違反すると `use` がコンパイルエラー）
- app / middleware / hal は `#![no_std]`。Cortex-M4F（`thumbv7em-none-eabihf`）向けにクロスビルドを確認
- `trait HalInverter` ＋ ジェネリクスによる静的ディスパッチの DI、`FakeHal` によるテスト
- NUCLEO-G474RE のファームウェア（仮想評価ボードで確認。実機では未確認）
- rustfmt / clippy（`-D warnings`）、cargo-llvm-cov でカバレッジ 100%（分岐は nightly で計測）、cargo doc ＋ Mermaid の設計書
- 公開サイト: [/rs/](https://aztechaz357.github.io/embedded-dx-starter/rs/)。C 言語版との比較表は [embedded-inverter-blueprint-rs/README.md](embedded-inverter-blueprint-rs/README.md#c-言語版との比較) にあります

```bash
cd embedded-inverter-blueprint-rs
just all      # fmt-check → lint → test → cov → wave → docs
just parity   # C 言語版と CSV が完全一致するか確認
```

### [tools/waveform-viewer](tools/waveform-viewer/) — リアルタイム波形表示ツール（Python）

制御ソフトの出力周波数・電圧・電流・状態を、オシロスコープのように実時間で表示するツールです。シミュレータ（C 版・Rust 版の `sim_inv`）と実機（UART・UDP）に、取得元の差し替えだけでつなげます。

- 3 段のグラフと状態の帯、表示幅・一時停止・FAULT トリガ（pyqtgraph + Qt）
- オシロスコープと同じ操作（観測の停止、信号の値でのトリガ、四角で囲む拡大・縮小、カーソル）と、信号を押すと波形が出る制御ブロック図
- 操作パネル（運転・停止・異常リセット・負荷抵抗）、CSV の保存・再生と PNG の保存
- 見る変数を選び、制御の設定値を、止めずに変えられる（シミュレータと、調整用のファームウェア）
- 仮想評価ボードの負荷・外乱・故障と正しい動きを、状態遷移図（Mermaid）のテストシナリオに書いて実行し、合否を出せる
- uv で依存を管理（`uv.lock`）。CI で ruff と pytest（GUI 以外のカバレッジ 80 % 以上）を Linux・Windows で実行し、Linux では C 版・Rust 版の `sim_inv` とつなぐシステム統合テストも動かす

![FAULT トリガで止めた画面](tools/waveform-viewer/docs/screenshot-trigger.png)

```bash
cd tools/waveform-viewer
uv run waveform-viewer --sim ../../embedded-inverter-blueprint-c/build/bin/sim_inv
uv run pytest --cov   # テスト（GUI 以外のカバレッジ 80 % 未満で失敗）
```

### [tools/virtual-board](tools/virtual-board/) — 仮想評価ボードと仮想モータ（Renode）

評価ボード（NUCLEO-G474RE）・インバータ・誘導電動機をソフトウェアで作り、実機に書き込むのと同じファームウェアを PC で動かします。

- C 版・Rust 版のファームウェアを同じテストで確かめる（運転・停止・過電流トリップ・異常リセット・短絡時のハードウェア遮断など。CI で毎回実行）。ASP3 を使う C 版は、タスクの周期も確かめる
- 波形表示ツールを実機と同じようにつなげ、負荷トルク・外乱・故障を変えながら波形を見られる
- 調整用のファームウェア（C 版・Rust 版）では、波形を見ながら、変数を選び、設定値を変えられる
- 実機での確認はまだ行っていません（[#43](https://github.com/aztechaz357/embedded-dx-starter/issues/43)）

```bash
cd embedded-inverter-blueprint-c && just stm32    # ファームウェアをビルド
cd ../tools/virtual-board && just install && just test && just test-integration   # Rust 版は、Rust 版のフォルダで just stm32 → just test-rs && just test-integration-rs
```

### テストの分類

C 版・Rust 版・波形表示ツールのテストは、JSTQB Foundation Level シラバス V4.0 のテストレベルで分けています。ケース ID の接頭辞で分かり、分類の誤りは CI で検出します。

| レベル | ID | 例 |
|---|---|---|
| コンポーネントテスト | `UT-` | 制御則の 1 つの関数、Fake HAL をつないだ Application 層 |
| コンポーネント統合テスト | `IT-` | Application 層から模擬モータまでをつないだ閉ループ |
| システムテスト | `ST-`・`VB-`・`TN-`・`RT-` | `sim_inv` 全体の標準シナリオ、仮想評価ボードで動かすファームウェア全体（`TN-` は調整用、`RT-` は ASP3 のタスク） |
| システム統合テスト | `SIT-` | 波形表示ツールと、`sim_inv`・ファームウェアの接続 |
| 受け入れテスト | `AT-` | 操作者の使い方で、要求が満たされているか |

詳しくはテスト設計書（[C 版](embedded-inverter-blueprint-c/docs/design/test-design.md)・[Rust 版](embedded-inverter-blueprint-rs/docs/design/test-design.md)）の 2 章にあります。実機でのテストと、利用者による受け入れはまだ行っていません。

### [spec](spec/) — 要求仕様（USDM）とトレーサビリティ

C 言語版・Rust 版に共通の要求と仕様を、XDDP の USDM 形式の YAML で一元管理します。
要求仕様書・仕様書・トレーサビリティマトリクス・設計書のテストケース表は、YAML とソースコードのタグ（`@trace` / `@verifies`）から自動生成します。

- 要求 → 仕様 → 実装（関数）→ テストを双方向にたどれる。XDDP 形式の「仕様 × モジュール」マトリクスで変更の影響範囲を確認できる
- CI の `trace` ジョブが、トレース漏れ（実装・テストのない仕様、仕様を書いていないテスト）と生成物の古さを検出する
- 制御方式（V/f 制御など）ごとに YAML を分けている。ベクトル制御を例に、制御方式を追加する手順は [spec/README.md](spec/README.md#制御方式を追加する例-ベクトル制御) にあります

```bash
just trace         # 要求仕様書・仕様書・トレーサビリティマトリクスを生成（リポジトリのルートで実行）
just trace-check   # トレース漏れ・生成物の古さを検査（CI と同じ）
```
