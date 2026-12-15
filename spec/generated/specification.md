<!-- このファイルは spec/tools/trace.py が spec/usdm/*.yaml とソースのタグから生成する。直接編集しない。 -->

# 仕様書 — 汎用インバータ制御ソフトウェア

| 項目 | 内容 |
|---|---|
| 版 | 0.1.0 |
| 原本 | `spec/usdm/*.yaml`（本書はそこから自動生成） |
| 関連文書 | [要求仕様書（USDM）](requirements-spec.md) / [トレーサビリティマトリクス](traceability-matrix.md) |

要求仕様書の各仕様について、上位の要求・パラメータ・種別・検証方法をまとめる。

- **種別**: 機能 = 実装（コード）へのトレースが必須 / 制約 = 構造や性質の制約で、検証へのトレースだけが必須
- **検証方法**: ソースの `@verifies` / `Verifies:` タグから数えたテスト件数と、USDM に書いた検証手段

## パラメータ

| 名前 | 値 | 単位 | 内容 | 定義グループ |
|---|---|---|---|---|
| `v_per_hz` | 4.0 | V/Hz | V/f 比（定格電圧 200 V ÷ 定格周波数 50 Hz） | VF |
| `max_voltage_v` | 200.0 | V | 出力電圧の上限（インバータの定格出力電圧） | VF |
| `accel_rate_hz_s` | 50.0 | Hz/s | 加減速レート（加速・減速で共通） | VF |
| `control_period_s` | 0.01 | s | 制御周期 | VF |
| `oc_threshold_a` | 15.0 | A | 過電流しきい値（絶対値で判定） | PROT |
| `motor_r_ohm` | 20.0 → 5.0 | Ω | 模擬モータの巻線抵抗（負荷相当）。1.5 s で 5 Ω に急減させる | SIM |
| `motor_l_h` | 0.5 | H | 模擬モータのインダクタンス | SIM |
| `sim_duration_s` | 2.5 | s | 実時間モードの既定の実行時間（標準シナリオの長さ）。0 を指定すると quit の指令まで動き続ける | SIM |
| `tool_sample_period_s` | 0.01 | s | 受信するサンプルの周期（制御周期と同じ。100 Hz） | TOOL |
| `tool_redraw_period_s` | 0.05 以下 | s | 画面の再描画周期（20 fps 以上） | TOOL |
| `tool_latency_max_s` | 0.1 | s | サンプルを受信してから画面に出るまでの遅れの上限 | TOOL |
| `tool_display_window_s` | 5（1〜60） | s | 表示する時間幅の既定値（括弧内は変えられる範囲） | TOOL |
| `tool_buffer_length_s` | 600 | s | 受信したサンプルを保持する長さ（100 Hz で 60,000 サンプル）。超えたら古い順に捨てる | TOOL |
| `tool_pre_trigger_s` | 1.0 | s | トリガ（FAULT への遷移）より前に残して表示する時間 | TOOL |
| `tool_post_trigger_s` | 1.0 | s | トリガより後に表示する時間 | TOOL |
| `tool_uart_baud` | 115200 | bps | 実機と UART でつなぐときの既定の通信速度 | TOOL |
| `tool_udp_port` | 50000 |  | UDP で受信するときの既定のポート番号 | TOOL |
| `tool_test_coverage_min` | 80 | % | GUI 以外（変換・受信・バッファ）の行カバレッジの下限 | TOOL |

## CMD — 運転指令と状態管理（共通）

| 仕様 ID | 仕様 | 上位の要求 | パラメータ | 種別 | 対象 | 検証方法 | 状態 |
|---|---|---|---|---|---|---|---|
| **SPEC-CMD-001** | 起動直後の状態は STOP とし、出力周波数・目標周波数を 0 Hz、出力電圧を 0 V とする | REQ-CMD-01-01 | — | 機能 | C 言語版・Rust 版 | C 言語版: テスト 2 件<br>Rust 版: テスト 2 件 | ✅ 実装済 0.1.0 |
| **SPEC-CMD-002** | STOP 中に運転指令（目標周波数）を受けたら、次の制御周期で RUN に遷移する | REQ-CMD-01-01 | — | 機能 | C 言語版・Rust 版 | C 言語版: テスト 2 件<br>Rust 版: テスト 2 件 | ✅ 実装済 0.1.0 |
| **SPEC-CMD-003** | STOP から RUN に遷移した制御周期のうちに、加減速ランプの計算と出力指令まで実行する | REQ-CMD-01-01 | — | 機能 | C 言語版・Rust 版 | C 言語版: テスト 1 件<br>Rust 版: テスト 1 件 | ✅ 実装済 0.1.0 |
| **SPEC-CMD-004** | 運転指令がない間は STOP を維持し、PWM 出力を指令しない | REQ-CMD-01-01 | — | 機能 | C 言語版・Rust 版 | C 言語版: テスト 1 件<br>Rust 版: テスト 1 件 | ✅ 実装済 0.1.0 |
| **SPEC-CMD-005** | 停止指令を受けたら目標周波数を 0 Hz とし、RUN のまま減速する | REQ-CMD-01-02 | — | 機能 | C 言語版・Rust 版 | C 言語版: テスト 1 件<br>Rust 版: テスト 1 件 | ✅ 実装済 0.1.0 |
| **SPEC-CMD-006** | 停止指令後に出力周波数が 0 Hz 以下になった制御周期で STOP に遷移し、ゲートを遮断して出力電圧を 0 V とする | REQ-CMD-01-02 | — | 機能 | C 言語版・Rust 版 | C 言語版: テスト 2 件<br>Rust 版: テスト 2 件 | ✅ 実装済 0.1.0 |
| **SPEC-CMD-007** | 状態・出力周波数 [Hz]・出力電圧指令 [V]・直近の計測電流 [A] を取得できる | REQ-CMD-02 | — | 機能 | C 言語版・Rust 版 | C 言語版: テスト 2 件<br>Rust 版: テスト 2 件 | ✅ 実装済 0.1.0 |
| **SPEC-CMD-008** | 状態名は STOP・RUN・FAULT の文字列で表す | REQ-CMD-02 | — | 機能 | C 言語版・Rust 版 | C 言語版: テスト 1 件<br>Rust 版: テスト 1 件 | ✅ 実装済 0.1.0 |
| **SPEC-CMD-009** | 範囲外の状態値に対しては状態名として UNKNOWN を返す<br>※ Rust 版は enum と網羅的な match により範囲外の値が型として存在しないため対象外 | REQ-CMD-02 | — | 機能 | C 言語版 | C 言語版: テスト 1 件 | ✅ 実装済 0.1.0 |

## VF — V/f 制御（V/f 制御）

| 仕様 ID | 仕様 | 上位の要求 | パラメータ | 種別 | 対象 | 検証方法 | 状態 |
|---|---|---|---|---|---|---|---|
| **SPEC-VF-001** | 出力電圧を v_per_hz × 出力周波数 とする | REQ-VF-01 | `v_per_hz` | 機能 | C 言語版・Rust 版 | C 言語版: テスト 1 件<br>Rust 版: テスト 1 件 | ✅ 実装済 0.1.0 |
| **SPEC-VF-002** | 出力電圧の上限を max_voltage_v とする（上限を超える周波数では max_voltage_v に固定する） | REQ-VF-01 | `max_voltage_v` | 機能 | C 言語版・Rust 版 | C 言語版: テスト 2 件<br>Rust 版: テスト 2 件 | ✅ 実装済 0.1.0 |
| **SPEC-VF-003** | 出力電圧の下限を 0 V とする（負の周波数が与えられても負の電圧を指令しない） | REQ-VF-01 | — | 機能 | C 言語版・Rust 版 | C 言語版: テスト 1 件<br>Rust 版: テスト 1 件 | ✅ 実装済 0.1.0 |
| **SPEC-VF-004** | RUN 中は、算出した出力電圧と出力周波数を制御周期ごとに PWM へ指令する | REQ-VF-01 | — | 機能 | C 言語版・Rust 版 | C 言語版: テスト 2 件<br>Rust 版: テスト 2 件 | ✅ 実装済 0.1.0 |
| **SPEC-VF-005** | 出力周波数が目標より低いときは、制御周期ごとに accel_rate_hz_s × 制御周期 だけ増やす | REQ-VF-02 | `accel_rate_hz_s`<br>`control_period_s` | 機能 | C 言語版・Rust 版 | C 言語版: テスト 3 件<br>Rust 版: テスト 3 件 | ✅ 実装済 0.1.0 |
| **SPEC-VF-006** | 出力周波数が目標より高いときは、制御周期ごとに accel_rate_hz_s × 制御周期 だけ減らす | REQ-VF-02 | `accel_rate_hz_s`<br>`control_period_s` | 機能 | C 言語版・Rust 版 | C 言語版: テスト 1 件<br>Rust 版: テスト 1 件 | ✅ 実装済 0.1.0 |
| **SPEC-VF-007** | 加減速の結果が目標を行き過ぎる場合は、出力周波数を目標周波数に一致させる | REQ-VF-02 | — | 機能 | C 言語版・Rust 版 | C 言語版: テスト 3 件<br>Rust 版: テスト 3 件 | ✅ 実装済 0.1.0 |
| **SPEC-VF-008** | 出力周波数が目標と一致しているときは出力周波数を変えない | REQ-VF-02 | — | 機能 | C 言語版・Rust 版 | C 言語版: テスト 1 件<br>Rust 版: テスト 1 件 | ✅ 実装済 0.1.0 |

## PROT — 保護（共通）

| 仕様 ID | 仕様 | 上位の要求 | パラメータ | 種別 | 対象 | 検証方法 | 状態 |
|---|---|---|---|---|---|---|---|
| **SPEC-PROT-001** | 出力電流を制御周期ごとに（状態によらず）計測する | REQ-PROT-01 | — | 機能 | C 言語版・Rust 版 | C 言語版: テスト 1 件<br>Rust 版: テスト 1 件 | ✅ 実装済 0.1.0 |
| **SPEC-PROT-002** | 計測電流の絶対値が oc_threshold_a を超えたら過電流と判定する（しきい値ちょうどは正常とする） | REQ-PROT-01 | `oc_threshold_a` | 機能 | C 言語版・Rust 版 | C 言語版: テスト 4 件<br>Rust 版: テスト 5 件 | ✅ 実装済 0.1.0 |
| **SPEC-PROT-003** | STOP・RUN のどちらでも、過電流を検出した制御周期のうちに FAULT へ遷移し、ゲートを遮断する | REQ-PROT-01 | — | 機能 | C 言語版・Rust 版 | C 言語版: テスト 3 件<br>Rust 版: テスト 3 件 | ✅ 実装済 0.1.0 |
| **SPEC-PROT-004** | 過電流の判定を状態ごとの処理より先に行い、過電流を検出した制御周期には PWM 出力を指令しない | REQ-PROT-01 | — | 機能 | C 言語版・Rust 版 | C 言語版: テスト 1 件<br>Rust 版: テスト 1 件 | ✅ 実装済 0.1.0 |
| **SPEC-PROT-005** | FAULT への遷移時に運転指令を解除し、出力周波数・目標周波数を 0 Hz、出力電圧を 0 V に戻す | REQ-PROT-01 | — | 機能 | C 言語版・Rust 版 | C 言語版: テスト 2 件<br>Rust 版: テスト 2 件 | ✅ 実装済 0.1.0 |
| **SPEC-PROT-006** | FAULT 中は運転指令を受け付けない | REQ-PROT-02-01 | — | 機能 | C 言語版・Rust 版 | C 言語版: テスト 1 件<br>Rust 版: テスト 1 件 | ✅ 実装済 0.1.0 |
| **SPEC-PROT-007** | FAULT 中はゲート遮断を維持し、過電流の判定とゲート遮断の指令を繰り返さない | REQ-PROT-02-01 | — | 機能 | C 言語版・Rust 版 | C 言語版: テスト 1 件<br>Rust 版: テスト 1 件 | ✅ 実装済 0.1.0 |
| **SPEC-PROT-008** | 異常リセット指令で FAULT から STOP に戻る。FAULT 以外で異常リセット指令を受けても何もしない | REQ-PROT-02-02 | — | 機能 | C 言語版・Rust 版 | C 言語版: テスト 2 件<br>Rust 版: テスト 2 件 | ✅ 実装済 0.1.0 |

## ARCH — ソフトウェア構造（共通）

| 仕様 ID | 仕様 | 上位の要求 | パラメータ | 種別 | 対象 | 検証方法 | 状態 |
|---|---|---|---|---|---|---|---|
| **SPEC-ARCH-001** | ハードウェアへのアクセスは HAL インタフェース（PWM 電圧指令・電流計測・ゲート遮断）経由に限る | REQ-ARCH-01 | — | 機能 | C 言語版・Rust 版 | テスト（C 言語版・Rust 版）: Fake HAL を注入した app 層の単体テストで、ハードウェアなしに全状態遷移を検証する | ✅ 実装済 0.1.0 |
| **SPEC-ARCH-002** | 層の依存方向を app → middleware、app → hal、driver → hal に限り、違反はビルドエラーにする | REQ-ARCH-02 | — | 制約 | C 言語版・Rust 版 | レビュー・確認（C 言語版・Rust 版）: 禁止した依存（app から driver）を書くとビルドが失敗することを確認する（テスト設計書 AT-02） | ✅ 実装済 0.1.0 |
| **SPEC-ARCH-003** | 上位 3 層（app・middleware・hal）は OS・標準ライブラリに依存しない（C は <stdbool.h> のみ、Rust は no_std） | REQ-ARCH-02 | — | 制約 | C 言語版・Rust 版 | C 言語版: テスト 1 件<br>Rust 版: テスト 1 件 | ✅ 実装済 0.1.0 |

## SIM — PC シミュレーション（共通）

| 仕様 ID | 仕様 | 上位の要求 | パラメータ | 種別 | 対象 | 検証方法 | 状態 |
|---|---|---|---|---|---|---|---|
| **SPEC-SIM-001** | 模擬モータを RL 一次遅れ回路とし、i ← i + dt × (V − R·i) / L で積分する。ゲート遮断中は V = 0 とする | REQ-SIM-01 | `motor_r_ohm`<br>`motor_l_h` | 機能 | C 言語版・Rust 版 | Rust 版: テスト 2 件<br>テスト（C 言語版）: just parity（Rust 版との CSV 完全一致。Rust 版の justfile で実行） | ✅ 実装済 0.1.0 |
| **SPEC-SIM-002** | 標準シナリオは制御周期 0.01 s で 0〜2.5 s（251 周期）とし、0.1 s に 50 Hz の運転指令、1.5 s に負荷抵抗を 5 Ω に変更する | REQ-SIM-01 | — | 機能 | C 言語版・Rust 版 | Rust 版: テスト 2 件<br>テスト（C 言語版）: just parity（Rust 版との CSV 完全一致。Rust 版の justfile で実行） | ✅ 実装済 0.1.0 |
| **SPEC-SIM-003** | 結果を CSV（time_s,state,freq_hz,voltage_v,current_a）で標準出力に出す。時刻・周波数・電圧は小数 2 桁、電流は小数 3 桁とする | REQ-SIM-02 | — | 機能 | C 言語版・Rust 版 | Rust 版: テスト 1 件<br>テスト（C 言語版）: just parity（Rust 版との CSV 完全一致。Rust 版の justfile で実行） | ✅ 実装済 0.1.0 |
| **SPEC-SIM-004** | C 版と Rust 版の CSV は、同じシナリオでバイト単位で一致する | REQ-SIM-02 | — | 制約 | C 言語版・Rust 版 | Rust 版: テスト 1 件<br>テスト（C 言語版）: just parity（Rust 版との CSV 完全一致。CI の rust ジョブで毎回実行） | ✅ 実装済 0.1.0 |
| **SPEC-SIM-005** | 起動オプション --realtime を付けると、制御周期ごとに実時間に合わせて SPEC-SIM-003 の CSV を 1 行ずつ出力し、行ごとに flush する。オプションなしの動作と出力は今までどおりとする（SPEC-SIM-004 を保つ） | REQ-SIM-03 | — | 機能 | C 言語版・Rust 版 | C 言語版: テスト 6 件<br>Rust 版: テスト 6 件 | ✅ 実装済 0.5.0 |
| **SPEC-SIM-006** | 実時間モードの実行時間を --duration で指定できる。既定は sim_duration_s とし、0 なら quit の指令まで動き続ける | REQ-SIM-03 | `sim_duration_s` | 機能 | C 言語版・Rust 版 | C 言語版: テスト 7 件<br>Rust 版: テスト 7 件 | ✅ 実装済 0.5.0 |
| **SPEC-SIM-007** | 実時間モードでは標準入力から 1 行 1 指令を受け付ける（run <周波数 Hz> / stop / reset / load <抵抗 Ω> / quit）。指令は次の制御周期の始めに反映する。形式の違う指令は無視し、理由を標準エラーに出す | REQ-SIM-04 | — | 機能 | C 言語版・Rust 版 | C 言語版: テスト 8 件<br>Rust 版: テスト 8 件 | ✅ 実装済 0.5.0 |
| **SPEC-SIM-008** | 指令の形式と反映のタイミングは C 版と Rust 版で同じとし、同じ指令列に対して同じ CSV を出す | REQ-SIM-04 | — | 制約 | C 言語版・Rust 版 | C 言語版: テスト 7 件<br>Rust 版: テスト 8 件 | ✅ 実装済 0.5.0 |

## TOOL — リアルタイム波形表示ツール（共通）

| 仕様 ID | 仕様 | 上位の要求 | パラメータ | 種別 | 対象 | 検証方法 | 状態 |
|---|---|---|---|---|---|---|---|
| **SPEC-TOOL-001** | 出力周波数 [Hz]・出力電圧 [V]・出力電流 [A] を縦に並べた 3 つのグラフに共通の時間軸で描き、状態（STOP / RUN / FAULT）は各グラフの背景の帯として色分けする | REQ-TOOL-01-01 | — | 機能 | 波形表示ツール（Python） | 波形表示ツール（Python）: テスト 3 件 | ✅ 実装済 0.5.0 |
| **SPEC-TOOL-002** | tool_sample_period_s 周期のサンプルを取りこぼさずに受け取り、tool_redraw_period_s 以下の周期で再描画する。受信から表示までの遅れは tool_latency_max_s 以下とする | REQ-TOOL-01-01 | `tool_sample_period_s`<br>`tool_redraw_period_s`<br>`tool_latency_max_s` | 機能 | 波形表示ツール（Python） | 波形表示ツール（Python）: テスト 3 件 | ✅ 実装済 0.5.0 |
| **SPEC-TOOL-003** | 表示する時間幅を tool_display_window_s の範囲で変えられ、最新の時刻に合わせて時間軸が流れる | REQ-TOOL-01-02 | `tool_display_window_s` | 機能 | 波形表示ツール（Python） | 波形表示ツール（Python）: テスト 3 件 | ✅ 実装済 0.5.0 |
| **SPEC-TOOL-004** | 一時停止中は受信を続けたまま表示だけを止め、拡大・移動ができる。再開すると最新の時刻の表示に戻る | REQ-TOOL-01-02 | — | 機能 | 波形表示ツール（Python） | 波形表示ツール（Python）: テスト 2 件 | ✅ 実装済 0.5.0 |
| **SPEC-TOOL-005** | 状態が FAULT に変わったときをトリガとし、その前 tool_pre_trigger_s と後 tool_post_trigger_s の波形を止めて表示する。トリガの有効・無効は画面で切り替えられる | REQ-TOOL-01-03 | `tool_pre_trigger_s`<br>`tool_post_trigger_s` | 機能 | 波形表示ツール（Python） | 波形表示ツール（Python）: テスト 7 件 | ✅ 実装済 0.5.0 |
| **SPEC-TOOL-006** | データ取得を共通のインタフェース（開始・停止・サンプルの受け取り）とし、シミュレータのプロセス（標準出力）・UART（既定 tool_uart_baud）・UDP（既定ポート tool_udp_port）の 3 種類を実装する。接続先は起動オプションで選ぶ | REQ-TOOL-02 | `tool_uart_baud`<br>`tool_udp_port` | 機能 | 波形表示ツール（Python） | 波形表示ツール（Python）: テスト 12 件 | ✅ 実装済 0.5.0 |
| **SPEC-TOOL-007** | 受信した 1 行を SPEC-SIM-003 の CSV 形式としてサンプル（時刻・状態・周波数・電圧・電流）に変換する。ヘッダ行・形式の違う行・途中で切れた行は捨てて件数を数え、表示は続ける | REQ-TOOL-02 | — | 機能 | 波形表示ツール（Python） | 波形表示ツール（Python）: テスト 12 件 | ✅ 実装済 0.5.0 |
| **SPEC-TOOL-008** | 取得は描画と別のスレッドで行い、サンプルを tool_buffer_length_s 分のリングバッファに入れる。描画が遅れても受信したサンプルは捨てない（バッファが一杯のときだけ古い順に捨て、その件数を表示する） | REQ-TOOL-02 | `tool_buffer_length_s` | 機能 | 波形表示ツール（Python） | 波形表示ツール（Python）: テスト 8 件 | ✅ 実装済 0.5.0 |
| **SPEC-TOOL-009** | 運転（目標周波数を指定）・停止・異常リセットのボタンで、SPEC-SIM-007 の指令を接続先に送る | REQ-TOOL-03 | — | 機能 | 波形表示ツール（Python） | 波形表示ツール（Python）: テスト 9 件 | ✅ 実装済 0.5.0 |
| **SPEC-TOOL-010** | 実行中にシミュレーション条件（負荷抵抗）を変える指令を送れる。実機に接続しているときは、シミュレーション条件の操作を無効にする | REQ-TOOL-03 | — | 機能 | 波形表示ツール（Python） | 波形表示ツール（Python）: テスト 7 件 | ✅ 実装済 0.5.0 |
| **SPEC-TOOL-011** | 表示中のデータを SPEC-SIM-003 と同じ CSV 形式で保存できる。保存した CSV や sim_inv の出力を読み込み、同じ画面で再生できる。再生の速さは実時間の倍率で選べ、0 なら一度に読み込む | REQ-TOOL-04 | — | 機能 | 波形表示ツール（Python） | 波形表示ツール（Python）: テスト 10 件 | ✅ 実装済 0.5.0 |
| **SPEC-TOOL-012** | 表示中の画面を PNG で保存できる | REQ-TOOL-04 | — | 機能 | 波形表示ツール（Python） | 波形表示ツール（Python）: テスト 1 件 | ✅ 実装済 0.5.0 |
| **SPEC-TOOL-013** | uv で依存を管理し、uv run の 1 コマンドで起動できる。Windows と Linux（WSL）で動く | REQ-TOOL-05 | — | 制約 | 波形表示ツール（Python） | 波形表示ツール（Python）: テスト 1 件<br>デモ（波形表示ツール（Python））: CI の tool ジョブ（Linux・Windows）で uv run による起動（--help・記録の再生・Linux では実物の sim_inv）を確かめる | ✅ 実装済 0.5.0 |
| **SPEC-TOOL-014** | GUI 以外（変換・受信・バッファ）を pytest で検査し、行カバレッジを tool_test_coverage_min 以上とする。CI で ruff と pytest を実行する | REQ-TOOL-05 | `tool_test_coverage_min` | 制約 | 波形表示ツール（Python） | 解析（波形表示ツール（Python））: CI の pytest --cov の結果 | ✅ 実装済 0.5.0 |
