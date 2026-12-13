<!-- このファイルは spec/tools/trace.py が spec/usdm/*.yaml とソースのタグから生成する。直接編集しない。 -->

# トレーサビリティマトリクス — 汎用インバータ制御ソフトウェア

| 項目 | 内容 |
|---|---|
| 版 | 0.1.0 |
| 原本 | `spec/usdm/*.yaml` とソースの `@trace` / `@verifies`（Rust は `Trace:` / `Verifies:`）タグ |
| 関連文書 | [要求仕様書（USDM）](requirements-spec.md) / [仕様書](specification.md) |

## 1. カバレッジ

| 実装 | 対象の仕様（実装済） | 実装へのトレースあり | 検証ありの仕様 | 未トレース |
|---|---:|---:|---:|---:|
| C 言語版 | 32 | 29 / 29 | 32 / 32 | ✅ 0 |
| Rust 版 | 31 | 28 / 28 | 31 / 31 | ✅ 0 |

計画中（未実装）の仕様: 0 件。

## 2. 縦のトレース（要求 → 仕様 → 実装 → 検証）

仕様ごとに、実装している関数と検証しているテストを示す。リンク先はソースファイル。
❌ はトレースがないこと（CI で失敗する）、— は制約のため実装トレースが不要なことを示す。

### CMD — 運転指令と状態管理

| 要求 | 仕様 | C 言語版 実装 | C 言語版 検証 | Rust 版 実装 | Rust 版 検証 | 判定 |
|---|---|---|---|---|---|---|
| REQ-CMD-01-01 | **SPEC-CMD-001** 起動直後の状態は STOP とし、出力周波数・目標周波数を 0 Hz、出力電圧を 0 V とする | [app_init](../../embedded-inverter-blueprint-c/layers/01_app/include/app_state.h)<br>[vf_init](../../embedded-inverter-blueprint-c/layers/02_middleware/include/control_vf.h) | [UT-APP-01](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp)<br>[UT-MW-01](../../embedded-inverter-blueprint-c/tests/test_middleware_vf.cpp) | [InverterApp::new](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs)<br>[ControlVf::new](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs) | [UT-APP-01](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs)<br>[UT-MW-01](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs) | ✅ |
| REQ-CMD-01-01 | **SPEC-CMD-002** STOP 中に運転指令（目標周波数）を受けたら、次の制御周期で RUN に遷移する | [app_start](../../embedded-inverter-blueprint-c/layers/01_app/include/app_state.h)<br>[app_tick](../../embedded-inverter-blueprint-c/layers/01_app/include/app_state.h)<br>[vf_set_target](../../embedded-inverter-blueprint-c/layers/02_middleware/include/control_vf.h) | [UT-APP-03](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp)<br>[UT-APP-07](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp) | [InverterApp::start](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs)<br>[InverterApp::tick](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs)<br>[ControlVf::set_target](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs) | [UT-APP-03](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs)<br>[UT-APP-07](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs) | ✅ |
| REQ-CMD-01-01 | **SPEC-CMD-003** STOP から RUN に遷移した制御周期のうちに、加減速ランプの計算と出力指令まで実行する | [app_tick](../../embedded-inverter-blueprint-c/layers/01_app/include/app_state.h)<br>[app_handle_run](../../embedded-inverter-blueprint-c/layers/01_app/src/app_state.c) | [UT-APP-03](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp) | [InverterApp::tick](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs)<br>[InverterApp::handle_run](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs) | [UT-APP-03](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs) | ✅ |
| REQ-CMD-01-01 | **SPEC-CMD-004** 運転指令がない間は STOP を維持し、PWM 出力を指令しない | [app_tick](../../embedded-inverter-blueprint-c/layers/01_app/include/app_state.h) | [UT-APP-02](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp) | [InverterApp::tick](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs) | [UT-APP-02](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs) | ✅ |
| REQ-CMD-01-02 | **SPEC-CMD-005** 停止指令を受けたら目標周波数を 0 Hz とし、RUN のまま減速する | [app_stop](../../embedded-inverter-blueprint-c/layers/01_app/include/app_state.h)<br>[vf_set_target](../../embedded-inverter-blueprint-c/layers/02_middleware/include/control_vf.h) | [UT-APP-06](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp) | [InverterApp::stop](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs)<br>[ControlVf::set_target](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs) | [UT-APP-06](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs) | ✅ |
| REQ-CMD-01-02 | **SPEC-CMD-006** 停止指令後に出力周波数が 0 Hz 以下になった制御周期で STOP に遷移し、ゲートを遮断して出力電圧を 0 V とする | [app_shutdown_output](../../embedded-inverter-blueprint-c/layers/01_app/src/app_state.c)<br>[app_handle_run](../../embedded-inverter-blueprint-c/layers/01_app/src/app_state.c) | [UT-APP-06](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp)<br>[UT-APP-07](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp) | [InverterApp::handle_run](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs)<br>[InverterApp::shutdown_output](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs) | [UT-APP-06](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs)<br>[UT-APP-07](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs) | ✅ |
| REQ-CMD-02 | **SPEC-CMD-007** 状態・出力周波数 [Hz]・出力電圧指令 [V]・直近の計測電流 [A] を取得できる | [app_get_state](../../embedded-inverter-blueprint-c/layers/01_app/include/app_state.h)<br>[app_get_freq_hz](../../embedded-inverter-blueprint-c/layers/01_app/include/app_state.h)<br>[app_get_voltage_v](../../embedded-inverter-blueprint-c/layers/01_app/include/app_state.h)<br>[app_get_current_a](../../embedded-inverter-blueprint-c/layers/01_app/include/app_state.h)<br>[vf_get_freq_hz](../../embedded-inverter-blueprint-c/layers/02_middleware/include/control_vf.h) | [UT-APP-03](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp)<br>[UT-APP-05](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp) | [InverterApp::state](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs)<br>[InverterApp::freq_hz](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs)<br>[InverterApp::voltage_v](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs)<br>[InverterApp::current_a](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs)<br>[ControlVf::freq_hz](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs) | [UT-APP-03](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs)<br>[UT-APP-05](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs) | ✅ |
| REQ-CMD-02 | **SPEC-CMD-008** 状態名は STOP・RUN・FAULT の文字列で表す | [app_state_name](../../embedded-inverter-blueprint-c/layers/01_app/include/app_state.h) | [UT-APP-14](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp) | [InverterState::as_str](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs) | [UT-APP-15](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs) | ✅ |
| REQ-CMD-02 | **SPEC-CMD-009** 範囲外の状態値に対しては状態名として UNKNOWN を返す | [app_state_name](../../embedded-inverter-blueprint-c/layers/01_app/include/app_state.h) | [UT-APP-14](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp) | 対象外 | 対象外 | ✅ |

### VF — V/f 制御

| 要求 | 仕様 | C 言語版 実装 | C 言語版 検証 | Rust 版 実装 | Rust 版 検証 | 判定 |
|---|---|---|---|---|---|---|
| REQ-VF-01 | **SPEC-VF-001** 出力電圧を v_per_hz × 出力周波数 とする | [vf_calc_voltage](../../embedded-inverter-blueprint-c/layers/02_middleware/include/control_vf.h) | [UT-MW-09](../../embedded-inverter-blueprint-c/tests/test_middleware_vf.cpp) | [calc_voltage](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs) | [UT-MW-09](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs) | ✅ |
| REQ-VF-01 | **SPEC-VF-002** 出力電圧の上限を max_voltage_v とする（上限を超える周波数では max_voltage_v に固定する） | [vf_calc_voltage](../../embedded-inverter-blueprint-c/layers/02_middleware/include/control_vf.h) | [UT-APP-04](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp)<br>[UT-MW-10](../../embedded-inverter-blueprint-c/tests/test_middleware_vf.cpp) | [calc_voltage](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs) | [UT-APP-04](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs)<br>[UT-MW-10](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs) | ✅ |
| REQ-VF-01 | **SPEC-VF-003** 出力電圧の下限を 0 V とする（負の周波数が与えられても負の電圧を指令しない） | [vf_calc_voltage](../../embedded-inverter-blueprint-c/layers/02_middleware/include/control_vf.h) | [UT-MW-11](../../embedded-inverter-blueprint-c/tests/test_middleware_vf.cpp) | [calc_voltage](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs) | [UT-MW-11](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs) | ✅ |
| REQ-VF-01 | **SPEC-VF-004** RUN 中は、算出した出力電圧と出力周波数を制御周期ごとに PWM へ指令する | [app_handle_run](../../embedded-inverter-blueprint-c/layers/01_app/src/app_state.c) | [UT-APP-03](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp)<br>[UT-APP-04](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp) | [InverterApp::handle_run](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs) | [UT-APP-03](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs)<br>[UT-APP-04](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs) | ✅ |
| REQ-VF-02 | **SPEC-VF-005** 出力周波数が目標より低いときは、制御周期ごとに accel_rate_hz_s × 制御周期 だけ増やす | [vf_ramp_step](../../embedded-inverter-blueprint-c/layers/02_middleware/include/control_vf.h) | [UT-APP-04](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp)<br>[UT-MW-02](../../embedded-inverter-blueprint-c/tests/test_middleware_vf.cpp)<br>[UT-MW-04](../../embedded-inverter-blueprint-c/tests/test_middleware_vf.cpp) | [ControlVf::ramp_step](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs) | [UT-APP-04](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs)<br>[UT-MW-03](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs)<br>[UT-MW-05](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs) | ✅ |
| REQ-VF-02 | **SPEC-VF-006** 出力周波数が目標より高いときは、制御周期ごとに accel_rate_hz_s × 制御周期 だけ減らす | [vf_ramp_step](../../embedded-inverter-blueprint-c/layers/02_middleware/include/control_vf.h) | [UT-MW-05](../../embedded-inverter-blueprint-c/tests/test_middleware_vf.cpp) | [ControlVf::ramp_step](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs) | [UT-MW-06](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs) | ✅ |
| REQ-VF-02 | **SPEC-VF-007** 加減速の結果が目標を行き過ぎる場合は、出力周波数を目標周波数に一致させる | [vf_ramp_step](../../embedded-inverter-blueprint-c/layers/02_middleware/include/control_vf.h) | [UT-MW-03](../../embedded-inverter-blueprint-c/tests/test_middleware_vf.cpp)<br>[UT-MW-04](../../embedded-inverter-blueprint-c/tests/test_middleware_vf.cpp)<br>[UT-MW-06](../../embedded-inverter-blueprint-c/tests/test_middleware_vf.cpp) | [ControlVf::ramp_step](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs) | [UT-MW-04](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs)<br>[UT-MW-05](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs)<br>[UT-MW-07](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs) | ✅ |
| REQ-VF-02 | **SPEC-VF-008** 出力周波数が目標と一致しているときは出力周波数を変えない | [vf_ramp_step](../../embedded-inverter-blueprint-c/layers/02_middleware/include/control_vf.h) | [UT-MW-07](../../embedded-inverter-blueprint-c/tests/test_middleware_vf.cpp) | [ControlVf::ramp_step](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs) | [UT-MW-08](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs) | ✅ |

### PROT — 保護

| 要求 | 仕様 | C 言語版 実装 | C 言語版 検証 | Rust 版 実装 | Rust 版 検証 | 判定 |
|---|---|---|---|---|---|---|
| REQ-PROT-01 | **SPEC-PROT-001** 出力電流を制御周期ごとに（状態によらず）計測する | [app_tick](../../embedded-inverter-blueprint-c/layers/01_app/include/app_state.h) | [UT-APP-05](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp) | [InverterApp::tick](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs) | [UT-APP-05](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs) | ✅ |
| REQ-PROT-01 | **SPEC-PROT-002** 計測電流の絶対値が oc_threshold_a を超えたら過電流と判定する（しきい値ちょうどは正常とする） | [vf_is_overcurrent](../../embedded-inverter-blueprint-c/layers/02_middleware/include/control_vf.h) | [UT-APP-09](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp)<br>[UT-MW-12](../../embedded-inverter-blueprint-c/tests/test_middleware_vf.cpp)<br>[UT-MW-13](../../embedded-inverter-blueprint-c/tests/test_middleware_vf.cpp)<br>[UT-MW-14](../../embedded-inverter-blueprint-c/tests/test_middleware_vf.cpp) | [is_overcurrent](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs) | [UT-APP-09](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs)<br>[UT-APP-11](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs)<br>[UT-MW-12](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs)<br>[UT-MW-13](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs)<br>[UT-MW-14](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs) | ✅ |
| REQ-PROT-01 | **SPEC-PROT-003** STOP・RUN のどちらでも、過電流を検出した制御周期のうちに FAULT へ遷移し、ゲートを遮断する | [app_tick](../../embedded-inverter-blueprint-c/layers/01_app/include/app_state.h)<br>[app_shutdown_output](../../embedded-inverter-blueprint-c/layers/01_app/src/app_state.c) | [UT-APP-08](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp)<br>[UT-APP-09](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp)<br>[UT-APP-10](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp) | [InverterApp::tick](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs)<br>[InverterApp::shutdown_output](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs) | [UT-APP-08](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs)<br>[UT-APP-09](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs)<br>[UT-APP-10](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs) | ✅ |
| REQ-PROT-01 | **SPEC-PROT-004** 過電流の判定を状態ごとの処理より先に行い、過電流を検出した制御周期には PWM 出力を指令しない | [app_tick](../../embedded-inverter-blueprint-c/layers/01_app/include/app_state.h) | [UT-APP-08](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp) | [InverterApp::tick](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs) | [UT-APP-08](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs) | ✅ |
| REQ-PROT-01 | **SPEC-PROT-005** FAULT への遷移時に運転指令を解除し、出力周波数・目標周波数を 0 Hz、出力電圧を 0 V に戻す | [app_tick](../../embedded-inverter-blueprint-c/layers/01_app/include/app_state.h)<br>[vf_reset](../../embedded-inverter-blueprint-c/layers/02_middleware/include/control_vf.h) | [UT-APP-08](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp)<br>[UT-MW-08](../../embedded-inverter-blueprint-c/tests/test_middleware_vf.cpp) | [InverterApp::tick](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs)<br>[ControlVf::reset](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs) | [UT-APP-08](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs)<br>[UT-MW-02](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs) | ✅ |
| REQ-PROT-02-01 | **SPEC-PROT-006** FAULT 中は運転指令を受け付けない | [app_start](../../embedded-inverter-blueprint-c/layers/01_app/include/app_state.h) | [UT-APP-11](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp) | [InverterApp::start](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs) | [UT-APP-12](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs) | ✅ |
| REQ-PROT-02-01 | **SPEC-PROT-007** FAULT 中はゲート遮断を維持し、過電流の判定とゲート遮断の指令を繰り返さない | [app_tick](../../embedded-inverter-blueprint-c/layers/01_app/include/app_state.h) | [UT-APP-11](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp) | [InverterApp::tick](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs) | [UT-APP-12](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs) | ✅ |
| REQ-PROT-02-02 | **SPEC-PROT-008** 異常リセット指令で FAULT から STOP に戻る。FAULT 以外で異常リセット指令を受けても何もしない | [app_reset_fault](../../embedded-inverter-blueprint-c/layers/01_app/include/app_state.h) | [UT-APP-12](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp)<br>[UT-APP-13](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp) | [InverterApp::reset_fault](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs) | [UT-APP-13](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs)<br>[UT-APP-14](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs) | ✅ |

### ARCH — ソフトウェア構造

| 要求 | 仕様 | C 言語版 実装 | C 言語版 検証 | Rust 版 実装 | Rust 版 検証 | 判定 |
|---|---|---|---|---|---|---|
| REQ-ARCH-01 | **SPEC-ARCH-001** ハードウェアへのアクセスは HAL インタフェース（PWM 電圧指令・電流計測・ゲート遮断）経由に限る | [HalInverter](../../embedded-inverter-blueprint-c/layers/03_hal/include/hal_inverter.h)<br>[sim_motor_as_hal](../../embedded-inverter-blueprint-c/layers/04_driver/sim/include/sim_motor.h) | テスト | [HalInverter](../../embedded-inverter-blueprint-rs/crates/03_hal/src/lib.rs)<br>[impl HalInverter for SimMotor](../../embedded-inverter-blueprint-rs/crates/04_driver_sim/src/lib.rs) | テスト | ✅ |
| REQ-ARCH-02 | **SPEC-ARCH-002** 層の依存方向を app → middleware、app → hal、driver → hal に限り、違反はビルドエラーにする | [CMakeLists.txt](../../embedded-inverter-blueprint-c/CMakeLists.txt) | レビュー・確認 | [Cargo.toml](../../embedded-inverter-blueprint-rs/Cargo.toml) | レビュー・確認 | ✅ |
| REQ-ARCH-02 | **SPEC-ARCH-003** 上位 3 層（app・middleware・hal）は OS・標準ライブラリに依存しない（C は <stdbool.h> のみ、Rust は no_std） | — | [check_layer_includes.cmake](../../embedded-inverter-blueprint-c/cmake/check_layer_includes.cmake) | [01_app (crate)](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs)<br>[02_middleware (crate)](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs)<br>[03_hal (crate)](../../embedded-inverter-blueprint-rs/crates/03_hal/src/lib.rs) | [just nostd](../../embedded-inverter-blueprint-rs/justfile) | ✅ |

### SIM — PC シミュレーション

| 要求 | 仕様 | C 言語版 実装 | C 言語版 検証 | Rust 版 実装 | Rust 版 検証 | 判定 |
|---|---|---|---|---|---|---|
| REQ-SIM-01 | **SPEC-SIM-001** 模擬モータを RL 一次遅れ回路とし、i ← i + dt × (V − R·i) / L で積分する。ゲート遮断中は V = 0 とする | [sim_motor_step](../../embedded-inverter-blueprint-c/layers/04_driver/sim/include/sim_motor.h)<br>[sim_gate_shutdown](../../embedded-inverter-blueprint-c/layers/04_driver/sim/src/sim_motor.c) | テスト | [SimMotor::step](../../embedded-inverter-blueprint-rs/crates/04_driver_sim/src/lib.rs)<br>[SimMotor::gate_shutdown](../../embedded-inverter-blueprint-rs/crates/04_driver_sim/src/lib.rs) | [UT-DRV-01](../../embedded-inverter-blueprint-rs/crates/04_driver_sim/src/lib.rs)<br>[UT-DRV-02](../../embedded-inverter-blueprint-rs/crates/04_driver_sim/src/lib.rs) | ✅ |
| REQ-SIM-01 | **SPEC-SIM-002** 標準シナリオは制御周期 0.01 s で 0〜2.5 s（251 周期）とし、0.1 s に 50 Hz の運転指令、1.5 s に負荷抵抗を 5 Ω に変更する | [main](../../embedded-inverter-blueprint-c/app_main/main.c)<br>[sim_motor_set_resistance](../../embedded-inverter-blueprint-c/layers/04_driver/sim/include/sim_motor.h) | テスト | [SimMotor::set_resistance](../../embedded-inverter-blueprint-rs/crates/04_driver_sim/src/lib.rs)<br>[main](../../embedded-inverter-blueprint-rs/crates/app_main/src/main.rs) | [UT-DRV-03](../../embedded-inverter-blueprint-rs/crates/04_driver_sim/src/lib.rs)<br>[just parity](../../embedded-inverter-blueprint-rs/justfile) | ✅ |
| REQ-SIM-02 | **SPEC-SIM-003** 結果を CSV（time_s,state,freq_hz,voltage_v,current_a）で標準出力に出す。時刻・周波数・電圧は小数 2 桁、電流は小数 3 桁とする | [main](../../embedded-inverter-blueprint-c/app_main/main.c) | テスト | [main](../../embedded-inverter-blueprint-rs/crates/app_main/src/main.rs) | [just parity](../../embedded-inverter-blueprint-rs/justfile) | ✅ |
| REQ-SIM-02 | **SPEC-SIM-004** C 版と Rust 版の CSV は、同じシナリオでバイト単位で一致する | — | テスト | — | [just parity](../../embedded-inverter-blueprint-rs/justfile) | ✅ |

## 3. XDDP トレーサビリティマトリクス（仕様 × モジュール）

縦軸に仕様、横軸にモジュール（コンポーネント）を並べ、関係する箇所に印を付ける。
仕様を変更するときは、行を横に見て影響するモジュールを洗い出す。
モジュールを変更するときは、列を縦に見て確認すべき仕様を洗い出す。

凡例: ● 実装 / ○ 検証（テスト）。数字は関数・テストの数。

### C 言語版

| 仕様 | 01_app | 02_middleware | 03_hal | 04_driver | app_main | build | tests |
|---|---|---|---|---|---|---|---|
| SPEC-CMD-001 | ●1 | ●1 |  |  |  |  | ○2 |
| SPEC-CMD-002 | ●2 | ●1 |  |  |  |  | ○2 |
| SPEC-CMD-003 | ●2 |  |  |  |  |  | ○1 |
| SPEC-CMD-004 | ●1 |  |  |  |  |  | ○1 |
| SPEC-CMD-005 | ●1 | ●1 |  |  |  |  | ○1 |
| SPEC-CMD-006 | ●2 |  |  |  |  |  | ○2 |
| SPEC-CMD-007 | ●4 | ●1 |  |  |  |  | ○2 |
| SPEC-CMD-008 | ●1 |  |  |  |  |  | ○1 |
| SPEC-CMD-009 | ●1 |  |  |  |  |  | ○1 |
| SPEC-VF-001 |  | ●1 |  |  |  |  | ○1 |
| SPEC-VF-002 |  | ●1 |  |  |  |  | ○2 |
| SPEC-VF-003 |  | ●1 |  |  |  |  | ○1 |
| SPEC-VF-004 | ●1 |  |  |  |  |  | ○2 |
| SPEC-VF-005 |  | ●1 |  |  |  |  | ○3 |
| SPEC-VF-006 |  | ●1 |  |  |  |  | ○1 |
| SPEC-VF-007 |  | ●1 |  |  |  |  | ○3 |
| SPEC-VF-008 |  | ●1 |  |  |  |  | ○1 |
| SPEC-PROT-001 | ●1 |  |  |  |  |  | ○1 |
| SPEC-PROT-002 |  | ●1 |  |  |  |  | ○4 |
| SPEC-PROT-003 | ●2 |  |  |  |  |  | ○3 |
| SPEC-PROT-004 | ●1 |  |  |  |  |  | ○1 |
| SPEC-PROT-005 | ●1 | ●1 |  |  |  |  | ○2 |
| SPEC-PROT-006 | ●1 |  |  |  |  |  | ○1 |
| SPEC-PROT-007 | ●1 |  |  |  |  |  | ○1 |
| SPEC-PROT-008 | ●1 |  |  |  |  |  | ○2 |
| SPEC-ARCH-001 |  |  | ●1 | ●1 |  |  |  |
| SPEC-ARCH-002 |  |  |  |  |  | ●1 |  |
| SPEC-ARCH-003 |  |  |  |  |  | ○1 |  |
| SPEC-SIM-001 |  |  |  | ●2 |  |  |  |
| SPEC-SIM-002 |  |  |  | ●1 | ●1 |  |  |
| SPEC-SIM-003 |  |  |  |  | ●1 |  |  |
| SPEC-SIM-004 |  |  |  |  |  |  |  |

### Rust 版

| 仕様 | 01_app | 02_middleware | 03_hal | 04_driver_sim | app_main | build |
|---|---|---|---|---|---|---|
| SPEC-CMD-001 | ●1 ○1 | ●1 ○1 |  |  |  |  |
| SPEC-CMD-002 | ●2 ○2 | ●1 |  |  |  |  |
| SPEC-CMD-003 | ●2 ○1 |  |  |  |  |  |
| SPEC-CMD-004 | ●1 ○1 |  |  |  |  |  |
| SPEC-CMD-005 | ●1 ○1 | ●1 |  |  |  |  |
| SPEC-CMD-006 | ●2 ○2 |  |  |  |  |  |
| SPEC-CMD-007 | ●4 ○2 | ●1 |  |  |  |  |
| SPEC-CMD-008 | ●1 ○1 |  |  |  |  |  |
| SPEC-VF-001 |  | ●1 ○1 |  |  |  |  |
| SPEC-VF-002 | ○1 | ●1 ○1 |  |  |  |  |
| SPEC-VF-003 |  | ●1 ○1 |  |  |  |  |
| SPEC-VF-004 | ●1 ○2 |  |  |  |  |  |
| SPEC-VF-005 | ○1 | ●1 ○2 |  |  |  |  |
| SPEC-VF-006 |  | ●1 ○1 |  |  |  |  |
| SPEC-VF-007 |  | ●1 ○3 |  |  |  |  |
| SPEC-VF-008 |  | ●1 ○1 |  |  |  |  |
| SPEC-PROT-001 | ●1 ○1 |  |  |  |  |  |
| SPEC-PROT-002 | ○2 | ●1 ○3 |  |  |  |  |
| SPEC-PROT-003 | ●2 ○3 |  |  |  |  |  |
| SPEC-PROT-004 | ●1 ○1 |  |  |  |  |  |
| SPEC-PROT-005 | ●1 ○1 | ●1 ○1 |  |  |  |  |
| SPEC-PROT-006 | ●1 ○1 |  |  |  |  |  |
| SPEC-PROT-007 | ●1 ○1 |  |  |  |  |  |
| SPEC-PROT-008 | ●1 ○2 |  |  |  |  |  |
| SPEC-ARCH-001 |  |  | ●1 | ●1 |  |  |
| SPEC-ARCH-002 | ●1 |  |  |  |  | ●1 |
| SPEC-ARCH-003 | ●1 | ●1 | ●1 |  |  | ○1 |
| SPEC-SIM-001 |  |  |  | ●2 ○2 |  |  |
| SPEC-SIM-002 |  |  |  | ●1 ○1 | ●1 | ○1 |
| SPEC-SIM-003 |  |  |  |  | ●1 | ○1 |
| SPEC-SIM-004 |  |  |  |  |  | ○1 |

## 4. 逆引き（モジュール → 仕様）

関数・テストごとに、関係する仕様を示す。コードを変更するときの影響確認に使う。

### C 言語版

| モジュール | ファイル | 関数・テスト | 種別 | 仕様 |
|---|---|---|---|---|
| 01_app | [layers/01_app/include/app_state.h](../../embedded-inverter-blueprint-c/layers/01_app/include/app_state.h) | app_init | 実装 | SPEC-CMD-001 |
| 01_app | [layers/01_app/include/app_state.h](../../embedded-inverter-blueprint-c/layers/01_app/include/app_state.h) | app_start | 実装 | SPEC-CMD-002, SPEC-PROT-006 |
| 01_app | [layers/01_app/include/app_state.h](../../embedded-inverter-blueprint-c/layers/01_app/include/app_state.h) | app_stop | 実装 | SPEC-CMD-005 |
| 01_app | [layers/01_app/include/app_state.h](../../embedded-inverter-blueprint-c/layers/01_app/include/app_state.h) | app_reset_fault | 実装 | SPEC-PROT-008 |
| 01_app | [layers/01_app/include/app_state.h](../../embedded-inverter-blueprint-c/layers/01_app/include/app_state.h) | app_tick | 実装 | SPEC-CMD-002, SPEC-CMD-003, SPEC-CMD-004, SPEC-PROT-001, SPEC-PROT-003, SPEC-PROT-004, SPEC-PROT-005, SPEC-PROT-007 |
| 01_app | [layers/01_app/include/app_state.h](../../embedded-inverter-blueprint-c/layers/01_app/include/app_state.h) | app_get_state | 実装 | SPEC-CMD-007 |
| 01_app | [layers/01_app/include/app_state.h](../../embedded-inverter-blueprint-c/layers/01_app/include/app_state.h) | app_get_freq_hz | 実装 | SPEC-CMD-007 |
| 01_app | [layers/01_app/include/app_state.h](../../embedded-inverter-blueprint-c/layers/01_app/include/app_state.h) | app_get_voltage_v | 実装 | SPEC-CMD-007 |
| 01_app | [layers/01_app/include/app_state.h](../../embedded-inverter-blueprint-c/layers/01_app/include/app_state.h) | app_get_current_a | 実装 | SPEC-CMD-007 |
| 01_app | [layers/01_app/include/app_state.h](../../embedded-inverter-blueprint-c/layers/01_app/include/app_state.h) | app_state_name | 実装 | SPEC-CMD-008, SPEC-CMD-009 |
| 01_app | [layers/01_app/src/app_state.c](../../embedded-inverter-blueprint-c/layers/01_app/src/app_state.c) | app_shutdown_output | 実装 | SPEC-CMD-006, SPEC-PROT-003 |
| 01_app | [layers/01_app/src/app_state.c](../../embedded-inverter-blueprint-c/layers/01_app/src/app_state.c) | app_handle_run | 実装 | SPEC-CMD-003, SPEC-CMD-006, SPEC-VF-004 |
| 02_middleware | [layers/02_middleware/include/control_vf.h](../../embedded-inverter-blueprint-c/layers/02_middleware/include/control_vf.h) | vf_init | 実装 | SPEC-CMD-001 |
| 02_middleware | [layers/02_middleware/include/control_vf.h](../../embedded-inverter-blueprint-c/layers/02_middleware/include/control_vf.h) | vf_reset | 実装 | SPEC-PROT-005 |
| 02_middleware | [layers/02_middleware/include/control_vf.h](../../embedded-inverter-blueprint-c/layers/02_middleware/include/control_vf.h) | vf_set_target | 実装 | SPEC-CMD-002, SPEC-CMD-005 |
| 02_middleware | [layers/02_middleware/include/control_vf.h](../../embedded-inverter-blueprint-c/layers/02_middleware/include/control_vf.h) | vf_ramp_step | 実装 | SPEC-VF-005, SPEC-VF-006, SPEC-VF-007, SPEC-VF-008 |
| 02_middleware | [layers/02_middleware/include/control_vf.h](../../embedded-inverter-blueprint-c/layers/02_middleware/include/control_vf.h) | vf_calc_voltage | 実装 | SPEC-VF-001, SPEC-VF-002, SPEC-VF-003 |
| 02_middleware | [layers/02_middleware/include/control_vf.h](../../embedded-inverter-blueprint-c/layers/02_middleware/include/control_vf.h) | vf_is_overcurrent | 実装 | SPEC-PROT-002 |
| 02_middleware | [layers/02_middleware/include/control_vf.h](../../embedded-inverter-blueprint-c/layers/02_middleware/include/control_vf.h) | vf_get_freq_hz | 実装 | SPEC-CMD-007 |
| 03_hal | [layers/03_hal/include/hal_inverter.h](../../embedded-inverter-blueprint-c/layers/03_hal/include/hal_inverter.h) | HalInverter | 実装 | SPEC-ARCH-001 |
| 04_driver | [layers/04_driver/sim/include/sim_motor.h](../../embedded-inverter-blueprint-c/layers/04_driver/sim/include/sim_motor.h) | sim_motor_set_resistance | 実装 | SPEC-SIM-002 |
| 04_driver | [layers/04_driver/sim/include/sim_motor.h](../../embedded-inverter-blueprint-c/layers/04_driver/sim/include/sim_motor.h) | sim_motor_step | 実装 | SPEC-SIM-001 |
| 04_driver | [layers/04_driver/sim/include/sim_motor.h](../../embedded-inverter-blueprint-c/layers/04_driver/sim/include/sim_motor.h) | sim_motor_as_hal | 実装 | SPEC-ARCH-001 |
| 04_driver | [layers/04_driver/sim/src/sim_motor.c](../../embedded-inverter-blueprint-c/layers/04_driver/sim/src/sim_motor.c) | sim_gate_shutdown | 実装 | SPEC-SIM-001 |
| app_main | [app_main/main.c](../../embedded-inverter-blueprint-c/app_main/main.c) | main | 実装 | SPEC-SIM-002, SPEC-SIM-003 |
| build | [CMakeLists.txt](../../embedded-inverter-blueprint-c/CMakeLists.txt) | CMakeLists.txt | 実装 | SPEC-ARCH-002 |
| build | [cmake/check_layer_includes.cmake](../../embedded-inverter-blueprint-c/cmake/check_layer_includes.cmake) | check_layer_includes.cmake | 検証 | SPEC-ARCH-003 |
| tests | [tests/test_app_state.cpp](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp) | UT-APP-01 | 検証 | SPEC-CMD-001 |
| tests | [tests/test_app_state.cpp](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp) | UT-APP-02 | 検証 | SPEC-CMD-004 |
| tests | [tests/test_app_state.cpp](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp) | UT-APP-03 | 検証 | SPEC-CMD-002, SPEC-CMD-003, SPEC-CMD-007, SPEC-VF-004 |
| tests | [tests/test_app_state.cpp](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp) | UT-APP-04 | 検証 | SPEC-VF-002, SPEC-VF-004, SPEC-VF-005 |
| tests | [tests/test_app_state.cpp](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp) | UT-APP-05 | 検証 | SPEC-PROT-001, SPEC-CMD-007 |
| tests | [tests/test_app_state.cpp](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp) | UT-APP-06 | 検証 | SPEC-CMD-005, SPEC-CMD-006 |
| tests | [tests/test_app_state.cpp](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp) | UT-APP-07 | 検証 | SPEC-CMD-002, SPEC-CMD-006 |
| tests | [tests/test_app_state.cpp](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp) | UT-APP-08 | 検証 | SPEC-PROT-003, SPEC-PROT-004, SPEC-PROT-005 |
| tests | [tests/test_app_state.cpp](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp) | UT-APP-09 | 検証 | SPEC-PROT-002, SPEC-PROT-003 |
| tests | [tests/test_app_state.cpp](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp) | UT-APP-10 | 検証 | SPEC-PROT-003 |
| tests | [tests/test_app_state.cpp](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp) | UT-APP-11 | 検証 | SPEC-PROT-006, SPEC-PROT-007 |
| tests | [tests/test_app_state.cpp](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp) | UT-APP-12 | 検証 | SPEC-PROT-008 |
| tests | [tests/test_app_state.cpp](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp) | UT-APP-13 | 検証 | SPEC-PROT-008 |
| tests | [tests/test_app_state.cpp](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp) | UT-APP-14 | 検証 | SPEC-CMD-008, SPEC-CMD-009 |
| tests | [tests/test_middleware_vf.cpp](../../embedded-inverter-blueprint-c/tests/test_middleware_vf.cpp) | UT-MW-01 | 検証 | SPEC-CMD-001 |
| tests | [tests/test_middleware_vf.cpp](../../embedded-inverter-blueprint-c/tests/test_middleware_vf.cpp) | UT-MW-02 | 検証 | SPEC-VF-005 |
| tests | [tests/test_middleware_vf.cpp](../../embedded-inverter-blueprint-c/tests/test_middleware_vf.cpp) | UT-MW-03 | 検証 | SPEC-VF-007 |
| tests | [tests/test_middleware_vf.cpp](../../embedded-inverter-blueprint-c/tests/test_middleware_vf.cpp) | UT-MW-04 | 検証 | SPEC-VF-005, SPEC-VF-007 |
| tests | [tests/test_middleware_vf.cpp](../../embedded-inverter-blueprint-c/tests/test_middleware_vf.cpp) | UT-MW-05 | 検証 | SPEC-VF-006 |
| tests | [tests/test_middleware_vf.cpp](../../embedded-inverter-blueprint-c/tests/test_middleware_vf.cpp) | UT-MW-06 | 検証 | SPEC-VF-007 |
| tests | [tests/test_middleware_vf.cpp](../../embedded-inverter-blueprint-c/tests/test_middleware_vf.cpp) | UT-MW-07 | 検証 | SPEC-VF-008 |
| tests | [tests/test_middleware_vf.cpp](../../embedded-inverter-blueprint-c/tests/test_middleware_vf.cpp) | UT-MW-08 | 検証 | SPEC-PROT-005 |
| tests | [tests/test_middleware_vf.cpp](../../embedded-inverter-blueprint-c/tests/test_middleware_vf.cpp) | UT-MW-09 | 検証 | SPEC-VF-001 |
| tests | [tests/test_middleware_vf.cpp](../../embedded-inverter-blueprint-c/tests/test_middleware_vf.cpp) | UT-MW-10 | 検証 | SPEC-VF-002 |
| tests | [tests/test_middleware_vf.cpp](../../embedded-inverter-blueprint-c/tests/test_middleware_vf.cpp) | UT-MW-11 | 検証 | SPEC-VF-003 |
| tests | [tests/test_middleware_vf.cpp](../../embedded-inverter-blueprint-c/tests/test_middleware_vf.cpp) | UT-MW-12 | 検証 | SPEC-PROT-002 |
| tests | [tests/test_middleware_vf.cpp](../../embedded-inverter-blueprint-c/tests/test_middleware_vf.cpp) | UT-MW-13 | 検証 | SPEC-PROT-002 |
| tests | [tests/test_middleware_vf.cpp](../../embedded-inverter-blueprint-c/tests/test_middleware_vf.cpp) | UT-MW-14 | 検証 | SPEC-PROT-002 |

### Rust 版

| モジュール | ファイル | 関数・テスト | 種別 | 仕様 |
|---|---|---|---|---|
| 01_app | [crates/01_app/Cargo.toml](../../embedded-inverter-blueprint-rs/crates/01_app/Cargo.toml) | Cargo.toml | 実装 | SPEC-ARCH-002 |
| 01_app | [crates/01_app/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs) | 01_app (crate) | 実装 | SPEC-ARCH-003 |
| 01_app | [crates/01_app/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs) | InverterState::as_str | 実装 | SPEC-CMD-008 |
| 01_app | [crates/01_app/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs) | InverterApp::new | 実装 | SPEC-CMD-001 |
| 01_app | [crates/01_app/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs) | InverterApp::start | 実装 | SPEC-CMD-002, SPEC-PROT-006 |
| 01_app | [crates/01_app/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs) | InverterApp::stop | 実装 | SPEC-CMD-005 |
| 01_app | [crates/01_app/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs) | InverterApp::reset_fault | 実装 | SPEC-PROT-008 |
| 01_app | [crates/01_app/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs) | InverterApp::tick | 実装 | SPEC-CMD-002, SPEC-CMD-003, SPEC-CMD-004, SPEC-PROT-001, SPEC-PROT-003, SPEC-PROT-004, SPEC-PROT-005, SPEC-PROT-007 |
| 01_app | [crates/01_app/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs) | InverterApp::handle_run | 実装 | SPEC-CMD-003, SPEC-CMD-006, SPEC-VF-004 |
| 01_app | [crates/01_app/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs) | InverterApp::shutdown_output | 実装 | SPEC-CMD-006, SPEC-PROT-003 |
| 01_app | [crates/01_app/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs) | InverterApp::state | 実装 | SPEC-CMD-007 |
| 01_app | [crates/01_app/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs) | InverterApp::freq_hz | 実装 | SPEC-CMD-007 |
| 01_app | [crates/01_app/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs) | InverterApp::voltage_v | 実装 | SPEC-CMD-007 |
| 01_app | [crates/01_app/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs) | InverterApp::current_a | 実装 | SPEC-CMD-007 |
| 01_app | [crates/01_app/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs) | UT-APP-01 | 検証 | SPEC-CMD-001 |
| 01_app | [crates/01_app/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs) | UT-APP-02 | 検証 | SPEC-CMD-004 |
| 01_app | [crates/01_app/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs) | UT-APP-03 | 検証 | SPEC-CMD-002, SPEC-CMD-003, SPEC-CMD-007, SPEC-VF-004 |
| 01_app | [crates/01_app/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs) | UT-APP-04 | 検証 | SPEC-VF-002, SPEC-VF-004, SPEC-VF-005 |
| 01_app | [crates/01_app/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs) | UT-APP-05 | 検証 | SPEC-PROT-001, SPEC-CMD-007 |
| 01_app | [crates/01_app/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs) | UT-APP-06 | 検証 | SPEC-CMD-005, SPEC-CMD-006 |
| 01_app | [crates/01_app/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs) | UT-APP-07 | 検証 | SPEC-CMD-002, SPEC-CMD-006 |
| 01_app | [crates/01_app/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs) | UT-APP-08 | 検証 | SPEC-PROT-003, SPEC-PROT-004, SPEC-PROT-005 |
| 01_app | [crates/01_app/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs) | UT-APP-09 | 検証 | SPEC-PROT-002, SPEC-PROT-003 |
| 01_app | [crates/01_app/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs) | UT-APP-10 | 検証 | SPEC-PROT-003 |
| 01_app | [crates/01_app/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs) | UT-APP-11 | 検証 | SPEC-PROT-002 |
| 01_app | [crates/01_app/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs) | UT-APP-12 | 検証 | SPEC-PROT-006, SPEC-PROT-007 |
| 01_app | [crates/01_app/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs) | UT-APP-13 | 検証 | SPEC-PROT-008 |
| 01_app | [crates/01_app/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs) | UT-APP-14 | 検証 | SPEC-PROT-008 |
| 01_app | [crates/01_app/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs) | UT-APP-15 | 検証 | SPEC-CMD-008 |
| 02_middleware | [crates/02_middleware/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs) | 02_middleware (crate) | 実装 | SPEC-ARCH-003 |
| 02_middleware | [crates/02_middleware/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs) | ControlVf::new | 実装 | SPEC-CMD-001 |
| 02_middleware | [crates/02_middleware/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs) | ControlVf::reset | 実装 | SPEC-PROT-005 |
| 02_middleware | [crates/02_middleware/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs) | ControlVf::set_target | 実装 | SPEC-CMD-002, SPEC-CMD-005 |
| 02_middleware | [crates/02_middleware/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs) | ControlVf::freq_hz | 実装 | SPEC-CMD-007 |
| 02_middleware | [crates/02_middleware/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs) | ControlVf::ramp_step | 実装 | SPEC-VF-005, SPEC-VF-006, SPEC-VF-007, SPEC-VF-008 |
| 02_middleware | [crates/02_middleware/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs) | calc_voltage | 実装 | SPEC-VF-001, SPEC-VF-002, SPEC-VF-003 |
| 02_middleware | [crates/02_middleware/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs) | is_overcurrent | 実装 | SPEC-PROT-002 |
| 02_middleware | [crates/02_middleware/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs) | UT-MW-01 | 検証 | SPEC-CMD-001 |
| 02_middleware | [crates/02_middleware/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs) | UT-MW-02 | 検証 | SPEC-PROT-005 |
| 02_middleware | [crates/02_middleware/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs) | UT-MW-03 | 検証 | SPEC-VF-005 |
| 02_middleware | [crates/02_middleware/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs) | UT-MW-04 | 検証 | SPEC-VF-007 |
| 02_middleware | [crates/02_middleware/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs) | UT-MW-05 | 検証 | SPEC-VF-005, SPEC-VF-007 |
| 02_middleware | [crates/02_middleware/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs) | UT-MW-06 | 検証 | SPEC-VF-006 |
| 02_middleware | [crates/02_middleware/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs) | UT-MW-07 | 検証 | SPEC-VF-007 |
| 02_middleware | [crates/02_middleware/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs) | UT-MW-08 | 検証 | SPEC-VF-008 |
| 02_middleware | [crates/02_middleware/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs) | UT-MW-09 | 検証 | SPEC-VF-001 |
| 02_middleware | [crates/02_middleware/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs) | UT-MW-10 | 検証 | SPEC-VF-002 |
| 02_middleware | [crates/02_middleware/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs) | UT-MW-11 | 検証 | SPEC-VF-003 |
| 02_middleware | [crates/02_middleware/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs) | UT-MW-12 | 検証 | SPEC-PROT-002 |
| 02_middleware | [crates/02_middleware/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs) | UT-MW-13 | 検証 | SPEC-PROT-002 |
| 02_middleware | [crates/02_middleware/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs) | UT-MW-14 | 検証 | SPEC-PROT-002 |
| 03_hal | [crates/03_hal/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/03_hal/src/lib.rs) | 03_hal (crate) | 実装 | SPEC-ARCH-003 |
| 03_hal | [crates/03_hal/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/03_hal/src/lib.rs) | HalInverter | 実装 | SPEC-ARCH-001 |
| 04_driver_sim | [crates/04_driver_sim/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/04_driver_sim/src/lib.rs) | SimMotor::set_resistance | 実装 | SPEC-SIM-002 |
| 04_driver_sim | [crates/04_driver_sim/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/04_driver_sim/src/lib.rs) | SimMotor::step | 実装 | SPEC-SIM-001 |
| 04_driver_sim | [crates/04_driver_sim/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/04_driver_sim/src/lib.rs) | impl HalInverter for SimMotor | 実装 | SPEC-ARCH-001 |
| 04_driver_sim | [crates/04_driver_sim/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/04_driver_sim/src/lib.rs) | SimMotor::gate_shutdown | 実装 | SPEC-SIM-001 |
| 04_driver_sim | [crates/04_driver_sim/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/04_driver_sim/src/lib.rs) | UT-DRV-01 | 検証 | SPEC-SIM-001 |
| 04_driver_sim | [crates/04_driver_sim/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/04_driver_sim/src/lib.rs) | UT-DRV-02 | 検証 | SPEC-SIM-001 |
| 04_driver_sim | [crates/04_driver_sim/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/04_driver_sim/src/lib.rs) | UT-DRV-03 | 検証 | SPEC-SIM-002 |
| app_main | [crates/app_main/src/main.rs](../../embedded-inverter-blueprint-rs/crates/app_main/src/main.rs) | main | 実装 | SPEC-SIM-002, SPEC-SIM-003 |
| build | [Cargo.toml](../../embedded-inverter-blueprint-rs/Cargo.toml) | Cargo.toml | 実装 | SPEC-ARCH-002 |
| build | [justfile](../../embedded-inverter-blueprint-rs/justfile) | just nostd | 検証 | SPEC-ARCH-003 |
| build | [justfile](../../embedded-inverter-blueprint-rs/justfile) | just parity | 検証 | SPEC-SIM-002, SPEC-SIM-003, SPEC-SIM-004 |
