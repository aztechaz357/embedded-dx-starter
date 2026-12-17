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
| C 言語版 | 88 | 79 / 79 | 88 / 88 | ✅ 0 |
| Rust 版 | 90 | 81 / 81 | 90 / 90 | ✅ 0 |
| 波形表示ツール（Python） | 14 | 12 / 12 | 14 / 14 | ✅ 0 |

計画中（未実装）の仕様: 0 件。

## 2. 縦のトレース（要求 → 仕様 → 実装 → 検証）

仕様ごとに、実装している関数と検証しているテストを示す。リンク先はソースファイル。
❌ はトレースがないこと（CI で失敗する）、— は制約のため実装トレースが不要なことを示す。

### CMD — 運転指令と状態管理

| 要求 | 仕様 | C 言語版 実装 | C 言語版 検証 | Rust 版 実装 | Rust 版 検証 | 波形表示ツール（Python） 実装 | 波形表示ツール（Python） 検証 | 判定 |
|---|---|---|---|---|---|---|---|---|
| REQ-CMD-01-01 | **SPEC-CMD-001** 起動直後の状態は STOP とし、出力周波数・目標周波数を 0 Hz、出力電圧を 0 V とする | [app_init](../../embedded-inverter-blueprint-c/layers/01_app/include/app_state.h)<br>[vec_app_init](../../embedded-inverter-blueprint-c/layers/01_app/include/app_vec.h)<br>[vf_init](../../embedded-inverter-blueprint-c/layers/02_middleware/include/control_vf.h) | [UT-APP-01](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp)<br>[UT-AVEC-01](../../embedded-inverter-blueprint-c/tests/test_app_vec.cpp)<br>[UT-MW-01](../../embedded-inverter-blueprint-c/tests/test_middleware_vf.cpp)<br>[ST-01](../../embedded-inverter-blueprint-c/tests/test_sim_scenario.cpp) | [InverterApp::new](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs)<br>[VectorApp::new](../../embedded-inverter-blueprint-rs/crates/01_app/src/vector.rs)<br>[ControlVf::new](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs) | [UT-APP-01](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs)<br>[UT-AVEC-01](../../embedded-inverter-blueprint-rs/crates/01_app/src/vector.rs)<br>[UT-MW-01](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs)<br>[ST-01](../../embedded-inverter-blueprint-rs/crates/app_main/tests/scenario.rs) | 対象外 | 対象外 | ✅ |
| REQ-CMD-01-01 | **SPEC-CMD-002** STOP 中に運転指令（目標周波数）を受けたら、次の制御周期で RUN に遷移する | [app_start](../../embedded-inverter-blueprint-c/layers/01_app/include/app_state.h)<br>[app_tick](../../embedded-inverter-blueprint-c/layers/01_app/include/app_state.h)<br>[vec_app_start](../../embedded-inverter-blueprint-c/layers/01_app/include/app_vec.h)<br>[vec_app_tick](../../embedded-inverter-blueprint-c/layers/01_app/include/app_vec.h)<br>[vf_set_target](../../embedded-inverter-blueprint-c/layers/02_middleware/include/control_vf.h) | [UT-APP-03](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp)<br>[UT-APP-07](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp)<br>[UT-AVEC-02](../../embedded-inverter-blueprint-c/tests/test_app_vec.cpp)<br>[ST-02](../../embedded-inverter-blueprint-c/tests/test_sim_scenario.cpp) | [InverterApp::start](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs)<br>[InverterApp::tick](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs)<br>[VectorApp::start](../../embedded-inverter-blueprint-rs/crates/01_app/src/vector.rs)<br>[VectorApp::tick](../../embedded-inverter-blueprint-rs/crates/01_app/src/vector.rs)<br>[ControlVf::set_target](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs) | [UT-APP-03](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs)<br>[UT-APP-07](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs)<br>[UT-AVEC-02](../../embedded-inverter-blueprint-rs/crates/01_app/src/vector.rs)<br>[ST-02](../../embedded-inverter-blueprint-rs/crates/app_main/tests/scenario.rs) | 対象外 | 対象外 | ✅ |
| REQ-CMD-01-01 | **SPEC-CMD-003** STOP から RUN に遷移した制御周期のうちに、加減速ランプの計算と出力指令まで実行する | [app_tick](../../embedded-inverter-blueprint-c/layers/01_app/include/app_state.h)<br>[vec_app_tick](../../embedded-inverter-blueprint-c/layers/01_app/include/app_vec.h)<br>[app_handle_run](../../embedded-inverter-blueprint-c/layers/01_app/src/app_state.c)<br>[vec_app_handle_run](../../embedded-inverter-blueprint-c/layers/01_app/src/app_vec.c) | [UT-APP-03](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp)<br>[ST-02](../../embedded-inverter-blueprint-c/tests/test_sim_scenario.cpp) | [InverterApp::tick](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs)<br>[InverterApp::handle_run](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs)<br>[VectorApp::tick](../../embedded-inverter-blueprint-rs/crates/01_app/src/vector.rs)<br>[VectorApp::handle_run](../../embedded-inverter-blueprint-rs/crates/01_app/src/vector.rs) | [UT-APP-03](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs)<br>[ST-02](../../embedded-inverter-blueprint-rs/crates/app_main/tests/scenario.rs) | 対象外 | 対象外 | ✅ |
| REQ-CMD-01-01 | **SPEC-CMD-004** 運転指令がない間は STOP を維持し、PWM 出力を指令しない | [app_tick](../../embedded-inverter-blueprint-c/layers/01_app/include/app_state.h)<br>[vec_app_tick](../../embedded-inverter-blueprint-c/layers/01_app/include/app_vec.h) | [UT-APP-02](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp)<br>[UT-APP-16](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp) | [InverterApp::tick](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs)<br>[VectorApp::tick](../../embedded-inverter-blueprint-rs/crates/01_app/src/vector.rs) | [UT-APP-02](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs)<br>[UT-APP-17](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs) | 対象外 | 対象外 | ✅ |
| REQ-CMD-01-02 | **SPEC-CMD-005** 停止指令を受けたら目標周波数を 0 Hz とし、RUN のまま減速する | [app_stop](../../embedded-inverter-blueprint-c/layers/01_app/include/app_state.h)<br>[vec_app_stop](../../embedded-inverter-blueprint-c/layers/01_app/include/app_vec.h)<br>[vf_set_target](../../embedded-inverter-blueprint-c/layers/02_middleware/include/control_vf.h) | [UT-APP-06](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp)<br>[UT-AVEC-06](../../embedded-inverter-blueprint-c/tests/test_app_vec.cpp) | [InverterApp::stop](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs)<br>[VectorApp::stop](../../embedded-inverter-blueprint-rs/crates/01_app/src/vector.rs)<br>[ControlVf::set_target](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs) | [UT-APP-06](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs)<br>[UT-AVEC-06](../../embedded-inverter-blueprint-rs/crates/01_app/src/vector.rs) | 対象外 | 対象外 | ✅ |
| REQ-CMD-01-02 | **SPEC-CMD-006** 停止指令後に出力周波数が 0 Hz 以下になった制御周期で STOP に遷移し、ゲートを遮断して出力電圧を 0 V とする | [app_shutdown_output](../../embedded-inverter-blueprint-c/layers/01_app/src/app_state.c)<br>[app_handle_run](../../embedded-inverter-blueprint-c/layers/01_app/src/app_state.c)<br>[vec_app_shutdown_output](../../embedded-inverter-blueprint-c/layers/01_app/src/app_vec.c)<br>[vec_app_handle_run](../../embedded-inverter-blueprint-c/layers/01_app/src/app_vec.c) | [UT-APP-06](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp)<br>[UT-APP-07](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp)<br>[UT-AVEC-06](../../embedded-inverter-blueprint-c/tests/test_app_vec.cpp)<br>[ST-09](../../embedded-inverter-blueprint-c/tests/test_sim_vector.cpp) | [InverterApp::handle_run](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs)<br>[InverterApp::shutdown_output](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs)<br>[VectorApp::handle_run](../../embedded-inverter-blueprint-rs/crates/01_app/src/vector.rs)<br>[VectorApp::shutdown_output](../../embedded-inverter-blueprint-rs/crates/01_app/src/vector.rs) | [UT-APP-06](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs)<br>[UT-APP-07](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs)<br>[UT-AVEC-06](../../embedded-inverter-blueprint-rs/crates/01_app/src/vector.rs)<br>[ST-09](../../embedded-inverter-blueprint-rs/crates/app_main/tests/vector.rs) | 対象外 | 対象外 | ✅ |
| REQ-CMD-02 | **SPEC-CMD-007** 状態・出力周波数 [Hz]・出力電圧指令 [V]・直近の計測電流 [A] を取得できる | [app_get_state](../../embedded-inverter-blueprint-c/layers/01_app/include/app_state.h)<br>[app_get_freq_hz](../../embedded-inverter-blueprint-c/layers/01_app/include/app_state.h)<br>[app_get_voltage_v](../../embedded-inverter-blueprint-c/layers/01_app/include/app_state.h)<br>[app_get_current_a](../../embedded-inverter-blueprint-c/layers/01_app/include/app_state.h)<br>[vec_app_get_state](../../embedded-inverter-blueprint-c/layers/01_app/include/app_vec.h)<br>[vec_app_get_freq_hz](../../embedded-inverter-blueprint-c/layers/01_app/include/app_vec.h)<br>[vec_app_get_voltage_v](../../embedded-inverter-blueprint-c/layers/01_app/include/app_vec.h)<br>[vec_app_get_current_a](../../embedded-inverter-blueprint-c/layers/01_app/include/app_vec.h)<br>[vf_get_freq_hz](../../embedded-inverter-blueprint-c/layers/02_middleware/include/control_vf.h) | [UT-APP-03](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp)<br>[UT-APP-05](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp) | [InverterApp::state](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs)<br>[InverterApp::freq_hz](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs)<br>[InverterApp::voltage_v](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs)<br>[InverterApp::current_a](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs)<br>[VectorApp::state](../../embedded-inverter-blueprint-rs/crates/01_app/src/vector.rs)<br>[VectorApp::freq_hz](../../embedded-inverter-blueprint-rs/crates/01_app/src/vector.rs)<br>[VectorApp::voltage_v](../../embedded-inverter-blueprint-rs/crates/01_app/src/vector.rs)<br>[VectorApp::current_a](../../embedded-inverter-blueprint-rs/crates/01_app/src/vector.rs)<br>[ControlVf::freq_hz](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs) | [UT-APP-03](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs)<br>[UT-APP-05](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs) | 対象外 | 対象外 | ✅ |
| REQ-CMD-02 | **SPEC-CMD-008** 状態名は STOP・RUN・FAULT の文字列で表す | [app_state_name](../../embedded-inverter-blueprint-c/layers/01_app/include/app_state.h) | [UT-APP-14](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp) | [InverterState::as_str](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs) | [UT-APP-15](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs) | 対象外 | 対象外 | ✅ |
| REQ-CMD-02 | **SPEC-CMD-009** 範囲外の状態値に対しては状態名として UNKNOWN を返す | [app_state_name](../../embedded-inverter-blueprint-c/layers/01_app/include/app_state.h) | [UT-APP-14](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp) | 対象外 | 対象外 | 対象外 | 対象外 | ✅ |

### VF — V/f 制御

| 要求 | 仕様 | C 言語版 実装 | C 言語版 検証 | Rust 版 実装 | Rust 版 検証 | 波形表示ツール（Python） 実装 | 波形表示ツール（Python） 検証 | 判定 |
|---|---|---|---|---|---|---|---|---|
| REQ-VF-01 | **SPEC-VF-001** 出力電圧を v_per_hz × 出力周波数 とする | [vf_calc_voltage](../../embedded-inverter-blueprint-c/layers/02_middleware/include/control_vf.h) | [UT-MW-09](../../embedded-inverter-blueprint-c/tests/test_middleware_vf.cpp)<br>[ST-02](../../embedded-inverter-blueprint-c/tests/test_sim_scenario.cpp) | [calc_voltage](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs) | [UT-MW-09](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs)<br>[UT-PBT-05](../../embedded-inverter-blueprint-rs/crates/02_middleware/tests/properties.rs)<br>[ST-02](../../embedded-inverter-blueprint-rs/crates/app_main/tests/scenario.rs) | 対象外 | 対象外 | ✅ |
| REQ-VF-01 | **SPEC-VF-002** 出力電圧の上限を max_voltage_v とする（上限を超える周波数では max_voltage_v に固定する） | [vf_calc_voltage](../../embedded-inverter-blueprint-c/layers/02_middleware/include/control_vf.h) | [UT-APP-04](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp)<br>[UT-MW-10](../../embedded-inverter-blueprint-c/tests/test_middleware_vf.cpp)<br>[ST-03](../../embedded-inverter-blueprint-c/tests/test_sim_scenario.cpp) | [calc_voltage](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs) | [UT-APP-04](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs)<br>[UT-MW-10](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs)<br>[UT-PBT-04](../../embedded-inverter-blueprint-rs/crates/02_middleware/tests/properties.rs)<br>[UT-PBT-05](../../embedded-inverter-blueprint-rs/crates/02_middleware/tests/properties.rs)<br>[ST-03](../../embedded-inverter-blueprint-rs/crates/app_main/tests/scenario.rs) | 対象外 | 対象外 | ✅ |
| REQ-VF-01 | **SPEC-VF-003** 出力電圧の下限を 0 V とする（負の周波数が与えられても負の電圧を指令しない） | [vf_calc_voltage](../../embedded-inverter-blueprint-c/layers/02_middleware/include/control_vf.h) | [UT-MW-11](../../embedded-inverter-blueprint-c/tests/test_middleware_vf.cpp) | [calc_voltage](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs) | [UT-MW-11](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs)<br>[UT-PBT-04](../../embedded-inverter-blueprint-rs/crates/02_middleware/tests/properties.rs) | 対象外 | 対象外 | ✅ |
| REQ-VF-01 | **SPEC-VF-004** RUN 中は、算出した出力電圧と出力周波数を制御周期ごとに PWM へ指令する | [app_handle_run](../../embedded-inverter-blueprint-c/layers/01_app/src/app_state.c) | [UT-APP-03](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp)<br>[UT-APP-04](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp) | [InverterApp::handle_run](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs) | [UT-APP-03](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs)<br>[UT-APP-04](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs) | 対象外 | 対象外 | ✅ |
| REQ-VF-02 | **SPEC-VF-005** 出力周波数が目標より低いときは、制御周期ごとに accel_rate_hz_s × 制御周期 だけ増やす | [vf_ramp_step](../../embedded-inverter-blueprint-c/layers/02_middleware/include/control_vf.h) | [UT-APP-04](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp)<br>[UT-MW-02](../../embedded-inverter-blueprint-c/tests/test_middleware_vf.cpp)<br>[UT-MW-04](../../embedded-inverter-blueprint-c/tests/test_middleware_vf.cpp)<br>[ST-02](../../embedded-inverter-blueprint-c/tests/test_sim_scenario.cpp) | [ControlVf::ramp_step](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs) | [UT-APP-04](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs)<br>[UT-MW-03](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs)<br>[UT-MW-05](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs)<br>[UT-PBT-02](../../embedded-inverter-blueprint-rs/crates/02_middleware/tests/properties.rs)<br>[ST-02](../../embedded-inverter-blueprint-rs/crates/app_main/tests/scenario.rs) | 対象外 | 対象外 | ✅ |
| REQ-VF-02 | **SPEC-VF-006** 出力周波数が目標より高いときは、制御周期ごとに accel_rate_hz_s × 制御周期 だけ減らす | [vf_ramp_step](../../embedded-inverter-blueprint-c/layers/02_middleware/include/control_vf.h) | [UT-MW-05](../../embedded-inverter-blueprint-c/tests/test_middleware_vf.cpp) | [ControlVf::ramp_step](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs) | [UT-MW-06](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs)<br>[UT-PBT-02](../../embedded-inverter-blueprint-rs/crates/02_middleware/tests/properties.rs) | 対象外 | 対象外 | ✅ |
| REQ-VF-02 | **SPEC-VF-007** 加減速の結果が目標を行き過ぎる場合は、出力周波数を目標周波数に一致させる | [vf_ramp_step](../../embedded-inverter-blueprint-c/layers/02_middleware/include/control_vf.h) | [UT-MW-03](../../embedded-inverter-blueprint-c/tests/test_middleware_vf.cpp)<br>[UT-MW-04](../../embedded-inverter-blueprint-c/tests/test_middleware_vf.cpp)<br>[UT-MW-06](../../embedded-inverter-blueprint-c/tests/test_middleware_vf.cpp)<br>[ST-03](../../embedded-inverter-blueprint-c/tests/test_sim_scenario.cpp) | [ControlVf::ramp_step](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs) | [UT-MW-04](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs)<br>[UT-MW-05](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs)<br>[UT-MW-07](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs)<br>[UT-PBT-01](../../embedded-inverter-blueprint-rs/crates/02_middleware/tests/properties.rs)<br>[UT-PBT-03](../../embedded-inverter-blueprint-rs/crates/02_middleware/tests/properties.rs)<br>[ST-03](../../embedded-inverter-blueprint-rs/crates/app_main/tests/scenario.rs) | 対象外 | 対象外 | ✅ |
| REQ-VF-02 | **SPEC-VF-008** 出力周波数が目標と一致しているときは出力周波数を変えない | [vf_ramp_step](../../embedded-inverter-blueprint-c/layers/02_middleware/include/control_vf.h) | [UT-MW-07](../../embedded-inverter-blueprint-c/tests/test_middleware_vf.cpp) | [ControlVf::ramp_step](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs) | [UT-MW-08](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs)<br>[UT-PBT-01](../../embedded-inverter-blueprint-rs/crates/02_middleware/tests/properties.rs)<br>[UT-PBT-03](../../embedded-inverter-blueprint-rs/crates/02_middleware/tests/properties.rs) | 対象外 | 対象外 | ✅ |

### VEC — ベクトル制御

| 要求 | 仕様 | C 言語版 実装 | C 言語版 検証 | Rust 版 実装 | Rust 版 検証 | 波形表示ツール（Python） 実装 | 波形表示ツール（Python） 検証 | 判定 |
|---|---|---|---|---|---|---|---|---|
| REQ-VEC-01 | **SPEC-VEC-001** 三相の量 (u, v, w) を α = (2u − v − w) / 3、β = (v − w) / √3 で静止座標の αβ 軸の量に変換する（Clarke 変換） | [vec_clarke](../../embedded-inverter-blueprint-c/layers/02_middleware/include/control_vec.h) | [UT-VEC-04](../../embedded-inverter-blueprint-c/tests/test_middleware_vec.cpp)<br>[UT-VEC-08](../../embedded-inverter-blueprint-c/tests/test_middleware_vec.cpp) | [clarke](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/vector.rs) | [UT-VEC-04](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/vector.rs)<br>[UT-VEC-08](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/vector.rs) | 対象外 | 対象外 | ✅ |
| REQ-VEC-01 | **SPEC-VEC-002** αβ 軸の量を d = α cos θ + β sin θ、q = −α sin θ + β cos θ で dq 軸の量に変換する（Park 変換） | [vec_park](../../embedded-inverter-blueprint-c/layers/02_middleware/include/control_vec.h) | [UT-VEC-06](../../embedded-inverter-blueprint-c/tests/test_middleware_vec.cpp)<br>[UT-VEC-08](../../embedded-inverter-blueprint-c/tests/test_middleware_vec.cpp) | [park](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/vector.rs) | [UT-VEC-06](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/vector.rs)<br>[UT-VEC-08](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/vector.rs) | 対象外 | 対象外 | ✅ |
| REQ-VEC-01 | **SPEC-VEC-003** dq 軸の量を Park 変換の逆で αβ 軸に、αβ 軸の量を u = α、v = −α/2 + (√3/2)β、w = −α/2 − (√3/2)β で三相に戻す | [vec_inv_clarke](../../embedded-inverter-blueprint-c/layers/02_middleware/include/control_vec.h)<br>[vec_inv_park](../../embedded-inverter-blueprint-c/layers/02_middleware/include/control_vec.h) | [UT-VEC-05](../../embedded-inverter-blueprint-c/tests/test_middleware_vec.cpp)<br>[UT-VEC-07](../../embedded-inverter-blueprint-c/tests/test_middleware_vec.cpp)<br>[UT-VEC-08](../../embedded-inverter-blueprint-c/tests/test_middleware_vec.cpp) | [inv_clarke](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/vector.rs)<br>[inv_park](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/vector.rs) | [UT-VEC-05](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/vector.rs)<br>[UT-VEC-07](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/vector.rs)<br>[UT-VEC-08](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/vector.rs) | 対象外 | 対象外 | ✅ |
| REQ-VEC-01 | **SPEC-VEC-004** 正弦・余弦・平方根は、標準ライブラリを使わずに計算する（SPEC-ARCH-003）。 正弦・余弦の誤差は −4π〜4π の角度で 1e-5 以下とし、絶対値が 1024 rad を超える角度と NaN では 0 を返す | [vec_sincos](../../embedded-inverter-blueprint-c/layers/02_middleware/include/control_vec.h)<br>[vec_magnitude](../../embedded-inverter-blueprint-c/layers/02_middleware/include/control_vec.h) | [UT-VEC-01](../../embedded-inverter-blueprint-c/tests/test_middleware_vec.cpp)<br>[UT-VEC-02](../../embedded-inverter-blueprint-c/tests/test_middleware_vec.cpp)<br>[UT-VEC-03](../../embedded-inverter-blueprint-c/tests/test_middleware_vec.cpp) | [SinCos::new](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/vector.rs)<br>[magnitude](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/vector.rs) | [UT-VEC-01](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/vector.rs)<br>[UT-VEC-02](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/vector.rs)<br>[UT-VEC-03](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/vector.rs) | 対象外 | 対象外 | ✅ |
| REQ-VEC-02 | **SPEC-VEC-005** 制御周期ごとに、d 軸・q 軸それぞれで、電圧 = current_kp × 誤差 + 積分項 を計算し、 積分項に current_ki × 誤差 × 制御周期 を足す（誤差 = 目標 − 計測した電流） | [vec_app_init](../../embedded-inverter-blueprint-c/layers/01_app/include/app_vec.h)<br>[vec_init](../../embedded-inverter-blueprint-c/layers/02_middleware/include/control_vec.h)<br>[vec_reset](../../embedded-inverter-blueprint-c/layers/02_middleware/include/control_vec.h)<br>[vec_current_pi](../../embedded-inverter-blueprint-c/layers/02_middleware/include/control_vec.h) | [UT-AVEC-07](../../embedded-inverter-blueprint-c/tests/test_app_vec.cpp)<br>[UT-VEC-09](../../embedded-inverter-blueprint-c/tests/test_middleware_vec.cpp)<br>[UT-VEC-10](../../embedded-inverter-blueprint-c/tests/test_middleware_vec.cpp)<br>[UT-VEC-12](../../embedded-inverter-blueprint-c/tests/test_middleware_vec.cpp) | [VectorApp::new](../../embedded-inverter-blueprint-rs/crates/01_app/src/vector.rs)<br>[VectorController::new](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/vector.rs)<br>[VectorController::reset](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/vector.rs)<br>[VectorController::current_pi](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/vector.rs) | [UT-AVEC-07](../../embedded-inverter-blueprint-rs/crates/01_app/src/vector.rs)<br>[UT-VEC-09](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/vector.rs)<br>[UT-VEC-10](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/vector.rs)<br>[UT-VEC-12](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/vector.rs) | 対象外 | 対象外 | ✅ |
| REQ-VEC-02 | **SPEC-VEC-006** d 軸と q 軸の干渉を打ち消すため、d 軸の電圧から ω × L × q 軸電流 を引き、 q 軸の電圧に ω × (L × d 軸電流 + 鎖交磁束) を足す（ω は電気角速度） | [vec_current_pi](../../embedded-inverter-blueprint-c/layers/02_middleware/include/control_vec.h) | [UT-VEC-11](../../embedded-inverter-blueprint-c/tests/test_middleware_vec.cpp) | [VectorController::current_pi](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/vector.rs) | [UT-VEC-11](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/vector.rs) | 対象外 | 対象外 | ✅ |
| REQ-VEC-02 | **SPEC-VEC-007** 電圧ベクトルの大きさが vec_max_voltage_v を超えるときは、向きを保ったまま大きさを vec_max_voltage_v にする | [vec_current_pi](../../embedded-inverter-blueprint-c/layers/02_middleware/include/control_vec.h) | [UT-AVEC-08](../../embedded-inverter-blueprint-c/tests/test_app_vec.cpp)<br>[UT-VEC-13](../../embedded-inverter-blueprint-c/tests/test_middleware_vec.cpp) | [VectorController::current_pi](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/vector.rs) | [UT-AVEC-08](../../embedded-inverter-blueprint-rs/crates/01_app/src/vector.rs)<br>[UT-VEC-13](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/vector.rs) | 対象外 | 対象外 | ✅ |
| REQ-VEC-02 | **SPEC-VEC-008** 電圧ベクトルを制限した周期は、d 軸・q 軸とも積分項を更新しない（積分の蓄積で応答が遅れるのを防ぐ） | [vec_current_pi](../../embedded-inverter-blueprint-c/layers/02_middleware/include/control_vec.h) | [UT-VEC-14](../../embedded-inverter-blueprint-c/tests/test_middleware_vec.cpp) | [VectorController::current_pi](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/vector.rs) | [UT-VEC-14](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/vector.rs) | 対象外 | 対象外 | ✅ |
| REQ-VEC-03 | **SPEC-VEC-011** 回転子の角度の変化 ÷ 制御周期 から回転速度を求め、電気角の周波数 [Hz] で表す。 角度が 2π から 0 に戻るときも、変化を −π〜π の範囲で扱って正しく求める | [vec_update_speed](../../embedded-inverter-blueprint-c/layers/02_middleware/include/control_vec.h) | [UT-AVEC-03](../../embedded-inverter-blueprint-c/tests/test_app_vec.cpp)<br>[UT-VEC-15](../../embedded-inverter-blueprint-c/tests/test_middleware_vec.cpp) | [VectorController::update_speed](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/vector.rs) | [UT-AVEC-03](../../embedded-inverter-blueprint-rs/crates/01_app/src/vector.rs)<br>[UT-VEC-15](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/vector.rs) | 対象外 | 対象外 | ✅ |
| REQ-VEC-03 | **SPEC-VEC-013** q 軸電流の目標 = speed_kp × 速度の誤差 + 積分項 とし、積分項に speed_ki × 誤差 × 制御周期 を足す。 目標は ±iq_max_a に制限し、制限した周期は積分項を更新しない | [vec_speed_pi](../../embedded-inverter-blueprint-c/layers/02_middleware/include/control_vec.h) | [UT-VEC-16](../../embedded-inverter-blueprint-c/tests/test_middleware_vec.cpp)<br>[ST-08](../../embedded-inverter-blueprint-c/tests/test_sim_vector.cpp) | [VectorController::speed_pi](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/vector.rs) | [UT-VEC-16](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/vector.rs)<br>[ST-08](../../embedded-inverter-blueprint-rs/crates/app_main/tests/vector.rs) | 対象外 | 対象外 | ✅ |
| REQ-VEC-04 | **SPEC-VEC-009** d 軸電流の目標は 0 A とする | [vec_app_tick](../../embedded-inverter-blueprint-c/layers/01_app/include/app_vec.h)<br>[vec_app_handle_run](../../embedded-inverter-blueprint-c/layers/01_app/src/app_vec.c) | [UT-AVEC-02](../../embedded-inverter-blueprint-c/tests/test_app_vec.cpp)<br>[ST-07](../../embedded-inverter-blueprint-c/tests/test_sim_vector.cpp) | [VectorApp::tick](../../embedded-inverter-blueprint-rs/crates/01_app/src/vector.rs)<br>[VectorApp::handle_run](../../embedded-inverter-blueprint-rs/crates/01_app/src/vector.rs) | [UT-AVEC-02](../../embedded-inverter-blueprint-rs/crates/01_app/src/vector.rs)<br>[ST-07](../../embedded-inverter-blueprint-rs/crates/app_main/tests/vector.rs) | 対象外 | 対象外 | ✅ |
| REQ-VEC-04 | **SPEC-VEC-010** RUN 中は、制御周期ごとに三相の電流と回転子の角度を計測し、算出した電圧を三相の電圧指令として PWM へ指令する | [run_vector_row](../../embedded-inverter-blueprint-c/app_main/main.c)<br>[vec_app_tick](../../embedded-inverter-blueprint-c/layers/01_app/include/app_vec.h)<br>[vec_app_handle_run](../../embedded-inverter-blueprint-c/layers/01_app/src/app_vec.c) | [UT-AVEC-02](../../embedded-inverter-blueprint-c/tests/test_app_vec.cpp)<br>[UT-AVEC-03](../../embedded-inverter-blueprint-c/tests/test_app_vec.cpp)<br>[UT-AVEC-08](../../embedded-inverter-blueprint-c/tests/test_app_vec.cpp) | [VectorApp::tick](../../embedded-inverter-blueprint-rs/crates/01_app/src/vector.rs)<br>[VectorApp::handle_run](../../embedded-inverter-blueprint-rs/crates/01_app/src/vector.rs)<br>[Target::run_row](../../embedded-inverter-blueprint-rs/crates/app_main/src/main.rs) | [UT-AVEC-02](../../embedded-inverter-blueprint-rs/crates/01_app/src/vector.rs)<br>[UT-AVEC-03](../../embedded-inverter-blueprint-rs/crates/01_app/src/vector.rs)<br>[UT-AVEC-08](../../embedded-inverter-blueprint-rs/crates/01_app/src/vector.rs) | 対象外 | 対象外 | ✅ |
| REQ-VEC-04 | **SPEC-VEC-012** 速度の目標は、運転指令の周波数へ V/f 制御と同じランプで加減速させる（SPEC-VF-005〜008） | [vec_app_start](../../embedded-inverter-blueprint-c/layers/01_app/include/app_vec.h)<br>[vec_app_handle_run](../../embedded-inverter-blueprint-c/layers/01_app/src/app_vec.c) | [UT-AVEC-02](../../embedded-inverter-blueprint-c/tests/test_app_vec.cpp)<br>[ST-07](../../embedded-inverter-blueprint-c/tests/test_sim_vector.cpp) | [SpeedRamp::step](../../embedded-inverter-blueprint-rs/crates/01_app/src/vector.rs)<br>[VectorApp::start](../../embedded-inverter-blueprint-rs/crates/01_app/src/vector.rs)<br>[VectorApp::handle_run](../../embedded-inverter-blueprint-rs/crates/01_app/src/vector.rs) | [UT-AVEC-02](../../embedded-inverter-blueprint-rs/crates/01_app/src/vector.rs)<br>[ST-07](../../embedded-inverter-blueprint-rs/crates/app_main/tests/vector.rs) | 対象外 | 対象外 | ✅ |
| REQ-VEC-04 | **SPEC-VEC-014** 停止指令で速度の目標が 0 Hz に達したら、V/f 制御と同じく STOP に遷移してゲートを遮断する（SPEC-CMD-006） | [vec_app_stop](../../embedded-inverter-blueprint-c/layers/01_app/include/app_vec.h)<br>[vec_app_handle_run](../../embedded-inverter-blueprint-c/layers/01_app/src/app_vec.c) | [UT-AVEC-06](../../embedded-inverter-blueprint-c/tests/test_app_vec.cpp)<br>[ST-09](../../embedded-inverter-blueprint-c/tests/test_sim_vector.cpp) | [VectorApp::stop](../../embedded-inverter-blueprint-rs/crates/01_app/src/vector.rs)<br>[VectorApp::handle_run](../../embedded-inverter-blueprint-rs/crates/01_app/src/vector.rs) | [UT-AVEC-06](../../embedded-inverter-blueprint-rs/crates/01_app/src/vector.rs)<br>[ST-09](../../embedded-inverter-blueprint-rs/crates/app_main/tests/vector.rs) | 対象外 | 対象外 | ✅ |
| REQ-VEC-04 | **SPEC-VEC-015** シミュレータの起動オプション --control vf\|vector で制御方式を選ぶ。既定は vf とし、vf の出力は今までと同じにする | [main](../../embedded-inverter-blueprint-c/app_main/main.c) | [UT-OPT-10](../../embedded-inverter-blueprint-c/tests/test_sim_options.cpp)<br>[ST-07](../../embedded-inverter-blueprint-c/tests/test_sim_vector.cpp) | [run](../../embedded-inverter-blueprint-rs/crates/app_main/src/main.rs)<br>[parse](../../embedded-inverter-blueprint-rs/crates/app_main/src/options.rs) | [UT-OPT-10](../../embedded-inverter-blueprint-rs/crates/app_main/src/options.rs)<br>[ST-07](../../embedded-inverter-blueprint-rs/crates/app_main/tests/vector.rs) | 対象外 | 対象外 | ✅ |
| REQ-VEC-04 | **SPEC-VEC-016** ベクトル制御では、三相の電流のうち絶対値が最大のものを過電流の判定（SPEC-PROT-002・SPEC-PROT-010）に使う | [vec_app_tick](../../embedded-inverter-blueprint-c/layers/01_app/include/app_vec.h) | [UT-AVEC-04](../../embedded-inverter-blueprint-c/tests/test_app_vec.cpp) | [VectorApp::tick](../../embedded-inverter-blueprint-rs/crates/01_app/src/vector.rs) | [UT-AVEC-04](../../embedded-inverter-blueprint-rs/crates/01_app/src/vector.rs) | 対象外 | 対象外 | ✅ |
| REQ-VEC-04 | **SPEC-VEC-017** ベクトル制御では vec_control_period_s の周期で計算し、CSV は 0.01 s ごとに 1 行出す。 列は SPEC-SIM-003 の 5 列に speed_hz,id_a,iq_a を加え、voltage_v と current_a には電圧・電流ベクトルの大きさを出す | [run_vector_row](../../embedded-inverter-blueprint-c/app_main/main.c)<br>[main](../../embedded-inverter-blueprint-c/app_main/main.c)<br>[vec_app_get_freq_hz](../../embedded-inverter-blueprint-c/layers/01_app/include/app_vec.h)<br>[vec_app_get_speed_hz](../../embedded-inverter-blueprint-c/layers/01_app/include/app_vec.h)<br>[vec_app_get_voltage_v](../../embedded-inverter-blueprint-c/layers/01_app/include/app_vec.h)<br>[vec_app_get_current_a](../../embedded-inverter-blueprint-c/layers/01_app/include/app_vec.h)<br>[vec_app_get_current_dq](../../embedded-inverter-blueprint-c/layers/01_app/include/app_vec.h) | [UT-AVEC-03](../../embedded-inverter-blueprint-c/tests/test_app_vec.cpp)<br>[ST-07](../../embedded-inverter-blueprint-c/tests/test_sim_vector.cpp) | [VectorApp::freq_hz](../../embedded-inverter-blueprint-rs/crates/01_app/src/vector.rs)<br>[VectorApp::speed_hz](../../embedded-inverter-blueprint-rs/crates/01_app/src/vector.rs)<br>[VectorApp::voltage_v](../../embedded-inverter-blueprint-rs/crates/01_app/src/vector.rs)<br>[VectorApp::current_a](../../embedded-inverter-blueprint-rs/crates/01_app/src/vector.rs)<br>[VectorApp::current_dq](../../embedded-inverter-blueprint-rs/crates/01_app/src/vector.rs)<br>[Target::run_row](../../embedded-inverter-blueprint-rs/crates/app_main/src/main.rs)<br>[run](../../embedded-inverter-blueprint-rs/crates/app_main/src/main.rs) | [UT-AVEC-03](../../embedded-inverter-blueprint-rs/crates/01_app/src/vector.rs)<br>[ST-07](../../embedded-inverter-blueprint-rs/crates/app_main/tests/vector.rs) | 対象外 | 対象外 | ✅ |
| REQ-VEC-04 | **SPEC-VEC-023** シミュレータの指令 torque <N·m> で、仮想 PMSM の負荷トルクを変える（SPEC-VEC-020） | [apply_one](../../embedded-inverter-blueprint-c/app_main/main.c) | [UT-SCMD-09](../../embedded-inverter-blueprint-c/tests/test_sim_command.cpp)<br>[UT-SCMD-10](../../embedded-inverter-blueprint-c/tests/test_sim_command.cpp)<br>[ST-08](../../embedded-inverter-blueprint-c/tests/test_sim_vector.cpp)<br>[ST-09](../../embedded-inverter-blueprint-c/tests/test_sim_vector.cpp) | [apply_vec](../../embedded-inverter-blueprint-rs/crates/app_main/src/command.rs)<br>[Target::apply](../../embedded-inverter-blueprint-rs/crates/app_main/src/main.rs)<br>[parse_command](../../embedded-inverter-blueprint-rs/crates/command/src/lib.rs) | [UT-SCMD-10](../../embedded-inverter-blueprint-rs/crates/app_main/src/command.rs)<br>[ST-08](../../embedded-inverter-blueprint-rs/crates/app_main/tests/vector.rs)<br>[ST-09](../../embedded-inverter-blueprint-rs/crates/app_main/tests/vector.rs)<br>[UT-SCMD-09](../../embedded-inverter-blueprint-rs/crates/command/src/lib.rs) | 対象外 | 対象外 | ✅ |
| REQ-VEC-04 | **SPEC-VEC-022** ベクトル制御の標準シナリオでも、C 版と Rust 版の CSV がバイト単位で一致する（SPEC-SIM-004） | — | テスト | — | [just parity](../../embedded-inverter-blueprint-rs/justfile) | 対象外 | 対象外 | ✅ |
| REQ-VEC-05 | **SPEC-VEC-018** 仮想 PMSM は dq 軸の電圧方程式と運動方程式を前進オイラー法で vec_control_period_s ごとに積分する。 三相の電圧指令を受け取り、三相の電流と機械角を返す | [run_vector_row](../../embedded-inverter-blueprint-c/app_main/main.c)<br>[sim_pmsm_init](../../embedded-inverter-blueprint-c/layers/04_driver/sim/include/sim_pmsm.h)<br>[sim_pmsm_step](../../embedded-inverter-blueprint-c/layers/04_driver/sim/include/sim_pmsm.h)<br>[sim_pmsm_torque_nm](../../embedded-inverter-blueprint-c/layers/04_driver/sim/include/sim_pmsm.h)<br>[sim_pmsm_as_hal](../../embedded-inverter-blueprint-c/layers/04_driver/sim/include/sim_pmsm.h)<br>[pmsm_set_phase_voltages](../../embedded-inverter-blueprint-c/layers/04_driver/sim/src/sim_pmsm.c)<br>[pmsm_read_phase_currents](../../embedded-inverter-blueprint-c/layers/04_driver/sim/src/sim_pmsm.c)<br>[pmsm_read_rotor_angle_rad](../../embedded-inverter-blueprint-c/layers/04_driver/sim/src/sim_pmsm.c) | [UT-PMSM-01](../../embedded-inverter-blueprint-c/tests/test_driver_sim_pmsm.cpp)<br>[UT-PMSM-02](../../embedded-inverter-blueprint-c/tests/test_driver_sim_pmsm.cpp)<br>[UT-PMSM-03](../../embedded-inverter-blueprint-c/tests/test_driver_sim_pmsm.cpp)<br>[UT-PMSM-04](../../embedded-inverter-blueprint-c/tests/test_driver_sim_pmsm.cpp) | [SimPmsm::new](../../embedded-inverter-blueprint-rs/crates/04_driver_sim/src/pmsm.rs)<br>[SimPmsm::torque_nm](../../embedded-inverter-blueprint-rs/crates/04_driver_sim/src/pmsm.rs)<br>[SimPmsm::step](../../embedded-inverter-blueprint-rs/crates/04_driver_sim/src/pmsm.rs)<br>[impl HalVectorInverter for SimPmsm](../../embedded-inverter-blueprint-rs/crates/04_driver_sim/src/pmsm.rs)<br>[Target::run_row](../../embedded-inverter-blueprint-rs/crates/app_main/src/main.rs) | [UT-PMSM-01](../../embedded-inverter-blueprint-rs/crates/04_driver_sim/src/pmsm.rs)<br>[UT-PMSM-02](../../embedded-inverter-blueprint-rs/crates/04_driver_sim/src/pmsm.rs)<br>[UT-PMSM-03](../../embedded-inverter-blueprint-rs/crates/04_driver_sim/src/pmsm.rs)<br>[UT-PMSM-04](../../embedded-inverter-blueprint-rs/crates/04_driver_sim/src/pmsm.rs) | 対象外 | 対象外 | ✅ |
| REQ-VEC-05 | **SPEC-VEC-019** ゲート遮断中は電流を 0 A とし、モータは摩擦と負荷で減速する（還流ダイオードを通る電流は扱わない） | [sim_pmsm_step](../../embedded-inverter-blueprint-c/layers/04_driver/sim/include/sim_pmsm.h)<br>[pmsm_gate_shutdown](../../embedded-inverter-blueprint-c/layers/04_driver/sim/src/sim_pmsm.c) | [UT-PMSM-06](../../embedded-inverter-blueprint-c/tests/test_driver_sim_pmsm.cpp)<br>[ST-09](../../embedded-inverter-blueprint-c/tests/test_sim_vector.cpp) | [SimPmsm::step](../../embedded-inverter-blueprint-rs/crates/04_driver_sim/src/pmsm.rs)<br>[SimPmsm::gate_shutdown](../../embedded-inverter-blueprint-rs/crates/04_driver_sim/src/pmsm.rs) | [UT-PMSM-06](../../embedded-inverter-blueprint-rs/crates/04_driver_sim/src/pmsm.rs)<br>[ST-09](../../embedded-inverter-blueprint-rs/crates/app_main/tests/vector.rs) | 対象外 | 対象外 | ✅ |
| REQ-VEC-05 | **SPEC-VEC-020** 仮想 PMSM の負荷トルクは、正の向きに回っている間だけ回転を妨げる向きに働く（止まっているモータを逆向きに回さない） | [sim_pmsm_set_load_torque](../../embedded-inverter-blueprint-c/layers/04_driver/sim/include/sim_pmsm.h)<br>[sim_pmsm_step](../../embedded-inverter-blueprint-c/layers/04_driver/sim/include/sim_pmsm.h) | [UT-PMSM-06](../../embedded-inverter-blueprint-c/tests/test_driver_sim_pmsm.cpp)<br>[UT-PMSM-07](../../embedded-inverter-blueprint-c/tests/test_driver_sim_pmsm.cpp)<br>[ST-08](../../embedded-inverter-blueprint-c/tests/test_sim_vector.cpp) | [SimPmsm::set_load_torque](../../embedded-inverter-blueprint-rs/crates/04_driver_sim/src/pmsm.rs)<br>[SimPmsm::step](../../embedded-inverter-blueprint-rs/crates/04_driver_sim/src/pmsm.rs) | [UT-PMSM-06](../../embedded-inverter-blueprint-rs/crates/04_driver_sim/src/pmsm.rs)<br>[UT-PMSM-07](../../embedded-inverter-blueprint-rs/crates/04_driver_sim/src/pmsm.rs)<br>[ST-08](../../embedded-inverter-blueprint-rs/crates/app_main/tests/vector.rs) | 対象外 | 対象外 | ✅ |
| REQ-VEC-05 | **SPEC-VEC-021** 定常状態の電流とトルクが、モータの式から計算した値と一致することを確かめる | — | [UT-PMSM-05](../../embedded-inverter-blueprint-c/tests/test_driver_sim_pmsm.cpp)<br>[ST-08](../../embedded-inverter-blueprint-c/tests/test_sim_vector.cpp) | — | [UT-PMSM-05](../../embedded-inverter-blueprint-rs/crates/04_driver_sim/src/pmsm.rs)<br>[ST-08](../../embedded-inverter-blueprint-rs/crates/app_main/tests/vector.rs) | 対象外 | 対象外 | ✅ |

### PROT — 保護

| 要求 | 仕様 | C 言語版 実装 | C 言語版 検証 | Rust 版 実装 | Rust 版 検証 | 波形表示ツール（Python） 実装 | 波形表示ツール（Python） 検証 | 判定 |
|---|---|---|---|---|---|---|---|---|
| REQ-PROT-01 | **SPEC-PROT-001** 出力電流を制御周期ごとに（状態によらず）計測する | [app_tick](../../embedded-inverter-blueprint-c/layers/01_app/include/app_state.h)<br>[vec_app_tick](../../embedded-inverter-blueprint-c/layers/01_app/include/app_vec.h) | [UT-APP-05](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp)<br>[UT-AVEC-04](../../embedded-inverter-blueprint-c/tests/test_app_vec.cpp) | [InverterApp::tick](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs)<br>[VectorApp::tick](../../embedded-inverter-blueprint-rs/crates/01_app/src/vector.rs) | [UT-APP-05](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs)<br>[UT-AVEC-04](../../embedded-inverter-blueprint-rs/crates/01_app/src/vector.rs) | 対象外 | 対象外 | ✅ |
| REQ-PROT-01 | **SPEC-PROT-002** 計測電流の絶対値が oc_threshold_a を超えたら過電流と判定する（しきい値ちょうどは正常とする） | [vf_is_overcurrent](../../embedded-inverter-blueprint-c/layers/02_middleware/include/control_vf.h) | [UT-APP-09](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp)<br>[UT-APP-17](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp)<br>[UT-MW-12](../../embedded-inverter-blueprint-c/tests/test_middleware_vf.cpp)<br>[UT-MW-13](../../embedded-inverter-blueprint-c/tests/test_middleware_vf.cpp)<br>[UT-MW-14](../../embedded-inverter-blueprint-c/tests/test_middleware_vf.cpp)<br>[ST-04](../../embedded-inverter-blueprint-c/tests/test_sim_scenario.cpp)<br>[ST-05](../../embedded-inverter-blueprint-c/tests/test_sim_scenario.cpp) | [is_overcurrent](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs) | [UT-APP-09](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs)<br>[UT-APP-11](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs)<br>[UT-MW-12](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs)<br>[UT-MW-13](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs)<br>[UT-MW-14](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs)<br>[UT-PBT-06](../../embedded-inverter-blueprint-rs/crates/02_middleware/tests/properties.rs)<br>[ST-04](../../embedded-inverter-blueprint-rs/crates/app_main/tests/scenario.rs)<br>[ST-05](../../embedded-inverter-blueprint-rs/crates/app_main/tests/scenario.rs) | 対象外 | 対象外 | ✅ |
| REQ-PROT-01 | **SPEC-PROT-003** STOP・RUN のどちらでも、過電流でトリップする（SPEC-PROT-011）制御周期のうちに FAULT へ遷移し、ゲートを遮断する | [app_tick](../../embedded-inverter-blueprint-c/layers/01_app/include/app_state.h)<br>[vec_app_tick](../../embedded-inverter-blueprint-c/layers/01_app/include/app_vec.h)<br>[app_shutdown_output](../../embedded-inverter-blueprint-c/layers/01_app/src/app_state.c)<br>[vec_app_shutdown_output](../../embedded-inverter-blueprint-c/layers/01_app/src/app_vec.c) | [UT-APP-08](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp)<br>[UT-APP-09](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp)<br>[UT-APP-10](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp)<br>[UT-AVEC-04](../../embedded-inverter-blueprint-c/tests/test_app_vec.cpp)<br>[ST-05](../../embedded-inverter-blueprint-c/tests/test_sim_scenario.cpp) | [InverterApp::tick](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs)<br>[InverterApp::shutdown_output](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs)<br>[VectorApp::tick](../../embedded-inverter-blueprint-rs/crates/01_app/src/vector.rs)<br>[VectorApp::shutdown_output](../../embedded-inverter-blueprint-rs/crates/01_app/src/vector.rs) | [UT-APP-08](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs)<br>[UT-APP-09](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs)<br>[UT-APP-10](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs)<br>[UT-AVEC-04](../../embedded-inverter-blueprint-rs/crates/01_app/src/vector.rs)<br>[ST-05](../../embedded-inverter-blueprint-rs/crates/app_main/tests/scenario.rs) | 対象外 | 対象外 | ✅ |
| REQ-PROT-01 | **SPEC-PROT-004** 過電流の判定を状態ごとの処理より先に行い、過電流でトリップする制御周期には PWM 出力を指令しない | [app_tick](../../embedded-inverter-blueprint-c/layers/01_app/include/app_state.h)<br>[vec_app_tick](../../embedded-inverter-blueprint-c/layers/01_app/include/app_vec.h) | [UT-APP-08](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp) | [InverterApp::tick](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs)<br>[VectorApp::tick](../../embedded-inverter-blueprint-rs/crates/01_app/src/vector.rs) | [UT-APP-08](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs) | 対象外 | 対象外 | ✅ |
| REQ-PROT-01 | **SPEC-PROT-005** FAULT への遷移時に運転指令を解除し、出力周波数・目標周波数を 0 Hz、出力電圧を 0 V に戻す | [app_tick](../../embedded-inverter-blueprint-c/layers/01_app/include/app_state.h)<br>[vec_app_tick](../../embedded-inverter-blueprint-c/layers/01_app/include/app_vec.h)<br>[vf_reset](../../embedded-inverter-blueprint-c/layers/02_middleware/include/control_vf.h) | [UT-APP-08](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp)<br>[UT-MW-08](../../embedded-inverter-blueprint-c/tests/test_middleware_vf.cpp)<br>[ST-05](../../embedded-inverter-blueprint-c/tests/test_sim_scenario.cpp) | [InverterApp::tick](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs)<br>[VectorApp::tick](../../embedded-inverter-blueprint-rs/crates/01_app/src/vector.rs)<br>[ControlVf::reset](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs) | [UT-APP-08](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs)<br>[UT-MW-02](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs)<br>[ST-05](../../embedded-inverter-blueprint-rs/crates/app_main/tests/scenario.rs) | 対象外 | 対象外 | ✅ |
| REQ-PROT-01 | **SPEC-PROT-009** ハードウェアがゲートを遮断したかを制御周期ごとに確かめ、STOP・RUN のどちらでも、遮断していれば 電流の計測値によらず過電流と同じ処理で FAULT へ遷移する。原因が続いている間は、異常リセットをしても FAULT に戻る | [app_tick](../../embedded-inverter-blueprint-c/layers/01_app/include/app_state.h)<br>[vec_app_tick](../../embedded-inverter-blueprint-c/layers/01_app/include/app_vec.h) | [UT-APP-18](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp)<br>[UT-APP-19](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp)<br>[UT-APP-22](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp)<br>[UT-AVEC-05](../../embedded-inverter-blueprint-c/tests/test_app_vec.cpp)<br>[UT-STM-16](../../embedded-inverter-blueprint-c/tests/test_stm32_inverter.cpp) | [InverterApp::tick](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs)<br>[VectorApp::tick](../../embedded-inverter-blueprint-rs/crates/01_app/src/vector.rs)<br>[poll_hw_trip](../../embedded-inverter-blueprint-rs/crates/03_hal/src/lib.rs) | [UT-APP-18](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs)<br>[UT-APP-19](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs)<br>[UT-APP-22](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs)<br>[UT-AVEC-05](../../embedded-inverter-blueprint-rs/crates/01_app/src/vector.rs)<br>[UT-STM-14](../../embedded-inverter-blueprint-rs/crates/04_driver_stm32/src/tests.rs) | 対象外 | 対象外 | ✅ |
| REQ-PROT-01 | **SPEC-PROT-010** 計測電流が数値でない（NaN）ときは、過電流と判定する | [vf_is_overcurrent](../../embedded-inverter-blueprint-c/layers/02_middleware/include/control_vf.h) | [UT-APP-20](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp)<br>[UT-AVEC-04](../../embedded-inverter-blueprint-c/tests/test_app_vec.cpp)<br>[UT-MW-15](../../embedded-inverter-blueprint-c/tests/test_middleware_vf.cpp) | [is_overcurrent](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs) | [UT-APP-20](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs)<br>[UT-AVEC-04](../../embedded-inverter-blueprint-rs/crates/01_app/src/vector.rs)<br>[UT-MW-15](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs) | 対象外 | 対象外 | ✅ |
| REQ-PROT-02-01 | **SPEC-PROT-006** FAULT 中は運転指令を受け付けない | [app_start](../../embedded-inverter-blueprint-c/layers/01_app/include/app_state.h)<br>[vec_app_start](../../embedded-inverter-blueprint-c/layers/01_app/include/app_vec.h) | [UT-APP-11](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp)<br>[UT-AVEC-07](../../embedded-inverter-blueprint-c/tests/test_app_vec.cpp) | [InverterApp::start](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs)<br>[VectorApp::start](../../embedded-inverter-blueprint-rs/crates/01_app/src/vector.rs) | [UT-APP-12](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs)<br>[UT-AVEC-07](../../embedded-inverter-blueprint-rs/crates/01_app/src/vector.rs) | 対象外 | 対象外 | ✅ |
| REQ-PROT-02-01 | **SPEC-PROT-007** FAULT 中はゲート遮断を維持し、過電流の判定とゲート遮断の指令を繰り返さない | [app_tick](../../embedded-inverter-blueprint-c/layers/01_app/include/app_state.h)<br>[vec_app_tick](../../embedded-inverter-blueprint-c/layers/01_app/include/app_vec.h) | [UT-APP-11](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp)<br>[ST-06](../../embedded-inverter-blueprint-c/tests/test_sim_scenario.cpp) | [InverterApp::tick](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs)<br>[VectorApp::tick](../../embedded-inverter-blueprint-rs/crates/01_app/src/vector.rs) | [UT-APP-12](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs)<br>[ST-06](../../embedded-inverter-blueprint-rs/crates/app_main/tests/scenario.rs) | 対象外 | 対象外 | ✅ |
| REQ-PROT-02-02 | **SPEC-PROT-008** 異常リセット指令で FAULT から STOP に戻る。FAULT 以外で異常リセット指令を受けても何もしない | [app_reset_fault](../../embedded-inverter-blueprint-c/layers/01_app/include/app_state.h)<br>[vec_app_reset_fault](../../embedded-inverter-blueprint-c/layers/01_app/include/app_vec.h) | [UT-APP-12](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp)<br>[UT-APP-13](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp)<br>[UT-APP-15](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp)<br>[UT-APP-19](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp)<br>[UT-APP-20](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp)<br>[UT-AVEC-07](../../embedded-inverter-blueprint-c/tests/test_app_vec.cpp) | [InverterApp::reset_fault](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs)<br>[VectorApp::reset_fault](../../embedded-inverter-blueprint-rs/crates/01_app/src/vector.rs) | [UT-APP-13](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs)<br>[UT-APP-14](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs)<br>[UT-APP-16](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs)<br>[UT-APP-20](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs)<br>[UT-AVEC-07](../../embedded-inverter-blueprint-rs/crates/01_app/src/vector.rs) | 対象外 | 対象外 | ✅ |
| REQ-PROT-03 | **SPEC-PROT-011** 過電流の判定（SPEC-PROT-002・SPEC-PROT-010）が oc_trip_count 周期連続したときにトリップする。連続が oc_trip_count − 1 周期まではトリップせず、過電流でないときと同じく運転を続ける | [app_tick](../../embedded-inverter-blueprint-c/layers/01_app/include/app_state.h)<br>[vec_app_tick](../../embedded-inverter-blueprint-c/layers/01_app/include/app_vec.h)<br>[OcFilter](../../embedded-inverter-blueprint-c/layers/02_middleware/include/control_vf.h)<br>[oc_filter_update](../../embedded-inverter-blueprint-c/layers/02_middleware/include/control_vf.h)<br>[oc_filter_get_count](../../embedded-inverter-blueprint-c/layers/02_middleware/include/control_vf.h) | [UT-APP-08](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp)<br>[UT-APP-21](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp)<br>[UT-AVEC-04](../../embedded-inverter-blueprint-c/tests/test_app_vec.cpp)<br>[UT-MW-16](../../embedded-inverter-blueprint-c/tests/test_middleware_vf.cpp)<br>[UT-MW-17](../../embedded-inverter-blueprint-c/tests/test_middleware_vf.cpp)<br>[UT-MW-18](../../embedded-inverter-blueprint-c/tests/test_middleware_vf.cpp)<br>[ST-04](../../embedded-inverter-blueprint-c/tests/test_sim_scenario.cpp)<br>[ST-05](../../embedded-inverter-blueprint-c/tests/test_sim_scenario.cpp) | [InverterApp::tick](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs)<br>[VectorApp::tick](../../embedded-inverter-blueprint-rs/crates/01_app/src/vector.rs)<br>[OcFilter::update](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs)<br>[OcFilter::count](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs) | [UT-APP-08](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs)<br>[UT-APP-21](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs)<br>[UT-AVEC-04](../../embedded-inverter-blueprint-rs/crates/01_app/src/vector.rs)<br>[UT-MW-16](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs)<br>[UT-MW-17](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs)<br>[UT-MW-18](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs)<br>[ST-04](../../embedded-inverter-blueprint-rs/crates/app_main/tests/scenario.rs)<br>[ST-05](../../embedded-inverter-blueprint-rs/crates/app_main/tests/scenario.rs) | 対象外 | 対象外 | ✅ |
| REQ-PROT-03 | **SPEC-PROT-012** 過電流でない周期があれば、連続の数を 0 に戻す。初期化のときと、FAULT へ遷移するとき（ハードウェアの遮断によるものを含む）にも 0 に戻す | [app_init](../../embedded-inverter-blueprint-c/layers/01_app/include/app_state.h)<br>[app_tick](../../embedded-inverter-blueprint-c/layers/01_app/include/app_state.h)<br>[vec_app_init](../../embedded-inverter-blueprint-c/layers/01_app/include/app_vec.h)<br>[vec_app_tick](../../embedded-inverter-blueprint-c/layers/01_app/include/app_vec.h)<br>[oc_filter_reset](../../embedded-inverter-blueprint-c/layers/02_middleware/include/control_vf.h)<br>[oc_filter_update](../../embedded-inverter-blueprint-c/layers/02_middleware/include/control_vf.h) | [UT-APP-21](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp)<br>[UT-APP-22](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp)<br>[UT-MW-18](../../embedded-inverter-blueprint-c/tests/test_middleware_vf.cpp)<br>[UT-MW-19](../../embedded-inverter-blueprint-c/tests/test_middleware_vf.cpp) | [InverterApp::new](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs)<br>[InverterApp::tick](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs)<br>[VectorApp::new](../../embedded-inverter-blueprint-rs/crates/01_app/src/vector.rs)<br>[VectorApp::tick](../../embedded-inverter-blueprint-rs/crates/01_app/src/vector.rs)<br>[OcFilter::new](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs)<br>[OcFilter::reset](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs)<br>[OcFilter::update](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs) | [UT-APP-21](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs)<br>[UT-APP-22](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs)<br>[UT-MW-18](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs)<br>[UT-MW-19](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs) | 対象外 | 対象外 | ✅ |

### ARCH — ソフトウェア構造

| 要求 | 仕様 | C 言語版 実装 | C 言語版 検証 | Rust 版 実装 | Rust 版 検証 | 波形表示ツール（Python） 実装 | 波形表示ツール（Python） 検証 | 判定 |
|---|---|---|---|---|---|---|---|---|
| REQ-ARCH-01 | **SPEC-ARCH-001** ハードウェアへのアクセスは HAL インタフェース（PWM 電圧指令・電流計測・ゲート遮断など）経由に限る | [HalInverter](../../embedded-inverter-blueprint-c/layers/03_hal/include/hal_inverter.h)<br>[HalVectorInverter](../../embedded-inverter-blueprint-c/layers/03_hal/include/hal_inverter.h)<br>[sim_motor_as_hal](../../embedded-inverter-blueprint-c/layers/04_driver/sim/include/sim_motor.h)<br>[sim_pmsm_as_hal](../../embedded-inverter-blueprint-c/layers/04_driver/sim/include/sim_pmsm.h) | テスト | [HalInverter](../../embedded-inverter-blueprint-rs/crates/03_hal/src/lib.rs)<br>[HalVectorInverter](../../embedded-inverter-blueprint-rs/crates/03_hal/src/lib.rs)<br>[impl HalInverter for SimMotor](../../embedded-inverter-blueprint-rs/crates/04_driver_sim/src/lib.rs)<br>[impl HalVectorInverter for SimPmsm](../../embedded-inverter-blueprint-rs/crates/04_driver_sim/src/pmsm.rs) | テスト | 対象外 | 対象外 | ✅ |
| REQ-ARCH-02 | **SPEC-ARCH-002** 層の依存方向を app → middleware、app → hal、driver → hal に限り、違反はビルドエラーにする | [CMakeLists.txt](../../embedded-inverter-blueprint-c/CMakeLists.txt) | レビュー・確認 | [Cargo.toml](../../embedded-inverter-blueprint-rs/Cargo.toml) | レビュー・確認 | 対象外 | 対象外 | ✅ |
| REQ-ARCH-02 | **SPEC-ARCH-003** 上位 3 層（app・middleware・hal）は OS・標準ライブラリに依存しない（C は <stdbool.h> のみ、Rust は no_std） | — | [check_layer_includes.cmake](../../embedded-inverter-blueprint-c/cmake/check_layer_includes.cmake) | [01_app (crate)](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs)<br>[02_middleware (crate)](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs)<br>[03_hal (crate)](../../embedded-inverter-blueprint-rs/crates/03_hal/src/lib.rs) | [just nostd](../../embedded-inverter-blueprint-rs/justfile) | 対象外 | 対象外 | ✅ |

### SIM — PC シミュレーション

| 要求 | 仕様 | C 言語版 実装 | C 言語版 検証 | Rust 版 実装 | Rust 版 検証 | 波形表示ツール（Python） 実装 | 波形表示ツール（Python） 検証 | 判定 |
|---|---|---|---|---|---|---|---|---|
| REQ-SIM-01 | **SPEC-SIM-001** 模擬モータを RL 一次遅れ回路とし、i ← i + dt × (V − R·i) / L で積分する。ゲート遮断中は V = 0 とする | [sim_motor_step](../../embedded-inverter-blueprint-c/layers/04_driver/sim/include/sim_motor.h)<br>[sim_set_pwm_voltage](../../embedded-inverter-blueprint-c/layers/04_driver/sim/src/sim_motor.c)<br>[sim_gate_shutdown](../../embedded-inverter-blueprint-c/layers/04_driver/sim/src/sim_motor.c) | [ST-02](../../embedded-inverter-blueprint-c/tests/test_sim_scenario.cpp)<br>[ST-03](../../embedded-inverter-blueprint-c/tests/test_sim_scenario.cpp)<br>[ST-04](../../embedded-inverter-blueprint-c/tests/test_sim_scenario.cpp)<br>[ST-06](../../embedded-inverter-blueprint-c/tests/test_sim_scenario.cpp) | [SimMotor::step](../../embedded-inverter-blueprint-rs/crates/04_driver_sim/src/lib.rs)<br>[SimMotor::gate_shutdown](../../embedded-inverter-blueprint-rs/crates/04_driver_sim/src/lib.rs) | [UT-DRV-01](../../embedded-inverter-blueprint-rs/crates/04_driver_sim/src/lib.rs)<br>[UT-DRV-02](../../embedded-inverter-blueprint-rs/crates/04_driver_sim/src/lib.rs)<br>[ST-02](../../embedded-inverter-blueprint-rs/crates/app_main/tests/scenario.rs)<br>[ST-03](../../embedded-inverter-blueprint-rs/crates/app_main/tests/scenario.rs)<br>[ST-04](../../embedded-inverter-blueprint-rs/crates/app_main/tests/scenario.rs)<br>[ST-06](../../embedded-inverter-blueprint-rs/crates/app_main/tests/scenario.rs) | 対象外 | 対象外 | ✅ |
| REQ-SIM-01 | **SPEC-SIM-002** 標準シナリオは制御周期 0.01 s で 0〜2.5 s（251 周期）とし、0.1 s に 50 Hz の運転指令、1.5 s に負荷抵抗を 5 Ω に変更する | [load_scenario](../../embedded-inverter-blueprint-c/app_main/main.c)<br>[main](../../embedded-inverter-blueprint-c/app_main/main.c)<br>[sim_motor_set_resistance](../../embedded-inverter-blueprint-c/layers/04_driver/sim/include/sim_motor.h) | [ST-01](../../embedded-inverter-blueprint-c/tests/test_sim_scenario.cpp)<br>[ST-02](../../embedded-inverter-blueprint-c/tests/test_sim_scenario.cpp)<br>[ST-04](../../embedded-inverter-blueprint-c/tests/test_sim_scenario.cpp)<br>[ST-06](../../embedded-inverter-blueprint-c/tests/test_sim_scenario.cpp) | [SimMotor::set_resistance](../../embedded-inverter-blueprint-rs/crates/04_driver_sim/src/lib.rs)<br>[load_scenario](../../embedded-inverter-blueprint-rs/crates/app_main/src/main.rs)<br>[run](../../embedded-inverter-blueprint-rs/crates/app_main/src/main.rs) | [UT-DRV-03](../../embedded-inverter-blueprint-rs/crates/04_driver_sim/src/lib.rs)<br>[ST-01](../../embedded-inverter-blueprint-rs/crates/app_main/tests/scenario.rs)<br>[ST-02](../../embedded-inverter-blueprint-rs/crates/app_main/tests/scenario.rs)<br>[ST-04](../../embedded-inverter-blueprint-rs/crates/app_main/tests/scenario.rs)<br>[ST-06](../../embedded-inverter-blueprint-rs/crates/app_main/tests/scenario.rs)<br>[just parity](../../embedded-inverter-blueprint-rs/justfile) | 対象外 | 対象外 | ✅ |
| REQ-SIM-02 | **SPEC-SIM-003** 結果を CSV（time_s,state,freq_hz,voltage_v,current_a）で標準出力に出す。時刻・周波数・電圧は小数 2 桁、電流は小数 3 桁とする | [main](../../embedded-inverter-blueprint-c/app_main/main.c) | [ST-01](../../embedded-inverter-blueprint-c/tests/test_sim_scenario.cpp) | [Target::run_row](../../embedded-inverter-blueprint-rs/crates/app_main/src/main.rs)<br>[run](../../embedded-inverter-blueprint-rs/crates/app_main/src/main.rs) | [ST-01](../../embedded-inverter-blueprint-rs/crates/app_main/tests/scenario.rs)<br>[just parity](../../embedded-inverter-blueprint-rs/justfile) | 対象外 | 対象外 | ✅ |
| REQ-SIM-02 | **SPEC-SIM-004** C 版と Rust 版の CSV は、同じシナリオでバイト単位で一致する | — | テスト | — | [just parity](../../embedded-inverter-blueprint-rs/justfile) | 対象外 | 対象外 | ✅ |
| REQ-SIM-03 | **SPEC-SIM-005** 起動オプション --realtime を付けると、制御周期ごとに実時間に合わせて SPEC-SIM-003 の CSV を 1 行ずつ出力し、行ごとに flush する。オプションなしの動作と出力は今までどおりとする（SPEC-SIM-004 を保つ） | [main](../../embedded-inverter-blueprint-c/app_main/main.c) | [UT-OPT-01](../../embedded-inverter-blueprint-c/tests/test_sim_options.cpp)<br>[UT-OPT-02](../../embedded-inverter-blueprint-c/tests/test_sim_options.cpp)<br>[UT-OPT-05](../../embedded-inverter-blueprint-c/tests/test_sim_options.cpp)<br>[UT-OPT-07](../../embedded-inverter-blueprint-c/tests/test_sim_options.cpp)<br>[ST-RT-01](../../embedded-inverter-blueprint-c/tests/test_sim_realtime.cpp)<br>[ST-RT-02](../../embedded-inverter-blueprint-c/tests/test_sim_realtime.cpp) | [run](../../embedded-inverter-blueprint-rs/crates/app_main/src/main.rs)<br>[parse](../../embedded-inverter-blueprint-rs/crates/app_main/src/options.rs) | [UT-OPT-01](../../embedded-inverter-blueprint-rs/crates/app_main/src/options.rs)<br>[UT-OPT-02](../../embedded-inverter-blueprint-rs/crates/app_main/src/options.rs)<br>[UT-OPT-05](../../embedded-inverter-blueprint-rs/crates/app_main/src/options.rs)<br>[UT-OPT-07](../../embedded-inverter-blueprint-rs/crates/app_main/src/options.rs)<br>[ST-RT-01](../../embedded-inverter-blueprint-rs/crates/app_main/tests/realtime.rs)<br>[ST-RT-02](../../embedded-inverter-blueprint-rs/crates/app_main/tests/realtime.rs) | 対象外 | 対象外 | ✅ |
| REQ-SIM-03 | **SPEC-SIM-006** 実時間モードの実行時間を --duration で指定できる。既定は sim_duration_s とし、0 なら quit の指令まで動き続ける | [main](../../embedded-inverter-blueprint-c/app_main/main.c) | [UT-OPT-01](../../embedded-inverter-blueprint-c/tests/test_sim_options.cpp)<br>[UT-OPT-02](../../embedded-inverter-blueprint-c/tests/test_sim_options.cpp)<br>[UT-OPT-03](../../embedded-inverter-blueprint-c/tests/test_sim_options.cpp)<br>[UT-OPT-04](../../embedded-inverter-blueprint-c/tests/test_sim_options.cpp)<br>[UT-OPT-06](../../embedded-inverter-blueprint-c/tests/test_sim_options.cpp)<br>[ST-RT-01](../../embedded-inverter-blueprint-c/tests/test_sim_realtime.cpp)<br>[ST-RT-03](../../embedded-inverter-blueprint-c/tests/test_sim_realtime.cpp) | [run](../../embedded-inverter-blueprint-rs/crates/app_main/src/main.rs)<br>[SimOptions::last_step](../../embedded-inverter-blueprint-rs/crates/app_main/src/options.rs)<br>[parse](../../embedded-inverter-blueprint-rs/crates/app_main/src/options.rs) | [UT-OPT-01](../../embedded-inverter-blueprint-rs/crates/app_main/src/options.rs)<br>[UT-OPT-02](../../embedded-inverter-blueprint-rs/crates/app_main/src/options.rs)<br>[UT-OPT-03](../../embedded-inverter-blueprint-rs/crates/app_main/src/options.rs)<br>[UT-OPT-04](../../embedded-inverter-blueprint-rs/crates/app_main/src/options.rs)<br>[UT-OPT-06](../../embedded-inverter-blueprint-rs/crates/app_main/src/options.rs)<br>[ST-RT-01](../../embedded-inverter-blueprint-rs/crates/app_main/tests/realtime.rs)<br>[ST-RT-03](../../embedded-inverter-blueprint-rs/crates/app_main/tests/realtime.rs) | 対象外 | 対象外 | ✅ |
| REQ-SIM-04 | **SPEC-SIM-007** 実時間モードでは標準入力から 1 行 1 指令を受け付ける（run <周波数 Hz> / stop / reset / load <抵抗 Ω> / quit）。指令は次の制御周期の始めに反映する。形式の違う指令は無視し、理由を標準エラーに出す | [apply_one](../../embedded-inverter-blueprint-c/app_main/main.c)<br>[apply_commands](../../embedded-inverter-blueprint-c/app_main/main.c)<br>[main](../../embedded-inverter-blueprint-c/app_main/main.c) | [UT-SCMD-01](../../embedded-inverter-blueprint-c/tests/test_sim_command.cpp)<br>[UT-SCMD-02](../../embedded-inverter-blueprint-c/tests/test_sim_command.cpp)<br>[UT-SCMD-03](../../embedded-inverter-blueprint-c/tests/test_sim_command.cpp)<br>[UT-SCMD-04](../../embedded-inverter-blueprint-c/tests/test_sim_command.cpp)<br>[UT-SCMD-10](../../embedded-inverter-blueprint-c/tests/test_sim_command.cpp)<br>[UT-OPT-08](../../embedded-inverter-blueprint-c/tests/test_sim_options.cpp)<br>[UT-OPT-09](../../embedded-inverter-blueprint-c/tests/test_sim_options.cpp)<br>[ST-RT-04](../../embedded-inverter-blueprint-c/tests/test_sim_realtime.cpp)<br>[ST-RT-06](../../embedded-inverter-blueprint-c/tests/test_sim_realtime.cpp) | [apply](../../embedded-inverter-blueprint-rs/crates/app_main/src/command.rs)<br>[apply_vec](../../embedded-inverter-blueprint-rs/crates/app_main/src/command.rs)<br>[Script::next](../../embedded-inverter-blueprint-rs/crates/app_main/src/command.rs)<br>[Target::apply](../../embedded-inverter-blueprint-rs/crates/app_main/src/main.rs)<br>[spawn_stdin_reader](../../embedded-inverter-blueprint-rs/crates/app_main/src/main.rs)<br>[apply_commands](../../embedded-inverter-blueprint-rs/crates/app_main/src/main.rs)<br>[run](../../embedded-inverter-blueprint-rs/crates/app_main/src/main.rs)<br>[parse](../../embedded-inverter-blueprint-rs/crates/app_main/src/options.rs)<br>[parse_command](../../embedded-inverter-blueprint-rs/crates/command/src/lib.rs) | [UT-SCMD-04](../../embedded-inverter-blueprint-rs/crates/app_main/src/command.rs)<br>[UT-SCMD-10](../../embedded-inverter-blueprint-rs/crates/app_main/src/command.rs)<br>[UT-OPT-08](../../embedded-inverter-blueprint-rs/crates/app_main/src/options.rs)<br>[UT-OPT-09](../../embedded-inverter-blueprint-rs/crates/app_main/src/options.rs)<br>[ST-RT-04](../../embedded-inverter-blueprint-rs/crates/app_main/tests/realtime.rs)<br>[ST-RT-06](../../embedded-inverter-blueprint-rs/crates/app_main/tests/realtime.rs)<br>[UT-SCMD-01](../../embedded-inverter-blueprint-rs/crates/command/src/lib.rs)<br>[UT-SCMD-02](../../embedded-inverter-blueprint-rs/crates/command/src/lib.rs)<br>[UT-SCMD-03](../../embedded-inverter-blueprint-rs/crates/command/src/lib.rs) | 対象外 | 対象外 | ✅ |
| REQ-SIM-04 | **SPEC-SIM-008** 指令の形式と反映のタイミングは C 版と Rust 版で同じとし、同じ指令列に対して同じ CSV を出す | [load_scenario](../../embedded-inverter-blueprint-c/app_main/main.c) | [UT-SCMD-01](../../embedded-inverter-blueprint-c/tests/test_sim_command.cpp)<br>[UT-SCMD-05](../../embedded-inverter-blueprint-c/tests/test_sim_command.cpp)<br>[UT-SCMD-06](../../embedded-inverter-blueprint-c/tests/test_sim_command.cpp)<br>[UT-SCMD-07](../../embedded-inverter-blueprint-c/tests/test_sim_command.cpp)<br>[UT-OPT-08](../../embedded-inverter-blueprint-c/tests/test_sim_options.cpp)<br>[ST-RT-05](../../embedded-inverter-blueprint-c/tests/test_sim_realtime.cpp)<br>[ST-RT-06](../../embedded-inverter-blueprint-c/tests/test_sim_realtime.cpp) | [Script::next](../../embedded-inverter-blueprint-rs/crates/app_main/src/command.rs)<br>[load_script](../../embedded-inverter-blueprint-rs/crates/app_main/src/command.rs)<br>[load_scenario](../../embedded-inverter-blueprint-rs/crates/app_main/src/main.rs)<br>[parse](../../embedded-inverter-blueprint-rs/crates/app_main/src/options.rs)<br>[parse_command](../../embedded-inverter-blueprint-rs/crates/command/src/lib.rs) | [UT-SCMD-05](../../embedded-inverter-blueprint-rs/crates/app_main/src/command.rs)<br>[UT-SCMD-06](../../embedded-inverter-blueprint-rs/crates/app_main/src/command.rs)<br>[UT-SCMD-07](../../embedded-inverter-blueprint-rs/crates/app_main/src/command.rs)<br>[UT-OPT-08](../../embedded-inverter-blueprint-rs/crates/app_main/src/options.rs)<br>[ST-RT-05](../../embedded-inverter-blueprint-rs/crates/app_main/tests/realtime.rs)<br>[ST-RT-06](../../embedded-inverter-blueprint-rs/crates/app_main/tests/realtime.rs)<br>[UT-SCMD-01](../../embedded-inverter-blueprint-rs/crates/command/src/lib.rs)<br>[just parity](../../embedded-inverter-blueprint-rs/justfile) | 対象外 | 対象外 | ✅ |

### TOOL — リアルタイム波形表示ツール

| 要求 | 仕様 | C 言語版 実装 | C 言語版 検証 | Rust 版 実装 | Rust 版 検証 | 波形表示ツール（Python） 実装 | 波形表示ツール（Python） 検証 | 判定 |
|---|---|---|---|---|---|---|---|---|
| REQ-TOOL-01-01 | **SPEC-TOOL-001** 出力周波数 [Hz]・出力電圧 [V]・出力電流 [A] を縦に並べた 3 つのグラフに共通の時間軸で描き、状態（STOP / RUN / FAULT）は各グラフの背景の帯として色分けする | 対象外 | 対象外 | 対象外 | 対象外 | [to_series](../../tools/waveform-viewer/src/waveform_viewer/display.py)<br>[state_segments](../../tools/waveform-viewer/src/waveform_viewer/display.py)<br>[WaveformWindow](../../tools/waveform-viewer/src/waveform_viewer/gui.py) | [UT-DSP-01](../../tools/waveform-viewer/tests/test_display.py)<br>[UT-GUI-01](../../tools/waveform-viewer/tests/test_gui.py)<br>[UT-GUI-06](../../tools/waveform-viewer/tests/test_gui.py) | ✅ |
| REQ-TOOL-01-01 | **SPEC-TOOL-002** tool_sample_period_s 周期のサンプルを取りこぼさずに受け取り、tool_redraw_period_s 以下の周期で再描画する。受信から表示までの遅れは tool_latency_max_s 以下とする | 対象外 | 対象外 | 対象外 | 対象外 | [WaveformWindow](../../tools/waveform-viewer/src/waveform_viewer/gui.py) | [UT-DSP-10](../../tools/waveform-viewer/tests/test_display.py)<br>[UT-GUI-01](../../tools/waveform-viewer/tests/test_gui.py)<br>[UT-GUI-05](../../tools/waveform-viewer/tests/test_gui.py) | ✅ |
| REQ-TOOL-01-02 | **SPEC-TOOL-003** 表示する時間幅を tool_display_window_s の範囲で変えられ、最新の時刻に合わせて時間軸が流れる | 対象外 | 対象外 | 対象外 | 対象外 | [DisplayController](../../tools/waveform-viewer/src/waveform_viewer/display.py)<br>[WaveformWindow](../../tools/waveform-viewer/src/waveform_viewer/gui.py) | [UT-DSP-02](../../tools/waveform-viewer/tests/test_display.py)<br>[UT-DSP-03](../../tools/waveform-viewer/tests/test_display.py)<br>[UT-GUI-02](../../tools/waveform-viewer/tests/test_gui.py) | ✅ |
| REQ-TOOL-01-02 | **SPEC-TOOL-004** 一時停止中は受信を続けたまま表示だけを止め、拡大・移動ができる。再開すると最新の時刻の表示に戻る | 対象外 | 対象外 | 対象外 | 対象外 | [DisplayController](../../tools/waveform-viewer/src/waveform_viewer/display.py)<br>[WaveformWindow](../../tools/waveform-viewer/src/waveform_viewer/gui.py) | [UT-DSP-04](../../tools/waveform-viewer/tests/test_display.py)<br>[UT-GUI-03](../../tools/waveform-viewer/tests/test_gui.py) | ✅ |
| REQ-TOOL-01-03 | **SPEC-TOOL-005** 状態が FAULT に変わったときをトリガとし、その前 tool_pre_trigger_s と後 tool_post_trigger_s の波形を止めて表示する。トリガの有効・無効は画面で切り替えられる | 対象外 | 対象外 | 対象外 | 対象外 | [TriggerDetector](../../tools/waveform-viewer/src/waveform_viewer/display.py)<br>[DisplayController](../../tools/waveform-viewer/src/waveform_viewer/display.py)<br>[WaveformWindow](../../tools/waveform-viewer/src/waveform_viewer/gui.py) | [UT-DSP-05](../../tools/waveform-viewer/tests/test_display.py)<br>[UT-DSP-06](../../tools/waveform-viewer/tests/test_display.py)<br>[UT-DSP-07](../../tools/waveform-viewer/tests/test_display.py)<br>[UT-DSP-08](../../tools/waveform-viewer/tests/test_display.py)<br>[UT-DSP-09](../../tools/waveform-viewer/tests/test_display.py)<br>[UT-GUI-04](../../tools/waveform-viewer/tests/test_gui.py)<br>[UT-GUI-09](../../tools/waveform-viewer/tests/test_gui.py) | ✅ |
| REQ-TOOL-02 | **SPEC-TOOL-006** データ取得を共通のインタフェース（開始・停止・サンプルの受け取り）とし、シミュレータのプロセス（標準出力）・UART（既定 tool_uart_baud）・UDP（既定ポート tool_udp_port）の 3 種類を実装する。接続先は起動オプションで選ぶ | 対象外 | 対象外 | 対象外 | 対象外 | [pyproject.toml](../../tools/waveform-viewer/pyproject.toml)<br>[make_source](../../tools/waveform-viewer/src/waveform_viewer/__main__.py)<br>[Source](../../tools/waveform-viewer/src/waveform_viewer/sources.py)<br>[ProcessSource](../../tools/waveform-viewer/src/waveform_viewer/sources.py)<br>[SerialSource](../../tools/waveform-viewer/src/waveform_viewer/sources.py)<br>[UdpSource](../../tools/waveform-viewer/src/waveform_viewer/sources.py) | [UT-ACQ-04](../../tools/waveform-viewer/tests/test_acquisition.py)<br>[UT-CLI-01](../../tools/waveform-viewer/tests/test_acquisition.py)<br>[UT-CLI-02](../../tools/waveform-viewer/tests/test_acquisition.py)<br>[UT-REC-06](../../tools/waveform-viewer/tests/test_recording.py)<br>[UT-SRC-01](../../tools/waveform-viewer/tests/test_sources.py)<br>[UT-SRC-02](../../tools/waveform-viewer/tests/test_sources.py)<br>[UT-SRC-03](../../tools/waveform-viewer/tests/test_sources.py)<br>[UT-SRC-04](../../tools/waveform-viewer/tests/test_sources.py)<br>[UT-SRC-05](../../tools/waveform-viewer/tests/test_sources.py)<br>[UT-SRC-08](../../tools/waveform-viewer/tests/test_sources.py)<br>[UT-SRC-06](../../tools/waveform-viewer/tests/test_sources.py)<br>[UT-SRC-07](../../tools/waveform-viewer/tests/test_sources.py)<br>[ST-TOOL-01](../../tools/waveform-viewer/tests/test_sources.py) | ✅ |
| REQ-TOOL-02 | **SPEC-TOOL-007** 受信した 1 行を SPEC-SIM-003 の CSV 形式としてサンプル（時刻・状態・周波数・電圧・電流）に変換する。ヘッダ行・形式の違う行・途中で切れた行は捨てて件数を数え、表示は続ける | 対象外 | 対象外 | 対象外 | 対象外 | [Acquisition](../../tools/waveform-viewer/src/waveform_viewer/acquisition.py)<br>[Sample](../../tools/waveform-viewer/src/waveform_viewer/samples.py)<br>[parse_line](../../tools/waveform-viewer/src/waveform_viewer/samples.py)<br>[LineSplitter](../../tools/waveform-viewer/src/waveform_viewer/samples.py) | [UT-ACQ-01](../../tools/waveform-viewer/tests/test_acquisition.py)<br>[UT-ACQ-03](../../tools/waveform-viewer/tests/test_acquisition.py)<br>[UT-REC-02](../../tools/waveform-viewer/tests/test_recording.py)<br>[UT-SMP-01](../../tools/waveform-viewer/tests/test_samples.py)<br>[UT-SMP-02](../../tools/waveform-viewer/tests/test_samples.py)<br>[UT-SMP-03](../../tools/waveform-viewer/tests/test_samples.py)<br>[UT-SMP-04](../../tools/waveform-viewer/tests/test_samples.py)<br>[UT-SMP-05](../../tools/waveform-viewer/tests/test_samples.py)<br>[UT-SMP-06](../../tools/waveform-viewer/tests/test_samples.py)<br>[UT-SMP-07](../../tools/waveform-viewer/tests/test_samples.py)<br>[UT-SRC-05](../../tools/waveform-viewer/tests/test_sources.py)<br>[UT-SRC-06](../../tools/waveform-viewer/tests/test_sources.py) | ✅ |
| REQ-TOOL-02 | **SPEC-TOOL-008** 取得は描画と別のスレッドで行い、サンプルを tool_buffer_length_s 分のリングバッファに入れる。描画が遅れても受信したサンプルは捨てない（バッファが一杯のときだけ古い順に捨て、その件数を表示する） | 対象外 | 対象外 | 対象外 | 対象外 | [Acquisition](../../tools/waveform-viewer/src/waveform_viewer/acquisition.py)<br>[SampleBuffer](../../tools/waveform-viewer/src/waveform_viewer/buffer.py) | [UT-ACQ-01](../../tools/waveform-viewer/tests/test_acquisition.py)<br>[UT-ACQ-02](../../tools/waveform-viewer/tests/test_acquisition.py)<br>[UT-ACQ-04](../../tools/waveform-viewer/tests/test_acquisition.py)<br>[UT-BUF-01](../../tools/waveform-viewer/tests/test_buffer.py)<br>[UT-BUF-02](../../tools/waveform-viewer/tests/test_buffer.py)<br>[UT-BUF-03](../../tools/waveform-viewer/tests/test_buffer.py)<br>[UT-BUF-04](../../tools/waveform-viewer/tests/test_buffer.py)<br>[UT-BUF-05](../../tools/waveform-viewer/tests/test_buffer.py) | ✅ |
| REQ-TOOL-03 | **SPEC-TOOL-009** 運転（目標周波数を指定）・停止・異常リセットのボタンで、SPEC-SIM-007 の指令を接続先に送る | 対象外 | 対象外 | 対象外 | 対象外 | [Acquisition.send](../../tools/waveform-viewer/src/waveform_viewer/acquisition.py)<br>[run](../../tools/waveform-viewer/src/waveform_viewer/commands.py)<br>[stop](../../tools/waveform-viewer/src/waveform_viewer/commands.py)<br>[reset](../../tools/waveform-viewer/src/waveform_viewer/commands.py)<br>[ControlPanel](../../tools/waveform-viewer/src/waveform_viewer/gui.py)<br>[Source.send](../../tools/waveform-viewer/src/waveform_viewer/sources.py) | [UT-TCMD-01](../../tools/waveform-viewer/tests/test_commands.py)<br>[UT-TCMD-02](../../tools/waveform-viewer/tests/test_commands.py)<br>[UT-SND-01](../../tools/waveform-viewer/tests/test_commands.py)<br>[UT-SND-02](../../tools/waveform-viewer/tests/test_commands.py)<br>[UT-SND-03](../../tools/waveform-viewer/tests/test_commands.py)<br>[UT-SND-04](../../tools/waveform-viewer/tests/test_commands.py)<br>[ST-TOOL-02](../../tools/waveform-viewer/tests/test_commands.py)<br>[UT-PNL-01](../../tools/waveform-viewer/tests/test_gui.py)<br>[UT-PNL-03](../../tools/waveform-viewer/tests/test_gui.py)<br>[UT-SRC-08](../../tools/waveform-viewer/tests/test_sources.py) | ✅ |
| REQ-TOOL-03 | **SPEC-TOOL-010** 実行中にシミュレーション条件（負荷抵抗）を変える指令を送れる。実機に接続しているときは、シミュレーション条件の操作を無効にする | 対象外 | 対象外 | 対象外 | 対象外 | [load](../../tools/waveform-viewer/src/waveform_viewer/commands.py)<br>[ControlPanel](../../tools/waveform-viewer/src/waveform_viewer/gui.py) | [UT-TCMD-01](../../tools/waveform-viewer/tests/test_commands.py)<br>[UT-TCMD-02](../../tools/waveform-viewer/tests/test_commands.py)<br>[UT-TCMD-03](../../tools/waveform-viewer/tests/test_commands.py)<br>[ST-TOOL-02](../../tools/waveform-viewer/tests/test_commands.py)<br>[UT-PNL-01](../../tools/waveform-viewer/tests/test_gui.py)<br>[UT-PNL-02](../../tools/waveform-viewer/tests/test_gui.py)<br>[UT-REC-05](../../tools/waveform-viewer/tests/test_recording.py) | ✅ |
| REQ-TOOL-04 | **SPEC-TOOL-011** 表示中のデータを SPEC-SIM-003 と同じ CSV 形式で保存できる。保存した CSV や sim_inv の出力を読み込み、同じ画面で再生できる。再生の速さは実時間の倍率で選べ、0 なら一度に読み込む | 対象外 | 対象外 | 対象外 | 対象外 | [make_source](../../tools/waveform-viewer/src/waveform_viewer/__main__.py)<br>[DisplayController.show_all](../../tools/waveform-viewer/src/waveform_viewer/display.py)<br>[DisplayController.reset](../../tools/waveform-viewer/src/waveform_viewer/display.py)<br>[WaveformWindow](../../tools/waveform-viewer/src/waveform_viewer/gui.py)<br>[WaveformWindow.save_csv](../../tools/waveform-viewer/src/waveform_viewer/gui.py)<br>[WaveformWindow.open_recording](../../tools/waveform-viewer/src/waveform_viewer/gui.py)<br>[save_csv](../../tools/waveform-viewer/src/waveform_viewer/recording.py)<br>[FileSource](../../tools/waveform-viewer/src/waveform_viewer/recording.py) | [UT-DSP-11](../../tools/waveform-viewer/tests/test_display.py)<br>[UT-GUI-07](../../tools/waveform-viewer/tests/test_gui.py)<br>[UT-GUI-09](../../tools/waveform-viewer/tests/test_gui.py)<br>[UT-REC-01](../../tools/waveform-viewer/tests/test_recording.py)<br>[UT-REC-02](../../tools/waveform-viewer/tests/test_recording.py)<br>[UT-REC-03](../../tools/waveform-viewer/tests/test_recording.py)<br>[UT-REC-04](../../tools/waveform-viewer/tests/test_recording.py)<br>[UT-REC-05](../../tools/waveform-viewer/tests/test_recording.py)<br>[UT-REC-06](../../tools/waveform-viewer/tests/test_recording.py)<br>[ST-TOOL-03](../../tools/waveform-viewer/tests/test_recording.py) | ✅ |
| REQ-TOOL-04 | **SPEC-TOOL-012** 表示中の画面を PNG で保存できる | 対象外 | 対象外 | 対象外 | 対象外 | [WaveformWindow](../../tools/waveform-viewer/src/waveform_viewer/gui.py)<br>[WaveformWindow.save_png](../../tools/waveform-viewer/src/waveform_viewer/gui.py) | [UT-GUI-08](../../tools/waveform-viewer/tests/test_gui.py) | ✅ |
| REQ-TOOL-05 | **SPEC-TOOL-013** uv で依存を管理し、uv run の 1 コマンドで起動できる。Windows と Linux（WSL）で動く | 対象外 | 対象外 | 対象外 | 対象外 | [pyproject.toml](../../tools/waveform-viewer/pyproject.toml)<br>[main](../../tools/waveform-viewer/src/waveform_viewer/__main__.py) | [UT-CLI-03](../../tools/waveform-viewer/tests/test_acquisition.py)<br>デモ | ✅ |
| REQ-TOOL-05 | **SPEC-TOOL-014** GUI 以外（変換・受信・バッファ）を pytest で検査し、行カバレッジを tool_test_coverage_min 以上とする。CI で ruff と pytest を実行する | 対象外 | 対象外 | 対象外 | 対象外 | [pyproject.toml](../../tools/waveform-viewer/pyproject.toml) | 解析 | ✅ |

### HW — 実機ドライバ（STM32）

| 要求 | 仕様 | C 言語版 実装 | C 言語版 検証 | Rust 版 実装 | Rust 版 検証 | 波形表示ツール（Python） 実装 | 波形表示ツール（Python） 検証 | 判定 |
|---|---|---|---|---|---|---|---|---|
| REQ-HW-01 | **SPEC-HW-001** app・middleware・hal を変更せずに、実機ドライバと組み合わせて Cortex-M4F 向けにビルドできる | [CMakeLists.txt](../../embedded-inverter-blueprint-c/CMakeLists.txt)<br>[stm32_inverter_as_hal](../../embedded-inverter-blueprint-c/layers/04_driver/stm32/include/stm32_inverter.h) | [UT-STM-14](../../embedded-inverter-blueprint-c/tests/test_stm32_inverter.cpp)<br>テスト | [Cargo.toml](../../embedded-inverter-blueprint-rs/crates/04_driver_stm32/Cargo.toml)<br>[impl HalInverter for Stm32Inverter](../../embedded-inverter-blueprint-rs/crates/04_driver_stm32/src/lib.rs) | [UT-STM-12](../../embedded-inverter-blueprint-rs/crates/04_driver_stm32/src/tests.rs)<br>[just stm32](../../embedded-inverter-blueprint-rs/justfile)<br>テスト | 対象外 | 対象外 | ✅ |
| REQ-HW-01 | **SPEC-HW-002** 指令された線間電圧（実効値）と周波数の三相正弦波（U → V → W の順に 120° ずつ遅れる）を PWM で出力する | [stm32_inverter_on_pwm_update](../../embedded-inverter-blueprint-c/layers/04_driver/stm32/include/stm32_inverter.h)<br>[stm32_pwm_calc_duty](../../embedded-inverter-blueprint-c/layers/04_driver/stm32/include/stm32_pwm_calc.h)<br>[duty_to_count](../../embedded-inverter-blueprint-c/layers/04_driver/stm32/src/stm32_inverter.c)<br>[write_zero_voltage](../../embedded-inverter-blueprint-c/layers/04_driver/stm32/src/stm32_inverter.c)<br>[hal_set_pwm_voltage](../../embedded-inverter-blueprint-c/layers/04_driver/stm32/src/stm32_inverter.c) | [UT-STM-01](../../embedded-inverter-blueprint-c/tests/test_stm32_inverter.cpp)<br>[UT-STM-08](../../embedded-inverter-blueprint-c/tests/test_stm32_inverter.cpp) | [duty](../../embedded-inverter-blueprint-rs/crates/04_driver_stm32/src/calc.rs)<br>[on_pwm_update](../../embedded-inverter-blueprint-rs/crates/04_driver_stm32/src/lib.rs)<br>[write_duty](../../embedded-inverter-blueprint-rs/crates/04_driver_stm32/src/lib.rs)<br>[set_pwm_voltage](../../embedded-inverter-blueprint-rs/crates/04_driver_stm32/src/lib.rs) | [UT-STM-01](../../embedded-inverter-blueprint-rs/crates/04_driver_stm32/src/calc.rs)<br>[UT-STM-05](../../embedded-inverter-blueprint-rs/crates/04_driver_stm32/src/tests.rs) | 対象外 | 対象外 | ✅ |
| REQ-HW-01 | **SPEC-HW-003** 中央揃えの相補 PWM とし、設定したキャリア周波数で動かして、デューティ比をキャリア 1 周期に 1 回更新する | [stm32_inverter_init](../../embedded-inverter-blueprint-c/layers/04_driver/stm32/include/stm32_inverter.h)<br>[stm32_inverter_on_pwm_update](../../embedded-inverter-blueprint-c/layers/04_driver/stm32/include/stm32_inverter.h)<br>[calc_period](../../embedded-inverter-blueprint-c/layers/04_driver/stm32/src/stm32_inverter.c)<br>[start_timer](../../embedded-inverter-blueprint-c/layers/04_driver/stm32/src/stm32_inverter.c) | [UT-STM-05](../../embedded-inverter-blueprint-c/tests/test_stm32_inverter.cpp)<br>[UT-STM-08](../../embedded-inverter-blueprint-c/tests/test_stm32_inverter.cpp) | [TIM1_UP_TIM16](../../embedded-inverter-blueprint-rs/crates/firmware/src/main.rs)<br>[start](../../embedded-inverter-blueprint-rs/crates/firmware/src/tim1.rs) | テスト | 対象外 | 対象外 | ✅ |
| REQ-HW-01 | **SPEC-HW-004** 上下アームの切り替えにデッドタイムを入れる。設定できる値の刻みに合わないときは、指定より長い側に丸める | [stm32_pwm_calc_dead_time](../../embedded-inverter-blueprint-c/layers/04_driver/stm32/include/stm32_pwm_calc.h)<br>[start_timer](../../embedded-inverter-blueprint-c/layers/04_driver/stm32/src/stm32_inverter.c) | [UT-STM-03](../../embedded-inverter-blueprint-c/tests/test_stm32_inverter.cpp)<br>[UT-STM-05](../../embedded-inverter-blueprint-c/tests/test_stm32_inverter.cpp) | [dead_time_code](../../embedded-inverter-blueprint-rs/crates/04_driver_stm32/src/calc.rs)<br>[start](../../embedded-inverter-blueprint-rs/crates/firmware/src/tim1.rs) | [UT-STM-15](../../embedded-inverter-blueprint-rs/crates/04_driver_stm32/src/calc.rs) | 対象外 | 対象外 | ✅ |
| REQ-HW-01 | **SPEC-HW-005** デューティ比は 1 − max_duty 以上、max_duty 以下に制限する | [stm32_pwm_calc_duty](../../embedded-inverter-blueprint-c/layers/04_driver/stm32/include/stm32_pwm_calc.h)<br>[clamp_duty](../../embedded-inverter-blueprint-c/layers/04_driver/stm32/src/stm32_pwm_calc.c) | [UT-STM-02](../../embedded-inverter-blueprint-c/tests/test_stm32_inverter.cpp) | [duty](../../embedded-inverter-blueprint-rs/crates/04_driver_stm32/src/calc.rs) | [UT-STM-02](../../embedded-inverter-blueprint-rs/crates/04_driver_stm32/src/calc.rs) | 対象外 | 対象外 | ✅ |
| REQ-HW-01 | **SPEC-HW-012** 出力周波数の指令は、電圧の指令とは別に受け取る。周波数の指令が 0 Hz の間は、電圧の指令があっても出力を 0 V とする | 対象外 | 対象外 | [set_frequency](../../embedded-inverter-blueprint-rs/crates/04_driver_stm32/src/lib.rs)<br>[on_pwm_update](../../embedded-inverter-blueprint-rs/crates/04_driver_stm32/src/lib.rs) | [UT-STM-06](../../embedded-inverter-blueprint-rs/crates/04_driver_stm32/src/tests.rs) | 対象外 | 対象外 | ✅ |
| REQ-HW-02 | **SPEC-HW-006** U・V 相の電流を、キャリア 1 周期に 1 回、PWM に同期して AD 変換する | [stm32_inverter_init](../../embedded-inverter-blueprint-c/layers/04_driver/stm32/include/stm32_inverter.h)<br>[start_timer](../../embedded-inverter-blueprint-c/layers/04_driver/stm32/src/stm32_inverter.c)<br>[start_adc](../../embedded-inverter-blueprint-c/layers/04_driver/stm32/src/stm32_inverter.c) | [UT-STM-06](../../embedded-inverter-blueprint-c/tests/test_stm32_inverter.cpp) | [InjectedAdc::read_counts](../../embedded-inverter-blueprint-rs/crates/firmware/src/adc.rs)<br>[start](../../embedded-inverter-blueprint-rs/crates/firmware/src/adc.rs) | テスト | 対象外 | 対象外 | ✅ |
| REQ-HW-02 | **SPEC-HW-007** 電流の計測値は、三相（W 相は U・V 相から計算）のうち絶対値が最大の相の電流 [A]（符号付き）とする | [stm32_pwm_calc_peak_current](../../embedded-inverter-blueprint-c/layers/04_driver/stm32/include/stm32_pwm_calc.h)<br>[hal_read_current_a](../../embedded-inverter-blueprint-c/layers/04_driver/stm32/src/stm32_inverter.c) | [UT-STM-04](../../embedded-inverter-blueprint-c/tests/test_stm32_inverter.cpp)<br>[UT-STM-10](../../embedded-inverter-blueprint-c/tests/test_stm32_inverter.cpp) | [peak_current](../../embedded-inverter-blueprint-rs/crates/04_driver_stm32/src/calc.rs)<br>[read_current_a](../../embedded-inverter-blueprint-rs/crates/04_driver_stm32/src/lib.rs) | [UT-STM-03](../../embedded-inverter-blueprint-rs/crates/04_driver_stm32/src/calc.rs)<br>[UT-STM-08](../../embedded-inverter-blueprint-rs/crates/04_driver_stm32/src/tests.rs) | 対象外 | 対象外 | ✅ |
| REQ-HW-03 | **SPEC-HW-008** ゲート遮断の指示を受けたら、その呼び出しの中で全相の上下アームをオフにし、次の電圧指令まで保つ | [hal_set_pwm_voltage](../../embedded-inverter-blueprint-c/layers/04_driver/stm32/src/stm32_inverter.c)<br>[hal_gate_shutdown](../../embedded-inverter-blueprint-c/layers/04_driver/stm32/src/stm32_inverter.c) | [UT-STM-09](../../embedded-inverter-blueprint-c/tests/test_stm32_inverter.cpp)<br>[UT-STM-14](../../embedded-inverter-blueprint-c/tests/test_stm32_inverter.cpp) | [set_pwm_voltage](../../embedded-inverter-blueprint-rs/crates/04_driver_stm32/src/lib.rs)<br>[gate_shutdown](../../embedded-inverter-blueprint-rs/crates/04_driver_stm32/src/lib.rs)<br>[shutdown](../../embedded-inverter-blueprint-rs/crates/firmware/src/tim1.rs) | [UT-STM-07](../../embedded-inverter-blueprint-rs/crates/04_driver_stm32/src/tests.rs)<br>[UT-STM-12](../../embedded-inverter-blueprint-rs/crates/04_driver_stm32/src/tests.rs) | 対象外 | 対象外 | ✅ |
| REQ-HW-03 | **SPEC-HW-009** 初期化が終わっても、最初の電圧指令を受けるまでは全相の上下アームをオフにしておく | [stm32_inverter_init](../../embedded-inverter-blueprint-c/layers/04_driver/stm32/include/stm32_inverter.h)<br>[start_timer](../../embedded-inverter-blueprint-c/layers/04_driver/stm32/src/stm32_inverter.c) | [UT-STM-07](../../embedded-inverter-blueprint-c/tests/test_stm32_inverter.cpp) | [new](../../embedded-inverter-blueprint-rs/crates/04_driver_stm32/src/lib.rs)<br>[start](../../embedded-inverter-blueprint-rs/crates/firmware/src/tim1.rs) | [UT-STM-04](../../embedded-inverter-blueprint-rs/crates/04_driver_stm32/src/tests.rs) | 対象外 | 対象外 | ✅ |
| REQ-HW-03 | **SPEC-HW-010** 設定が範囲外のとき、または ADC が 1 ms 以内に応答しないときは初期化を失敗とし、ゲートを遮断したままにする | [stm32_inverter_init](../../embedded-inverter-blueprint-c/layers/04_driver/stm32/include/stm32_inverter.h)<br>[wait_bits](../../embedded-inverter-blueprint-c/layers/04_driver/stm32/src/stm32_inverter.c)<br>[is_valid_config](../../embedded-inverter-blueprint-c/layers/04_driver/stm32/src/stm32_inverter.c)<br>[start_adc](../../embedded-inverter-blueprint-c/layers/04_driver/stm32/src/stm32_inverter.c) | [UT-STM-11](../../embedded-inverter-blueprint-c/tests/test_stm32_inverter.cpp)<br>[UT-STM-12](../../embedded-inverter-blueprint-c/tests/test_stm32_inverter.cpp) | 対象外 | 対象外 | 対象外 | 対象外 | ✅ |
| REQ-HW-03 | **SPEC-HW-011** 電圧指令・周波数指令が負・無限大・NaN のとき、または周波数がキャリア周波数の半分を超えるときは、出力を 0 V とする | [hal_set_pwm_voltage](../../embedded-inverter-blueprint-c/layers/04_driver/stm32/src/stm32_inverter.c) | [UT-STM-13](../../embedded-inverter-blueprint-c/tests/test_stm32_inverter.cpp) | [set_frequency](../../embedded-inverter-blueprint-rs/crates/04_driver_stm32/src/lib.rs)<br>[set_pwm_voltage](../../embedded-inverter-blueprint-rs/crates/04_driver_stm32/src/lib.rs) | [UT-STM-09](../../embedded-inverter-blueprint-rs/crates/04_driver_stm32/src/tests.rs) | 対象外 | 対象外 | ✅ |
| REQ-HW-03 | **SPEC-HW-013** 設定が範囲外のとき、または周辺回路の操作か最初の電流計測に失敗したときは初期化を失敗とし、ゲートを遮断したままにする | 対象外 | 対象外 | [Config::is_valid](../../embedded-inverter-blueprint-rs/crates/04_driver_stm32/src/lib.rs)<br>[new](../../embedded-inverter-blueprint-rs/crates/04_driver_stm32/src/lib.rs)<br>[start](../../embedded-inverter-blueprint-rs/crates/firmware/src/adc.rs) | [UT-STM-10](../../embedded-inverter-blueprint-rs/crates/04_driver_stm32/src/tests.rs) | 対象外 | 対象外 | ✅ |
| REQ-HW-03 | **SPEC-HW-014** 運転中に電流計測に失敗したとき（前の制御周期から AD 変換が 1 回も終わっていないときを含む）は、 電流の計測値を無限大とし、過電流保護で停止させる | [hal_read_current_a](../../embedded-inverter-blueprint-c/layers/04_driver/stm32/src/stm32_inverter.c) | [UT-STM-17](../../embedded-inverter-blueprint-c/tests/test_stm32_inverter.cpp)<br>テスト | [read_current_a](../../embedded-inverter-blueprint-rs/crates/04_driver_stm32/src/lib.rs)<br>[InjectedAdc::read_counts](../../embedded-inverter-blueprint-rs/crates/firmware/src/adc.rs) | [UT-STM-11](../../embedded-inverter-blueprint-rs/crates/04_driver_stm32/src/tests.rs)<br>テスト | 対象外 | 対象外 | ✅ |
| REQ-HW-03 | **SPEC-HW-017** PWM またはゲートの操作に失敗したときはゲートの遮断を指示し、以後は初期化し直すまでゲートを有効にせず、電流の計測値を無限大とする | 対象外 | 対象外 | [on_pwm_update](../../embedded-inverter-blueprint-rs/crates/04_driver_stm32/src/lib.rs)<br>[set_pwm_voltage](../../embedded-inverter-blueprint-rs/crates/04_driver_stm32/src/lib.rs)<br>[read_current_a](../../embedded-inverter-blueprint-rs/crates/04_driver_stm32/src/lib.rs)<br>[gate_shutdown](../../embedded-inverter-blueprint-rs/crates/04_driver_stm32/src/lib.rs) | [UT-STM-11](../../embedded-inverter-blueprint-rs/crates/04_driver_stm32/src/tests.rs) | 対象外 | 対象外 | ✅ |
| REQ-HW-03 | **SPEC-HW-015** 外部の遮断信号（過電流検出回路やゲートドライバの異常出力、Low で遮断）が約 50 ns 以上続いたら、 ソフトウェアを介さずに全相の上下アームをオフにする | [start_timer](../../embedded-inverter-blueprint-c/layers/04_driver/stm32/src/stm32_inverter.c) | [UT-STM-05](../../embedded-inverter-blueprint-c/tests/test_stm32_inverter.cpp) | [start](../../embedded-inverter-blueprint-rs/crates/firmware/src/tim1.rs) | テスト | 対象外 | 対象外 | ✅ |
| REQ-HW-03 | **SPEC-HW-016** 遮断信号で遮断したら、信号が戻っても自動では復帰しない。遮断の記録を app 層に伝え、 記録が残っている間は電圧の指令を受けてもゲートを有効にしない | [hal_set_pwm_voltage](../../embedded-inverter-blueprint-c/layers/04_driver/stm32/src/stm32_inverter.c)<br>[hal_poll_hw_trip](../../embedded-inverter-blueprint-c/layers/04_driver/stm32/src/stm32_inverter.c) | [UT-STM-15](../../embedded-inverter-blueprint-c/tests/test_stm32_inverter.cpp)<br>[UT-STM-16](../../embedded-inverter-blueprint-c/tests/test_stm32_inverter.cpp) | [set_pwm_voltage](../../embedded-inverter-blueprint-rs/crates/04_driver_stm32/src/lib.rs)<br>[poll_hw_trip](../../embedded-inverter-blueprint-rs/crates/04_driver_stm32/src/lib.rs)<br>[BreakInput::is_tripped](../../embedded-inverter-blueprint-rs/crates/firmware/src/tim1.rs) | [UT-STM-13](../../embedded-inverter-blueprint-rs/crates/04_driver_stm32/src/tests.rs)<br>[UT-STM-14](../../embedded-inverter-blueprint-rs/crates/04_driver_stm32/src/tests.rs) | 対象外 | 対象外 | ✅ |

### TASK — 制御周期の割り込み

| 要求 | 仕様 | C 言語版 実装 | C 言語版 検証 | Rust 版 実装 | Rust 版 検証 | 波形表示ツール（Python） 実装 | 波形表示ツール（Python） 検証 | 判定 |
|---|---|---|---|---|---|---|---|---|
| REQ-TASK-01 | **SPEC-TASK-001** タイマ割り込みの処理 1 回につき、制御周期の処理を 1 回行う | [control_task_init](../../embedded-inverter-blueprint-c/layers/01_app/include/control_task.h)<br>[control_task_on_timer](../../embedded-inverter-blueprint-c/layers/01_app/include/control_task.h) | [UT-TASK-01](../../embedded-inverter-blueprint-c/tests/test_control_task.cpp)<br>[UT-TASK-02](../../embedded-inverter-blueprint-c/tests/test_control_task.cpp) | [ControlTask::on_timer](../../embedded-inverter-blueprint-rs/crates/01_app/src/control_task.rs) | [UT-TASK-01](../../embedded-inverter-blueprint-rs/crates/01_app/src/control_task.rs) | 対象外 | 対象外 | ✅ |
| REQ-TASK-01 | **SPEC-TASK-002** 割り込みの間隔の最小・最大、設定した周期と間隔の差（絶対値）の最大（ジッタ）、割り込みの処理時間の最大を、 32 ビットのカウンタで計測する。カウンタが一周しても正しく計測し、計測は途中でやり直せる | [control_task_on_timer](../../embedded-inverter-blueprint-c/layers/01_app/include/control_task.h)<br>[control_task_get_timing](../../embedded-inverter-blueprint-c/layers/01_app/include/control_task.h)<br>[control_task_reset_timing](../../embedded-inverter-blueprint-c/layers/01_app/include/control_task.h)<br>[clear_timing](../../embedded-inverter-blueprint-c/layers/01_app/src/control_task.c)<br>[update_interval](../../embedded-inverter-blueprint-c/layers/01_app/src/control_task.c) | [UT-TASK-03](../../embedded-inverter-blueprint-c/tests/test_control_task.cpp)<br>[UT-TASK-04](../../embedded-inverter-blueprint-c/tests/test_control_task.cpp)<br>[UT-TASK-05](../../embedded-inverter-blueprint-c/tests/test_control_task.cpp) | [TimingMeter::enter](../../embedded-inverter-blueprint-rs/crates/01_app/src/control_task.rs)<br>[TimingMeter::result](../../embedded-inverter-blueprint-rs/crates/01_app/src/control_task.rs)<br>[ControlTask::on_timer](../../embedded-inverter-blueprint-rs/crates/01_app/src/control_task.rs)<br>[ControlTask::timing](../../embedded-inverter-blueprint-rs/crates/01_app/src/control_task.rs)<br>[ControlTask::reset_timing](../../embedded-inverter-blueprint-rs/crates/01_app/src/control_task.rs) | [UT-TASK-03](../../embedded-inverter-blueprint-rs/crates/01_app/src/control_task.rs)<br>[UT-TASK-04](../../embedded-inverter-blueprint-rs/crates/01_app/src/control_task.rs)<br>[UT-TASK-05](../../embedded-inverter-blueprint-rs/crates/01_app/src/control_task.rs) | 対象外 | 対象外 | ✅ |
| REQ-TASK-02 | **SPEC-TASK-003** 制御周期の処理・指令・状態の読み出しは、割り込み禁止区間の中で行う。1 回で読んだ状態は、同じ制御周期の値とする | [control_task_on_timer](../../embedded-inverter-blueprint-c/layers/01_app/include/control_task.h)<br>[control_task_start](../../embedded-inverter-blueprint-c/layers/01_app/include/control_task.h)<br>[control_task_stop](../../embedded-inverter-blueprint-c/layers/01_app/include/control_task.h)<br>[control_task_reset_fault](../../embedded-inverter-blueprint-c/layers/01_app/include/control_task.h)<br>[control_task_get_status](../../embedded-inverter-blueprint-c/layers/01_app/include/control_task.h)<br>[control_task_get_timing](../../embedded-inverter-blueprint-c/layers/01_app/include/control_task.h)<br>[control_task_reset_timing](../../embedded-inverter-blueprint-c/layers/01_app/include/control_task.h) | [UT-TASK-02](../../embedded-inverter-blueprint-c/tests/test_control_task.cpp)<br>[UT-TASK-06](../../embedded-inverter-blueprint-c/tests/test_control_task.cpp)<br>[UT-TASK-07](../../embedded-inverter-blueprint-c/tests/test_control_task.cpp) | [ControlTask::lock](../../embedded-inverter-blueprint-rs/crates/01_app/src/control_task.rs)<br>[ControlTask::on_timer](../../embedded-inverter-blueprint-rs/crates/01_app/src/control_task.rs)<br>[ControlTask::with](../../embedded-inverter-blueprint-rs/crates/01_app/src/control_task.rs)<br>[ControlTask::timing](../../embedded-inverter-blueprint-rs/crates/01_app/src/control_task.rs)<br>[ControlTask::reset_timing](../../embedded-inverter-blueprint-rs/crates/01_app/src/control_task.rs) | [UT-TASK-07](../../embedded-inverter-blueprint-rs/crates/01_app/src/control_task.rs) | 対象外 | 対象外 | ✅ |
| REQ-TASK-02 | **SPEC-TASK-004** 割り込み禁止区間を出るときは、入る前の状態に戻す。入る前から禁止されていれば、禁止のままにする | [ControlPort](../../embedded-inverter-blueprint-c/layers/01_app/include/control_task.h) | [UT-TASK-06](../../embedded-inverter-blueprint-c/tests/test_control_task.cpp) | [ControlTask::lock](../../embedded-inverter-blueprint-rs/crates/01_app/src/control_task.rs) | [UT-TASK-06](../../embedded-inverter-blueprint-rs/crates/01_app/src/control_task.rs) | 対象外 | 対象外 | ✅ |
| REQ-TASK-02 | **SPEC-TASK-005** アプリケーションを登録するまでは、割り込みが起きても何もしない | 対象外 | 対象外 | [ControlTask::install](../../embedded-inverter-blueprint-rs/crates/01_app/src/control_task.rs)<br>[ControlTask::on_timer](../../embedded-inverter-blueprint-rs/crates/01_app/src/control_task.rs)<br>[ControlTask::with](../../embedded-inverter-blueprint-rs/crates/01_app/src/control_task.rs) | [UT-TASK-02](../../embedded-inverter-blueprint-rs/crates/01_app/src/control_task.rs) | 対象外 | 対象外 | ✅ |

### FW — 評価ボードのファームウェア

| 要求 | 仕様 | C 言語版 実装 | C 言語版 検証 | Rust 版 実装 | Rust 版 検証 | 波形表示ツール（Python） 実装 | 波形表示ツール（Python） 検証 | 判定 |
|---|---|---|---|---|---|---|---|---|
| REQ-FW-01 | **SPEC-FW-001** 電源を入れると、マイコンを 170 MHz で動かし、キャリア周波数 10 kHz の PWM と 0.01 s の制御周期を始め、STOP で待つ | [board_init](../../embedded-inverter-blueprint-c/firmware/board.h)<br>[SysTick_Handler](../../embedded-inverter-blueprint-c/firmware/main.c)<br>[main](../../embedded-inverter-blueprint-c/firmware/main.c) | テスト | [init](../../embedded-inverter-blueprint-rs/crates/firmware/src/board.rs)<br>[start_interrupts](../../embedded-inverter-blueprint-rs/crates/firmware/src/board.rs)<br>[SysTick](../../embedded-inverter-blueprint-rs/crates/firmware/src/main.rs)<br>[main](../../embedded-inverter-blueprint-rs/crates/firmware/src/main.rs) | テスト | 対象外 | 対象外 | ✅ |
| REQ-FW-01 | **SPEC-FW-002** UART（115200 bps）に、制御周期ごとに状態・周波数・電圧・電流を 1 行の CSV（SPEC-SIM-003 と同じ形式）で出力し、 運転・停止・異常リセットの指令（SPEC-SIM-007 と同じ形式）を受け付ける。形式の違う指令と、シミュレータだけの指令は実行せず、理由を出力する | [send_row](../../embedded-inverter-blueprint-c/firmware/main.c)<br>[handle_line](../../embedded-inverter-blueprint-c/firmware/main.c)<br>[main](../../embedded-inverter-blueprint-c/firmware/main.c) | テスト | [parse_command](../../embedded-inverter-blueprint-rs/crates/command/src/lib.rs)<br>[LineBuffer::push](../../embedded-inverter-blueprint-rs/crates/command/src/lib.rs)<br>[send_row](../../embedded-inverter-blueprint-rs/crates/firmware/src/main.rs)<br>[handle_line](../../embedded-inverter-blueprint-rs/crates/firmware/src/main.rs)<br>[main](../../embedded-inverter-blueprint-rs/crates/firmware/src/main.rs)<br>[Uart::start](../../embedded-inverter-blueprint-rs/crates/firmware/src/uart.rs) | [UT-SCMD-08](../../embedded-inverter-blueprint-rs/crates/command/src/lib.rs)<br>テスト | 対象外 | 対象外 | ✅ |
| REQ-FW-01 | **SPEC-FW-003** UART の指令で、制御周期の間隔・ジッタ・処理時間（SPEC-TASK-002）を出力し、計測をやり直せる | [send_timing](../../embedded-inverter-blueprint-c/firmware/main.c)<br>[handle_line](../../embedded-inverter-blueprint-c/firmware/main.c) | テスト | [send_timing](../../embedded-inverter-blueprint-rs/crates/firmware/src/main.rs)<br>[handle_line](../../embedded-inverter-blueprint-rs/crates/firmware/src/main.rs) | テスト | 対象外 | 対象外 | ✅ |
| REQ-FW-01 | **SPEC-FW-004** 実機ドライバの初期化に失敗したときと、CPU の異常（HardFault）が起きたときは、ゲートを遮断し、電源を入れ直すまで運転しない | [HardFault_Handler](../../embedded-inverter-blueprint-c/firmware/main.c)<br>[main](../../embedded-inverter-blueprint-c/firmware/main.c) | テスト | [HardFault](../../embedded-inverter-blueprint-rs/crates/firmware/src/main.rs)<br>[panic](../../embedded-inverter-blueprint-rs/crates/firmware/src/main.rs)<br>[main](../../embedded-inverter-blueprint-rs/crates/firmware/src/main.rs)<br>[shutdown](../../embedded-inverter-blueprint-rs/crates/firmware/src/tim1.rs) | テスト | 対象外 | 対象外 | ✅ |
| REQ-FW-01 | **SPEC-FW-007** 遮断信号（SPEC-HW-015）は PB12 で受ける。配線が外れているときは遮断する | [board_init](../../embedded-inverter-blueprint-c/firmware/board.h) | テスト | [init](../../embedded-inverter-blueprint-rs/crates/firmware/src/board.rs) | テスト | 対象外 | 対象外 | ✅ |
| REQ-FW-02 | **SPEC-FW-005** 仮想評価ボードは、実機に書き込むものと同じファームウェアを動かす。PWM のデューティ比・出力の許可・ピンの設定から モータに加わる電圧を決め、誘導電動機の電流と回転速度を計算して、電流を AD 変換値として返す | — | テスト | — | テスト | 対象外 | 対象外 | ✅ |
| REQ-FW-02 | **SPEC-FW-006** 運転・停止・過電流トリップ・異常リセットを、仮想評価ボードで自動的に確かめる | — | テスト | — | テスト | 対象外 | 対象外 | ✅ |

## 3. XDDP トレーサビリティマトリクス（仕様 × モジュール）

縦軸に仕様、横軸にモジュール（コンポーネント）を並べ、関係する箇所に印を付ける。
仕様を変更するときは、行を横に見て影響するモジュールを洗い出す。
モジュールを変更するときは、列を縦に見て確認すべき仕様を洗い出す。

凡例: ● 実装 / ○ 検証（テスト）。数字は関数・テストの数。

### C 言語版

| 仕様 | 01_app | 02_middleware | 03_hal | 04_driver | app_main | build | firmware | tests |
|---|---|---|---|---|---|---|---|---|
| SPEC-CMD-001 | ●2 | ●1 |  |  |  |  |  | ○4 |
| SPEC-CMD-002 | ●4 | ●1 |  |  |  |  |  | ○4 |
| SPEC-CMD-003 | ●4 |  |  |  |  |  |  | ○2 |
| SPEC-CMD-004 | ●2 |  |  |  |  |  |  | ○2 |
| SPEC-CMD-005 | ●2 | ●1 |  |  |  |  |  | ○2 |
| SPEC-CMD-006 | ●4 |  |  |  |  |  |  | ○4 |
| SPEC-CMD-007 | ●8 | ●1 |  |  |  |  |  | ○2 |
| SPEC-CMD-008 | ●1 |  |  |  |  |  |  | ○1 |
| SPEC-CMD-009 | ●1 |  |  |  |  |  |  | ○1 |
| SPEC-VF-001 |  | ●1 |  |  |  |  |  | ○2 |
| SPEC-VF-002 |  | ●1 |  |  |  |  |  | ○3 |
| SPEC-VF-003 |  | ●1 |  |  |  |  |  | ○1 |
| SPEC-VF-004 | ●1 |  |  |  |  |  |  | ○2 |
| SPEC-VF-005 |  | ●1 |  |  |  |  |  | ○4 |
| SPEC-VF-006 |  | ●1 |  |  |  |  |  | ○1 |
| SPEC-VF-007 |  | ●1 |  |  |  |  |  | ○4 |
| SPEC-VF-008 |  | ●1 |  |  |  |  |  | ○1 |
| SPEC-VEC-001 |  | ●1 |  |  |  |  |  | ○2 |
| SPEC-VEC-002 |  | ●1 |  |  |  |  |  | ○2 |
| SPEC-VEC-003 |  | ●2 |  |  |  |  |  | ○3 |
| SPEC-VEC-004 |  | ●2 |  |  |  |  |  | ○3 |
| SPEC-VEC-005 | ●1 | ●3 |  |  |  |  |  | ○4 |
| SPEC-VEC-006 |  | ●1 |  |  |  |  |  | ○1 |
| SPEC-VEC-007 |  | ●1 |  |  |  |  |  | ○2 |
| SPEC-VEC-008 |  | ●1 |  |  |  |  |  | ○1 |
| SPEC-VEC-011 |  | ●1 |  |  |  |  |  | ○2 |
| SPEC-VEC-013 |  | ●1 |  |  |  |  |  | ○2 |
| SPEC-VEC-009 | ●2 |  |  |  |  |  |  | ○2 |
| SPEC-VEC-010 | ●2 |  |  |  | ●1 |  |  | ○3 |
| SPEC-VEC-012 | ●2 |  |  |  |  |  |  | ○2 |
| SPEC-VEC-014 | ●2 |  |  |  |  |  |  | ○2 |
| SPEC-VEC-015 |  |  |  |  | ●1 |  |  | ○2 |
| SPEC-VEC-016 | ●1 |  |  |  |  |  |  | ○1 |
| SPEC-VEC-017 | ●5 |  |  |  | ●2 |  |  | ○2 |
| SPEC-VEC-023 |  |  |  |  | ●1 |  |  | ○4 |
| SPEC-VEC-022 |  |  |  |  |  |  |  |  |
| SPEC-VEC-018 |  |  |  | ●7 | ●1 |  |  | ○4 |
| SPEC-VEC-019 |  |  |  | ●2 |  |  |  | ○2 |
| SPEC-VEC-020 |  |  |  | ●2 |  |  |  | ○3 |
| SPEC-VEC-021 |  |  |  |  |  |  |  | ○2 |
| SPEC-PROT-001 | ●2 |  |  |  |  |  |  | ○2 |
| SPEC-PROT-002 |  | ●1 |  |  |  |  |  | ○7 |
| SPEC-PROT-003 | ●4 |  |  |  |  |  |  | ○5 |
| SPEC-PROT-004 | ●2 |  |  |  |  |  |  | ○1 |
| SPEC-PROT-005 | ●2 | ●1 |  |  |  |  |  | ○3 |
| SPEC-PROT-009 | ●2 |  |  |  |  |  |  | ○5 |
| SPEC-PROT-010 |  | ●1 |  |  |  |  |  | ○3 |
| SPEC-PROT-006 | ●2 |  |  |  |  |  |  | ○2 |
| SPEC-PROT-007 | ●2 |  |  |  |  |  |  | ○2 |
| SPEC-PROT-008 | ●2 |  |  |  |  |  |  | ○6 |
| SPEC-PROT-011 | ●2 | ●3 |  |  |  |  |  | ○8 |
| SPEC-PROT-012 | ●4 | ●2 |  |  |  |  |  | ○4 |
| SPEC-ARCH-001 |  |  | ●2 | ●2 |  |  |  |  |
| SPEC-ARCH-002 |  |  |  |  |  | ●1 |  |  |
| SPEC-ARCH-003 |  |  |  |  |  | ○1 |  |  |
| SPEC-SIM-001 |  |  |  | ●3 |  |  |  | ○4 |
| SPEC-SIM-002 |  |  |  | ●1 | ●2 |  |  | ○4 |
| SPEC-SIM-003 |  |  |  |  | ●1 |  |  | ○1 |
| SPEC-SIM-004 |  |  |  |  |  |  |  |  |
| SPEC-SIM-005 |  |  |  |  | ●1 |  |  | ○6 |
| SPEC-SIM-006 |  |  |  |  | ●1 |  |  | ○7 |
| SPEC-SIM-007 |  |  |  |  | ●3 |  |  | ○9 |
| SPEC-SIM-008 |  |  |  |  | ●1 |  |  | ○7 |
| SPEC-HW-001 |  |  |  | ●1 |  | ●1 |  | ○1 |
| SPEC-HW-002 |  |  |  | ●5 |  |  |  | ○2 |
| SPEC-HW-003 |  |  |  | ●4 |  |  |  | ○2 |
| SPEC-HW-004 |  |  |  | ●2 |  |  |  | ○2 |
| SPEC-HW-005 |  |  |  | ●2 |  |  |  | ○1 |
| SPEC-HW-006 |  |  |  | ●3 |  |  |  | ○1 |
| SPEC-HW-007 |  |  |  | ●2 |  |  |  | ○2 |
| SPEC-HW-008 |  |  |  | ●2 |  |  |  | ○2 |
| SPEC-HW-009 |  |  |  | ●2 |  |  |  | ○1 |
| SPEC-HW-010 |  |  |  | ●4 |  |  |  | ○2 |
| SPEC-HW-011 |  |  |  | ●1 |  |  |  | ○1 |
| SPEC-HW-014 |  |  |  | ●1 |  |  |  | ○1 |
| SPEC-HW-015 |  |  |  | ●1 |  |  |  | ○1 |
| SPEC-HW-016 |  |  |  | ●2 |  |  |  | ○2 |
| SPEC-TASK-001 | ●2 |  |  |  |  |  |  | ○2 |
| SPEC-TASK-002 | ●5 |  |  |  |  |  |  | ○3 |
| SPEC-TASK-003 | ●7 |  |  |  |  |  |  | ○3 |
| SPEC-TASK-004 | ●1 |  |  |  |  |  |  | ○1 |
| SPEC-FW-001 |  |  |  |  |  |  | ●3 |  |
| SPEC-FW-002 |  |  |  |  |  |  | ●3 |  |
| SPEC-FW-003 |  |  |  |  |  |  | ●2 |  |
| SPEC-FW-004 |  |  |  |  |  |  | ●2 |  |
| SPEC-FW-007 |  |  |  |  |  |  | ●1 |  |
| SPEC-FW-005 |  |  |  |  |  |  |  |  |
| SPEC-FW-006 |  |  |  |  |  |  |  |  |

### Rust 版

| 仕様 | 01_app | 02_middleware | 03_hal | 04_driver_sim | 04_driver_stm32 | app_main | build | command | firmware |
|---|---|---|---|---|---|---|---|---|---|
| SPEC-CMD-001 | ●2 ○2 | ●1 ○1 |  |  |  | ○1 |  |  |  |
| SPEC-CMD-002 | ●4 ○3 | ●1 |  |  |  | ○1 |  |  |  |
| SPEC-CMD-003 | ●4 ○1 |  |  |  |  | ○1 |  |  |  |
| SPEC-CMD-004 | ●2 ○2 |  |  |  |  |  |  |  |  |
| SPEC-CMD-005 | ●2 ○2 | ●1 |  |  |  |  |  |  |  |
| SPEC-CMD-006 | ●4 ○3 |  |  |  |  | ○1 |  |  |  |
| SPEC-CMD-007 | ●8 ○2 | ●1 |  |  |  |  |  |  |  |
| SPEC-CMD-008 | ●1 ○1 |  |  |  |  |  |  |  |  |
| SPEC-VF-001 |  | ●1 ○2 |  |  |  | ○1 |  |  |  |
| SPEC-VF-002 | ○1 | ●1 ○3 |  |  |  | ○1 |  |  |  |
| SPEC-VF-003 |  | ●1 ○2 |  |  |  |  |  |  |  |
| SPEC-VF-004 | ●1 ○2 |  |  |  |  |  |  |  |  |
| SPEC-VF-005 | ○1 | ●1 ○3 |  |  |  | ○1 |  |  |  |
| SPEC-VF-006 |  | ●1 ○2 |  |  |  |  |  |  |  |
| SPEC-VF-007 |  | ●1 ○5 |  |  |  | ○1 |  |  |  |
| SPEC-VF-008 |  | ●1 ○3 |  |  |  |  |  |  |  |
| SPEC-VEC-001 |  | ●1 ○2 |  |  |  |  |  |  |  |
| SPEC-VEC-002 |  | ●1 ○2 |  |  |  |  |  |  |  |
| SPEC-VEC-003 |  | ●2 ○3 |  |  |  |  |  |  |  |
| SPEC-VEC-004 |  | ●2 ○3 |  |  |  |  |  |  |  |
| SPEC-VEC-005 | ●1 ○1 | ●3 ○3 |  |  |  |  |  |  |  |
| SPEC-VEC-006 |  | ●1 ○1 |  |  |  |  |  |  |  |
| SPEC-VEC-007 | ○1 | ●1 ○1 |  |  |  |  |  |  |  |
| SPEC-VEC-008 |  | ●1 ○1 |  |  |  |  |  |  |  |
| SPEC-VEC-011 | ○1 | ●1 ○1 |  |  |  |  |  |  |  |
| SPEC-VEC-013 |  | ●1 ○1 |  |  |  | ○1 |  |  |  |
| SPEC-VEC-009 | ●2 ○1 |  |  |  |  | ○1 |  |  |  |
| SPEC-VEC-010 | ●2 ○3 |  |  |  |  | ●1 |  |  |  |
| SPEC-VEC-012 | ●3 ○1 |  |  |  |  | ○1 |  |  |  |
| SPEC-VEC-014 | ●2 ○1 |  |  |  |  | ○1 |  |  |  |
| SPEC-VEC-015 |  |  |  |  |  | ●2 ○2 |  |  |  |
| SPEC-VEC-016 | ●1 ○1 |  |  |  |  |  |  |  |  |
| SPEC-VEC-017 | ●5 ○1 |  |  |  |  | ●2 ○1 |  |  |  |
| SPEC-VEC-023 |  |  |  |  |  | ●2 ○3 |  | ●1 ○1 |  |
| SPEC-VEC-022 |  |  |  |  |  |  | ○1 |  |  |
| SPEC-VEC-018 |  |  |  | ●4 ○4 |  | ●1 |  |  |  |
| SPEC-VEC-019 |  |  |  | ●2 ○1 |  | ○1 |  |  |  |
| SPEC-VEC-020 |  |  |  | ●2 ○2 |  | ○1 |  |  |  |
| SPEC-VEC-021 |  |  |  | ○1 |  | ○1 |  |  |  |
| SPEC-PROT-001 | ●2 ○2 |  |  |  |  |  |  |  |  |
| SPEC-PROT-002 | ○2 | ●1 ○4 |  |  |  | ○2 |  |  |  |
| SPEC-PROT-003 | ●4 ○4 |  |  |  |  | ○1 |  |  |  |
| SPEC-PROT-004 | ●2 ○1 |  |  |  |  |  |  |  |  |
| SPEC-PROT-005 | ●2 ○1 | ●1 ○1 |  |  |  | ○1 |  |  |  |
| SPEC-PROT-009 | ●2 ○4 |  | ●1 |  | ○1 |  |  |  |  |
| SPEC-PROT-010 | ○2 | ●1 ○1 |  |  |  |  |  |  |  |
| SPEC-PROT-006 | ●2 ○2 |  |  |  |  |  |  |  |  |
| SPEC-PROT-007 | ●2 ○1 |  |  |  |  | ○1 |  |  |  |
| SPEC-PROT-008 | ●2 ○5 |  |  |  |  |  |  |  |  |
| SPEC-PROT-011 | ●2 ○3 | ●2 ○3 |  |  |  | ○2 |  |  |  |
| SPEC-PROT-012 | ●4 ○2 | ●3 ○2 |  |  |  |  |  |  |  |
| SPEC-ARCH-001 |  |  | ●2 | ●2 |  |  |  |  |  |
| SPEC-ARCH-002 | ●1 |  |  |  |  |  | ●1 |  |  |
| SPEC-ARCH-003 | ●1 | ●1 | ●1 |  |  |  | ○1 |  |  |
| SPEC-SIM-001 |  |  |  | ●2 ○2 |  | ○4 |  |  |  |
| SPEC-SIM-002 |  |  |  | ●1 ○1 |  | ●2 ○4 | ○1 |  |  |
| SPEC-SIM-003 |  |  |  |  |  | ●2 ○1 | ○1 |  |  |
| SPEC-SIM-004 |  |  |  |  |  |  | ○1 |  |  |
| SPEC-SIM-005 |  |  |  |  |  | ●2 ○6 |  |  |  |
| SPEC-SIM-006 |  |  |  |  |  | ●3 ○7 |  |  |  |
| SPEC-SIM-007 |  |  |  |  |  | ●8 ○6 |  | ●1 ○3 |  |
| SPEC-SIM-008 |  |  |  |  |  | ●4 ○6 | ○1 | ●1 ○1 |  |
| SPEC-HW-001 |  |  |  |  | ●2 ○1 |  | ○1 |  |  |
| SPEC-HW-002 |  |  |  |  | ●4 ○2 |  |  |  |  |
| SPEC-HW-003 |  |  |  |  |  |  |  |  | ●2 |
| SPEC-HW-004 |  |  |  |  | ●1 ○1 |  |  |  | ●1 |
| SPEC-HW-005 |  |  |  |  | ●1 ○1 |  |  |  |  |
| SPEC-HW-012 |  |  |  |  | ●2 ○1 |  |  |  |  |
| SPEC-HW-006 |  |  |  |  |  |  |  |  | ●2 |
| SPEC-HW-007 |  |  |  |  | ●2 ○2 |  |  |  |  |
| SPEC-HW-008 |  |  |  |  | ●2 ○2 |  |  |  | ●1 |
| SPEC-HW-009 |  |  |  |  | ●1 ○1 |  |  |  | ●1 |
| SPEC-HW-011 |  |  |  |  | ●2 ○1 |  |  |  |  |
| SPEC-HW-013 |  |  |  |  | ●2 ○1 |  |  |  | ●1 |
| SPEC-HW-014 |  |  |  |  | ●1 ○1 |  |  |  | ●1 |
| SPEC-HW-017 |  |  |  |  | ●4 ○1 |  |  |  |  |
| SPEC-HW-015 |  |  |  |  |  |  |  |  | ●1 |
| SPEC-HW-016 |  |  |  |  | ●2 ○2 |  |  |  | ●1 |
| SPEC-TASK-001 | ●1 ○1 |  |  |  |  |  |  |  |  |
| SPEC-TASK-002 | ●5 ○3 |  |  |  |  |  |  |  |  |
| SPEC-TASK-003 | ●5 ○1 |  |  |  |  |  |  |  |  |
| SPEC-TASK-004 | ●1 ○1 |  |  |  |  |  |  |  |  |
| SPEC-TASK-005 | ●3 ○1 |  |  |  |  |  |  |  |  |
| SPEC-FW-001 |  |  |  |  |  |  |  |  | ●4 |
| SPEC-FW-002 |  |  |  |  |  |  |  | ●2 ○1 | ●4 |
| SPEC-FW-003 |  |  |  |  |  |  |  |  | ●2 |
| SPEC-FW-004 |  |  |  |  |  |  |  |  | ●4 |
| SPEC-FW-007 |  |  |  |  |  |  |  |  | ●1 |
| SPEC-FW-005 |  |  |  |  |  |  |  |  |  |
| SPEC-FW-006 |  |  |  |  |  |  |  |  |  |

### 波形表示ツール（Python）

| 仕様 | __main__ | acquisition | buffer | build | commands | display | gui | recording | samples | sources | tests |
|---|---|---|---|---|---|---|---|---|---|---|---|
| SPEC-TOOL-001 |  |  |  |  |  | ●2 | ●1 |  |  |  | ○3 |
| SPEC-TOOL-002 |  |  |  |  |  |  | ●1 |  |  |  | ○3 |
| SPEC-TOOL-003 |  |  |  |  |  | ●1 | ●1 |  |  |  | ○3 |
| SPEC-TOOL-004 |  |  |  |  |  | ●1 | ●1 |  |  |  | ○2 |
| SPEC-TOOL-005 |  |  |  |  |  | ●2 | ●1 |  |  |  | ○7 |
| SPEC-TOOL-006 | ●1 |  |  | ●1 |  |  |  |  |  | ●4 | ○13 |
| SPEC-TOOL-007 |  | ●1 |  |  |  |  |  |  | ●3 |  | ○12 |
| SPEC-TOOL-008 |  | ●1 | ●1 |  |  |  |  |  |  |  | ○8 |
| SPEC-TOOL-009 |  | ●1 |  |  | ●3 |  | ●1 |  |  | ●1 | ○10 |
| SPEC-TOOL-010 |  |  |  |  | ●1 |  | ●1 |  |  |  | ○7 |
| SPEC-TOOL-011 | ●1 |  |  |  |  | ●2 | ●3 | ●2 |  |  | ○10 |
| SPEC-TOOL-012 |  |  |  |  |  |  | ●2 |  |  |  | ○1 |
| SPEC-TOOL-013 | ●1 |  |  | ●1 |  |  |  |  |  |  | ○1 |
| SPEC-TOOL-014 |  |  |  | ●1 |  |  |  |  |  |  |  |

## 4. 逆引き（モジュール → 仕様）

関数・テストごとに、関係する仕様を示す。コードを変更するときの影響確認に使う。

### C 言語版

| モジュール | ファイル | 関数・テスト | 種別 | 仕様 |
|---|---|---|---|---|
| 01_app | [layers/01_app/include/app_state.h](../../embedded-inverter-blueprint-c/layers/01_app/include/app_state.h) | app_init | 実装 | SPEC-CMD-001, SPEC-PROT-012 |
| 01_app | [layers/01_app/include/app_state.h](../../embedded-inverter-blueprint-c/layers/01_app/include/app_state.h) | app_start | 実装 | SPEC-CMD-002, SPEC-PROT-006 |
| 01_app | [layers/01_app/include/app_state.h](../../embedded-inverter-blueprint-c/layers/01_app/include/app_state.h) | app_stop | 実装 | SPEC-CMD-005 |
| 01_app | [layers/01_app/include/app_state.h](../../embedded-inverter-blueprint-c/layers/01_app/include/app_state.h) | app_reset_fault | 実装 | SPEC-PROT-008 |
| 01_app | [layers/01_app/include/app_state.h](../../embedded-inverter-blueprint-c/layers/01_app/include/app_state.h) | app_tick | 実装 | SPEC-CMD-002, SPEC-CMD-003, SPEC-CMD-004, SPEC-PROT-001, SPEC-PROT-003, SPEC-PROT-004, SPEC-PROT-005, SPEC-PROT-007, SPEC-PROT-009, SPEC-PROT-011, SPEC-PROT-012 |
| 01_app | [layers/01_app/include/app_state.h](../../embedded-inverter-blueprint-c/layers/01_app/include/app_state.h) | app_get_state | 実装 | SPEC-CMD-007 |
| 01_app | [layers/01_app/include/app_state.h](../../embedded-inverter-blueprint-c/layers/01_app/include/app_state.h) | app_get_freq_hz | 実装 | SPEC-CMD-007 |
| 01_app | [layers/01_app/include/app_state.h](../../embedded-inverter-blueprint-c/layers/01_app/include/app_state.h) | app_get_voltage_v | 実装 | SPEC-CMD-007 |
| 01_app | [layers/01_app/include/app_state.h](../../embedded-inverter-blueprint-c/layers/01_app/include/app_state.h) | app_get_current_a | 実装 | SPEC-CMD-007 |
| 01_app | [layers/01_app/include/app_state.h](../../embedded-inverter-blueprint-c/layers/01_app/include/app_state.h) | app_state_name | 実装 | SPEC-CMD-008, SPEC-CMD-009 |
| 01_app | [layers/01_app/include/app_vec.h](../../embedded-inverter-blueprint-c/layers/01_app/include/app_vec.h) | vec_app_init | 実装 | SPEC-CMD-001, SPEC-VEC-005, SPEC-PROT-012 |
| 01_app | [layers/01_app/include/app_vec.h](../../embedded-inverter-blueprint-c/layers/01_app/include/app_vec.h) | vec_app_start | 実装 | SPEC-CMD-002, SPEC-PROT-006, SPEC-VEC-012 |
| 01_app | [layers/01_app/include/app_vec.h](../../embedded-inverter-blueprint-c/layers/01_app/include/app_vec.h) | vec_app_stop | 実装 | SPEC-CMD-005, SPEC-VEC-014 |
| 01_app | [layers/01_app/include/app_vec.h](../../embedded-inverter-blueprint-c/layers/01_app/include/app_vec.h) | vec_app_reset_fault | 実装 | SPEC-PROT-008 |
| 01_app | [layers/01_app/include/app_vec.h](../../embedded-inverter-blueprint-c/layers/01_app/include/app_vec.h) | vec_app_tick | 実装 | SPEC-CMD-002, SPEC-CMD-003, SPEC-CMD-004, SPEC-PROT-001, SPEC-PROT-003, SPEC-PROT-004, SPEC-PROT-005, SPEC-PROT-007, SPEC-PROT-009, SPEC-PROT-011, SPEC-PROT-012, SPEC-VEC-009, SPEC-VEC-010, SPEC-VEC-016 |
| 01_app | [layers/01_app/include/app_vec.h](../../embedded-inverter-blueprint-c/layers/01_app/include/app_vec.h) | vec_app_get_state | 実装 | SPEC-CMD-007 |
| 01_app | [layers/01_app/include/app_vec.h](../../embedded-inverter-blueprint-c/layers/01_app/include/app_vec.h) | vec_app_get_freq_hz | 実装 | SPEC-CMD-007, SPEC-VEC-017 |
| 01_app | [layers/01_app/include/app_vec.h](../../embedded-inverter-blueprint-c/layers/01_app/include/app_vec.h) | vec_app_get_speed_hz | 実装 | SPEC-VEC-017 |
| 01_app | [layers/01_app/include/app_vec.h](../../embedded-inverter-blueprint-c/layers/01_app/include/app_vec.h) | vec_app_get_voltage_v | 実装 | SPEC-CMD-007, SPEC-VEC-017 |
| 01_app | [layers/01_app/include/app_vec.h](../../embedded-inverter-blueprint-c/layers/01_app/include/app_vec.h) | vec_app_get_current_a | 実装 | SPEC-CMD-007, SPEC-VEC-017 |
| 01_app | [layers/01_app/include/app_vec.h](../../embedded-inverter-blueprint-c/layers/01_app/include/app_vec.h) | vec_app_get_current_dq | 実装 | SPEC-VEC-017 |
| 01_app | [layers/01_app/include/control_task.h](../../embedded-inverter-blueprint-c/layers/01_app/include/control_task.h) | ControlPort | 実装 | SPEC-TASK-004 |
| 01_app | [layers/01_app/include/control_task.h](../../embedded-inverter-blueprint-c/layers/01_app/include/control_task.h) | control_task_init | 実装 | SPEC-TASK-001 |
| 01_app | [layers/01_app/include/control_task.h](../../embedded-inverter-blueprint-c/layers/01_app/include/control_task.h) | control_task_on_timer | 実装 | SPEC-TASK-001, SPEC-TASK-002, SPEC-TASK-003 |
| 01_app | [layers/01_app/include/control_task.h](../../embedded-inverter-blueprint-c/layers/01_app/include/control_task.h) | control_task_start | 実装 | SPEC-TASK-003 |
| 01_app | [layers/01_app/include/control_task.h](../../embedded-inverter-blueprint-c/layers/01_app/include/control_task.h) | control_task_stop | 実装 | SPEC-TASK-003 |
| 01_app | [layers/01_app/include/control_task.h](../../embedded-inverter-blueprint-c/layers/01_app/include/control_task.h) | control_task_reset_fault | 実装 | SPEC-TASK-003 |
| 01_app | [layers/01_app/include/control_task.h](../../embedded-inverter-blueprint-c/layers/01_app/include/control_task.h) | control_task_get_status | 実装 | SPEC-TASK-003 |
| 01_app | [layers/01_app/include/control_task.h](../../embedded-inverter-blueprint-c/layers/01_app/include/control_task.h) | control_task_get_timing | 実装 | SPEC-TASK-002, SPEC-TASK-003 |
| 01_app | [layers/01_app/include/control_task.h](../../embedded-inverter-blueprint-c/layers/01_app/include/control_task.h) | control_task_reset_timing | 実装 | SPEC-TASK-002, SPEC-TASK-003 |
| 01_app | [layers/01_app/src/app_state.c](../../embedded-inverter-blueprint-c/layers/01_app/src/app_state.c) | app_shutdown_output | 実装 | SPEC-CMD-006, SPEC-PROT-003 |
| 01_app | [layers/01_app/src/app_state.c](../../embedded-inverter-blueprint-c/layers/01_app/src/app_state.c) | app_handle_run | 実装 | SPEC-CMD-003, SPEC-CMD-006, SPEC-VF-004 |
| 01_app | [layers/01_app/src/app_vec.c](../../embedded-inverter-blueprint-c/layers/01_app/src/app_vec.c) | vec_app_shutdown_output | 実装 | SPEC-CMD-006, SPEC-PROT-003 |
| 01_app | [layers/01_app/src/app_vec.c](../../embedded-inverter-blueprint-c/layers/01_app/src/app_vec.c) | vec_app_handle_run | 実装 | SPEC-CMD-003, SPEC-CMD-006, SPEC-VEC-009, SPEC-VEC-010, SPEC-VEC-012, SPEC-VEC-014 |
| 01_app | [layers/01_app/src/control_task.c](../../embedded-inverter-blueprint-c/layers/01_app/src/control_task.c) | clear_timing | 実装 | SPEC-TASK-002 |
| 01_app | [layers/01_app/src/control_task.c](../../embedded-inverter-blueprint-c/layers/01_app/src/control_task.c) | update_interval | 実装 | SPEC-TASK-002 |
| 02_middleware | [layers/02_middleware/include/control_vec.h](../../embedded-inverter-blueprint-c/layers/02_middleware/include/control_vec.h) | vec_sincos | 実装 | SPEC-VEC-004 |
| 02_middleware | [layers/02_middleware/include/control_vec.h](../../embedded-inverter-blueprint-c/layers/02_middleware/include/control_vec.h) | vec_magnitude | 実装 | SPEC-VEC-004 |
| 02_middleware | [layers/02_middleware/include/control_vec.h](../../embedded-inverter-blueprint-c/layers/02_middleware/include/control_vec.h) | vec_clarke | 実装 | SPEC-VEC-001 |
| 02_middleware | [layers/02_middleware/include/control_vec.h](../../embedded-inverter-blueprint-c/layers/02_middleware/include/control_vec.h) | vec_inv_clarke | 実装 | SPEC-VEC-003 |
| 02_middleware | [layers/02_middleware/include/control_vec.h](../../embedded-inverter-blueprint-c/layers/02_middleware/include/control_vec.h) | vec_park | 実装 | SPEC-VEC-002 |
| 02_middleware | [layers/02_middleware/include/control_vec.h](../../embedded-inverter-blueprint-c/layers/02_middleware/include/control_vec.h) | vec_inv_park | 実装 | SPEC-VEC-003 |
| 02_middleware | [layers/02_middleware/include/control_vec.h](../../embedded-inverter-blueprint-c/layers/02_middleware/include/control_vec.h) | vec_init | 実装 | SPEC-VEC-005 |
| 02_middleware | [layers/02_middleware/include/control_vec.h](../../embedded-inverter-blueprint-c/layers/02_middleware/include/control_vec.h) | vec_reset | 実装 | SPEC-VEC-005 |
| 02_middleware | [layers/02_middleware/include/control_vec.h](../../embedded-inverter-blueprint-c/layers/02_middleware/include/control_vec.h) | vec_update_speed | 実装 | SPEC-VEC-011 |
| 02_middleware | [layers/02_middleware/include/control_vec.h](../../embedded-inverter-blueprint-c/layers/02_middleware/include/control_vec.h) | vec_speed_pi | 実装 | SPEC-VEC-013 |
| 02_middleware | [layers/02_middleware/include/control_vec.h](../../embedded-inverter-blueprint-c/layers/02_middleware/include/control_vec.h) | vec_current_pi | 実装 | SPEC-VEC-005, SPEC-VEC-006, SPEC-VEC-007, SPEC-VEC-008 |
| 02_middleware | [layers/02_middleware/include/control_vf.h](../../embedded-inverter-blueprint-c/layers/02_middleware/include/control_vf.h) | OcFilter | 実装 | SPEC-PROT-011 |
| 02_middleware | [layers/02_middleware/include/control_vf.h](../../embedded-inverter-blueprint-c/layers/02_middleware/include/control_vf.h) | vf_init | 実装 | SPEC-CMD-001 |
| 02_middleware | [layers/02_middleware/include/control_vf.h](../../embedded-inverter-blueprint-c/layers/02_middleware/include/control_vf.h) | vf_reset | 実装 | SPEC-PROT-005 |
| 02_middleware | [layers/02_middleware/include/control_vf.h](../../embedded-inverter-blueprint-c/layers/02_middleware/include/control_vf.h) | vf_set_target | 実装 | SPEC-CMD-002, SPEC-CMD-005 |
| 02_middleware | [layers/02_middleware/include/control_vf.h](../../embedded-inverter-blueprint-c/layers/02_middleware/include/control_vf.h) | vf_ramp_step | 実装 | SPEC-VF-005, SPEC-VF-006, SPEC-VF-007, SPEC-VF-008 |
| 02_middleware | [layers/02_middleware/include/control_vf.h](../../embedded-inverter-blueprint-c/layers/02_middleware/include/control_vf.h) | vf_calc_voltage | 実装 | SPEC-VF-001, SPEC-VF-002, SPEC-VF-003 |
| 02_middleware | [layers/02_middleware/include/control_vf.h](../../embedded-inverter-blueprint-c/layers/02_middleware/include/control_vf.h) | vf_is_overcurrent | 実装 | SPEC-PROT-002, SPEC-PROT-010 |
| 02_middleware | [layers/02_middleware/include/control_vf.h](../../embedded-inverter-blueprint-c/layers/02_middleware/include/control_vf.h) | oc_filter_reset | 実装 | SPEC-PROT-012 |
| 02_middleware | [layers/02_middleware/include/control_vf.h](../../embedded-inverter-blueprint-c/layers/02_middleware/include/control_vf.h) | oc_filter_update | 実装 | SPEC-PROT-011, SPEC-PROT-012 |
| 02_middleware | [layers/02_middleware/include/control_vf.h](../../embedded-inverter-blueprint-c/layers/02_middleware/include/control_vf.h) | oc_filter_get_count | 実装 | SPEC-PROT-011 |
| 02_middleware | [layers/02_middleware/include/control_vf.h](../../embedded-inverter-blueprint-c/layers/02_middleware/include/control_vf.h) | vf_get_freq_hz | 実装 | SPEC-CMD-007 |
| 03_hal | [layers/03_hal/include/hal_inverter.h](../../embedded-inverter-blueprint-c/layers/03_hal/include/hal_inverter.h) | HalInverter | 実装 | SPEC-ARCH-001 |
| 03_hal | [layers/03_hal/include/hal_inverter.h](../../embedded-inverter-blueprint-c/layers/03_hal/include/hal_inverter.h) | HalVectorInverter | 実装 | SPEC-ARCH-001 |
| 04_driver | [layers/04_driver/sim/include/sim_motor.h](../../embedded-inverter-blueprint-c/layers/04_driver/sim/include/sim_motor.h) | sim_motor_set_resistance | 実装 | SPEC-SIM-002 |
| 04_driver | [layers/04_driver/sim/include/sim_motor.h](../../embedded-inverter-blueprint-c/layers/04_driver/sim/include/sim_motor.h) | sim_motor_step | 実装 | SPEC-SIM-001 |
| 04_driver | [layers/04_driver/sim/include/sim_motor.h](../../embedded-inverter-blueprint-c/layers/04_driver/sim/include/sim_motor.h) | sim_motor_as_hal | 実装 | SPEC-ARCH-001 |
| 04_driver | [layers/04_driver/sim/include/sim_pmsm.h](../../embedded-inverter-blueprint-c/layers/04_driver/sim/include/sim_pmsm.h) | sim_pmsm_init | 実装 | SPEC-VEC-018 |
| 04_driver | [layers/04_driver/sim/include/sim_pmsm.h](../../embedded-inverter-blueprint-c/layers/04_driver/sim/include/sim_pmsm.h) | sim_pmsm_set_load_torque | 実装 | SPEC-VEC-020 |
| 04_driver | [layers/04_driver/sim/include/sim_pmsm.h](../../embedded-inverter-blueprint-c/layers/04_driver/sim/include/sim_pmsm.h) | sim_pmsm_step | 実装 | SPEC-VEC-018, SPEC-VEC-019, SPEC-VEC-020 |
| 04_driver | [layers/04_driver/sim/include/sim_pmsm.h](../../embedded-inverter-blueprint-c/layers/04_driver/sim/include/sim_pmsm.h) | sim_pmsm_torque_nm | 実装 | SPEC-VEC-018 |
| 04_driver | [layers/04_driver/sim/include/sim_pmsm.h](../../embedded-inverter-blueprint-c/layers/04_driver/sim/include/sim_pmsm.h) | sim_pmsm_as_hal | 実装 | SPEC-ARCH-001, SPEC-VEC-018 |
| 04_driver | [layers/04_driver/sim/src/sim_motor.c](../../embedded-inverter-blueprint-c/layers/04_driver/sim/src/sim_motor.c) | sim_set_pwm_voltage | 実装 | SPEC-SIM-001 |
| 04_driver | [layers/04_driver/sim/src/sim_motor.c](../../embedded-inverter-blueprint-c/layers/04_driver/sim/src/sim_motor.c) | sim_gate_shutdown | 実装 | SPEC-SIM-001 |
| 04_driver | [layers/04_driver/sim/src/sim_pmsm.c](../../embedded-inverter-blueprint-c/layers/04_driver/sim/src/sim_pmsm.c) | pmsm_set_phase_voltages | 実装 | SPEC-VEC-018 |
| 04_driver | [layers/04_driver/sim/src/sim_pmsm.c](../../embedded-inverter-blueprint-c/layers/04_driver/sim/src/sim_pmsm.c) | pmsm_read_phase_currents | 実装 | SPEC-VEC-018 |
| 04_driver | [layers/04_driver/sim/src/sim_pmsm.c](../../embedded-inverter-blueprint-c/layers/04_driver/sim/src/sim_pmsm.c) | pmsm_read_rotor_angle_rad | 実装 | SPEC-VEC-018 |
| 04_driver | [layers/04_driver/sim/src/sim_pmsm.c](../../embedded-inverter-blueprint-c/layers/04_driver/sim/src/sim_pmsm.c) | pmsm_gate_shutdown | 実装 | SPEC-VEC-019 |
| 04_driver | [layers/04_driver/stm32/include/stm32_inverter.h](../../embedded-inverter-blueprint-c/layers/04_driver/stm32/include/stm32_inverter.h) | stm32_inverter_init | 実装 | SPEC-HW-003, SPEC-HW-006, SPEC-HW-009, SPEC-HW-010 |
| 04_driver | [layers/04_driver/stm32/include/stm32_inverter.h](../../embedded-inverter-blueprint-c/layers/04_driver/stm32/include/stm32_inverter.h) | stm32_inverter_on_pwm_update | 実装 | SPEC-HW-002, SPEC-HW-003 |
| 04_driver | [layers/04_driver/stm32/include/stm32_inverter.h](../../embedded-inverter-blueprint-c/layers/04_driver/stm32/include/stm32_inverter.h) | stm32_inverter_as_hal | 実装 | SPEC-HW-001 |
| 04_driver | [layers/04_driver/stm32/include/stm32_pwm_calc.h](../../embedded-inverter-blueprint-c/layers/04_driver/stm32/include/stm32_pwm_calc.h) | stm32_pwm_calc_dead_time | 実装 | SPEC-HW-004 |
| 04_driver | [layers/04_driver/stm32/include/stm32_pwm_calc.h](../../embedded-inverter-blueprint-c/layers/04_driver/stm32/include/stm32_pwm_calc.h) | stm32_pwm_calc_duty | 実装 | SPEC-HW-002, SPEC-HW-005 |
| 04_driver | [layers/04_driver/stm32/include/stm32_pwm_calc.h](../../embedded-inverter-blueprint-c/layers/04_driver/stm32/include/stm32_pwm_calc.h) | stm32_pwm_calc_peak_current | 実装 | SPEC-HW-007 |
| 04_driver | [layers/04_driver/stm32/src/stm32_inverter.c](../../embedded-inverter-blueprint-c/layers/04_driver/stm32/src/stm32_inverter.c) | wait_bits | 実装 | SPEC-HW-010 |
| 04_driver | [layers/04_driver/stm32/src/stm32_inverter.c](../../embedded-inverter-blueprint-c/layers/04_driver/stm32/src/stm32_inverter.c) | calc_period | 実装 | SPEC-HW-003 |
| 04_driver | [layers/04_driver/stm32/src/stm32_inverter.c](../../embedded-inverter-blueprint-c/layers/04_driver/stm32/src/stm32_inverter.c) | is_valid_config | 実装 | SPEC-HW-010 |
| 04_driver | [layers/04_driver/stm32/src/stm32_inverter.c](../../embedded-inverter-blueprint-c/layers/04_driver/stm32/src/stm32_inverter.c) | duty_to_count | 実装 | SPEC-HW-002 |
| 04_driver | [layers/04_driver/stm32/src/stm32_inverter.c](../../embedded-inverter-blueprint-c/layers/04_driver/stm32/src/stm32_inverter.c) | write_zero_voltage | 実装 | SPEC-HW-002 |
| 04_driver | [layers/04_driver/stm32/src/stm32_inverter.c](../../embedded-inverter-blueprint-c/layers/04_driver/stm32/src/stm32_inverter.c) | start_timer | 実装 | SPEC-HW-003, SPEC-HW-004, SPEC-HW-006, SPEC-HW-009, SPEC-HW-015 |
| 04_driver | [layers/04_driver/stm32/src/stm32_inverter.c](../../embedded-inverter-blueprint-c/layers/04_driver/stm32/src/stm32_inverter.c) | start_adc | 実装 | SPEC-HW-006, SPEC-HW-010 |
| 04_driver | [layers/04_driver/stm32/src/stm32_inverter.c](../../embedded-inverter-blueprint-c/layers/04_driver/stm32/src/stm32_inverter.c) | hal_set_pwm_voltage | 実装 | SPEC-HW-002, SPEC-HW-008, SPEC-HW-011, SPEC-HW-016 |
| 04_driver | [layers/04_driver/stm32/src/stm32_inverter.c](../../embedded-inverter-blueprint-c/layers/04_driver/stm32/src/stm32_inverter.c) | hal_read_current_a | 実装 | SPEC-HW-007, SPEC-HW-014 |
| 04_driver | [layers/04_driver/stm32/src/stm32_inverter.c](../../embedded-inverter-blueprint-c/layers/04_driver/stm32/src/stm32_inverter.c) | hal_gate_shutdown | 実装 | SPEC-HW-008 |
| 04_driver | [layers/04_driver/stm32/src/stm32_inverter.c](../../embedded-inverter-blueprint-c/layers/04_driver/stm32/src/stm32_inverter.c) | hal_poll_hw_trip | 実装 | SPEC-HW-016 |
| 04_driver | [layers/04_driver/stm32/src/stm32_pwm_calc.c](../../embedded-inverter-blueprint-c/layers/04_driver/stm32/src/stm32_pwm_calc.c) | clamp_duty | 実装 | SPEC-HW-005 |
| app_main | [app_main/main.c](../../embedded-inverter-blueprint-c/app_main/main.c) | apply_one | 実装 | SPEC-SIM-007, SPEC-VEC-023 |
| app_main | [app_main/main.c](../../embedded-inverter-blueprint-c/app_main/main.c) | load_scenario | 実装 | SPEC-SIM-002, SPEC-SIM-008 |
| app_main | [app_main/main.c](../../embedded-inverter-blueprint-c/app_main/main.c) | apply_commands | 実装 | SPEC-SIM-007 |
| app_main | [app_main/main.c](../../embedded-inverter-blueprint-c/app_main/main.c) | run_vector_row | 実装 | SPEC-VEC-010, SPEC-VEC-017, SPEC-VEC-018 |
| app_main | [app_main/main.c](../../embedded-inverter-blueprint-c/app_main/main.c) | main | 実装 | SPEC-SIM-002, SPEC-SIM-003, SPEC-SIM-005, SPEC-SIM-006, SPEC-SIM-007, SPEC-VEC-015, SPEC-VEC-017 |
| build | [CMakeLists.txt](../../embedded-inverter-blueprint-c/CMakeLists.txt) | CMakeLists.txt | 実装 | SPEC-ARCH-002, SPEC-HW-001 |
| build | [cmake/check_layer_includes.cmake](../../embedded-inverter-blueprint-c/cmake/check_layer_includes.cmake) | check_layer_includes.cmake | 検証 | SPEC-ARCH-003 |
| firmware | [firmware/board.h](../../embedded-inverter-blueprint-c/firmware/board.h) | board_init | 実装 | SPEC-FW-001, SPEC-FW-007 |
| firmware | [firmware/main.c](../../embedded-inverter-blueprint-c/firmware/main.c) | SysTick_Handler | 実装 | SPEC-FW-001 |
| firmware | [firmware/main.c](../../embedded-inverter-blueprint-c/firmware/main.c) | HardFault_Handler | 実装 | SPEC-FW-004 |
| firmware | [firmware/main.c](../../embedded-inverter-blueprint-c/firmware/main.c) | send_row | 実装 | SPEC-FW-002 |
| firmware | [firmware/main.c](../../embedded-inverter-blueprint-c/firmware/main.c) | send_timing | 実装 | SPEC-FW-003 |
| firmware | [firmware/main.c](../../embedded-inverter-blueprint-c/firmware/main.c) | handle_line | 実装 | SPEC-FW-002, SPEC-FW-003 |
| firmware | [firmware/main.c](../../embedded-inverter-blueprint-c/firmware/main.c) | main | 実装 | SPEC-FW-001, SPEC-FW-002, SPEC-FW-004 |
| tests | [tests/test_app_state.cpp](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp) | UT-APP-01 | 検証 | SPEC-CMD-001 |
| tests | [tests/test_app_state.cpp](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp) | UT-APP-02 | 検証 | SPEC-CMD-004 |
| tests | [tests/test_app_state.cpp](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp) | UT-APP-03 | 検証 | SPEC-CMD-002, SPEC-CMD-003, SPEC-CMD-007, SPEC-VF-004 |
| tests | [tests/test_app_state.cpp](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp) | UT-APP-04 | 検証 | SPEC-VF-002, SPEC-VF-004, SPEC-VF-005 |
| tests | [tests/test_app_state.cpp](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp) | UT-APP-05 | 検証 | SPEC-PROT-001, SPEC-CMD-007 |
| tests | [tests/test_app_state.cpp](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp) | UT-APP-06 | 検証 | SPEC-CMD-005, SPEC-CMD-006 |
| tests | [tests/test_app_state.cpp](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp) | UT-APP-07 | 検証 | SPEC-CMD-002, SPEC-CMD-006 |
| tests | [tests/test_app_state.cpp](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp) | UT-APP-08 | 検証 | SPEC-PROT-003, SPEC-PROT-004, SPEC-PROT-005, SPEC-PROT-011 |
| tests | [tests/test_app_state.cpp](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp) | UT-APP-09 | 検証 | SPEC-PROT-002, SPEC-PROT-003 |
| tests | [tests/test_app_state.cpp](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp) | UT-APP-10 | 検証 | SPEC-PROT-003 |
| tests | [tests/test_app_state.cpp](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp) | UT-APP-11 | 検証 | SPEC-PROT-006, SPEC-PROT-007 |
| tests | [tests/test_app_state.cpp](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp) | UT-APP-12 | 検証 | SPEC-PROT-008 |
| tests | [tests/test_app_state.cpp](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp) | UT-APP-13 | 検証 | SPEC-PROT-008 |
| tests | [tests/test_app_state.cpp](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp) | UT-APP-14 | 検証 | SPEC-CMD-008, SPEC-CMD-009 |
| tests | [tests/test_app_state.cpp](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp) | UT-APP-15 | 検証 | SPEC-PROT-008 |
| tests | [tests/test_app_state.cpp](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp) | UT-APP-16 | 検証 | SPEC-CMD-004 |
| tests | [tests/test_app_state.cpp](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp) | UT-APP-17 | 検証 | SPEC-PROT-002 |
| tests | [tests/test_app_state.cpp](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp) | UT-APP-18 | 検証 | SPEC-PROT-009 |
| tests | [tests/test_app_state.cpp](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp) | UT-APP-19 | 検証 | SPEC-PROT-009, SPEC-PROT-008 |
| tests | [tests/test_app_state.cpp](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp) | UT-APP-20 | 検証 | SPEC-PROT-010, SPEC-PROT-008 |
| tests | [tests/test_app_state.cpp](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp) | UT-APP-21 | 検証 | SPEC-PROT-011, SPEC-PROT-012 |
| tests | [tests/test_app_state.cpp](../../embedded-inverter-blueprint-c/tests/test_app_state.cpp) | UT-APP-22 | 検証 | SPEC-PROT-012, SPEC-PROT-009 |
| tests | [tests/test_app_vec.cpp](../../embedded-inverter-blueprint-c/tests/test_app_vec.cpp) | UT-AVEC-01 | 検証 | SPEC-CMD-001 |
| tests | [tests/test_app_vec.cpp](../../embedded-inverter-blueprint-c/tests/test_app_vec.cpp) | UT-AVEC-02 | 検証 | SPEC-CMD-002, SPEC-VEC-009, SPEC-VEC-010, SPEC-VEC-012 |
| tests | [tests/test_app_vec.cpp](../../embedded-inverter-blueprint-c/tests/test_app_vec.cpp) | UT-AVEC-03 | 検証 | SPEC-VEC-010, SPEC-VEC-011, SPEC-VEC-017 |
| tests | [tests/test_app_vec.cpp](../../embedded-inverter-blueprint-c/tests/test_app_vec.cpp) | UT-AVEC-04 | 検証 | SPEC-VEC-016, SPEC-PROT-001, SPEC-PROT-003, SPEC-PROT-010, SPEC-PROT-011 |
| tests | [tests/test_app_vec.cpp](../../embedded-inverter-blueprint-c/tests/test_app_vec.cpp) | UT-AVEC-05 | 検証 | SPEC-PROT-009 |
| tests | [tests/test_app_vec.cpp](../../embedded-inverter-blueprint-c/tests/test_app_vec.cpp) | UT-AVEC-06 | 検証 | SPEC-CMD-005, SPEC-CMD-006, SPEC-VEC-014 |
| tests | [tests/test_app_vec.cpp](../../embedded-inverter-blueprint-c/tests/test_app_vec.cpp) | UT-AVEC-07 | 検証 | SPEC-PROT-006, SPEC-PROT-008, SPEC-VEC-005 |
| tests | [tests/test_app_vec.cpp](../../embedded-inverter-blueprint-c/tests/test_app_vec.cpp) | UT-AVEC-08 | 検証 | SPEC-VEC-007, SPEC-VEC-010 |
| tests | [tests/test_control_task.cpp](../../embedded-inverter-blueprint-c/tests/test_control_task.cpp) | UT-TASK-01 | 検証 | SPEC-TASK-001 |
| tests | [tests/test_control_task.cpp](../../embedded-inverter-blueprint-c/tests/test_control_task.cpp) | UT-TASK-02 | 検証 | SPEC-TASK-001, SPEC-TASK-003 |
| tests | [tests/test_control_task.cpp](../../embedded-inverter-blueprint-c/tests/test_control_task.cpp) | UT-TASK-03 | 検証 | SPEC-TASK-002 |
| tests | [tests/test_control_task.cpp](../../embedded-inverter-blueprint-c/tests/test_control_task.cpp) | UT-TASK-04 | 検証 | SPEC-TASK-002 |
| tests | [tests/test_control_task.cpp](../../embedded-inverter-blueprint-c/tests/test_control_task.cpp) | UT-TASK-05 | 検証 | SPEC-TASK-002 |
| tests | [tests/test_control_task.cpp](../../embedded-inverter-blueprint-c/tests/test_control_task.cpp) | UT-TASK-06 | 検証 | SPEC-TASK-003, SPEC-TASK-004 |
| tests | [tests/test_control_task.cpp](../../embedded-inverter-blueprint-c/tests/test_control_task.cpp) | UT-TASK-07 | 検証 | SPEC-TASK-003 |
| tests | [tests/test_driver_sim_pmsm.cpp](../../embedded-inverter-blueprint-c/tests/test_driver_sim_pmsm.cpp) | UT-PMSM-01 | 検証 | SPEC-VEC-018 |
| tests | [tests/test_driver_sim_pmsm.cpp](../../embedded-inverter-blueprint-c/tests/test_driver_sim_pmsm.cpp) | UT-PMSM-02 | 検証 | SPEC-VEC-018 |
| tests | [tests/test_driver_sim_pmsm.cpp](../../embedded-inverter-blueprint-c/tests/test_driver_sim_pmsm.cpp) | UT-PMSM-03 | 検証 | SPEC-VEC-018 |
| tests | [tests/test_driver_sim_pmsm.cpp](../../embedded-inverter-blueprint-c/tests/test_driver_sim_pmsm.cpp) | UT-PMSM-04 | 検証 | SPEC-VEC-018 |
| tests | [tests/test_driver_sim_pmsm.cpp](../../embedded-inverter-blueprint-c/tests/test_driver_sim_pmsm.cpp) | UT-PMSM-05 | 検証 | SPEC-VEC-021 |
| tests | [tests/test_driver_sim_pmsm.cpp](../../embedded-inverter-blueprint-c/tests/test_driver_sim_pmsm.cpp) | UT-PMSM-06 | 検証 | SPEC-VEC-019, SPEC-VEC-020 |
| tests | [tests/test_driver_sim_pmsm.cpp](../../embedded-inverter-blueprint-c/tests/test_driver_sim_pmsm.cpp) | UT-PMSM-07 | 検証 | SPEC-VEC-020 |
| tests | [tests/test_middleware_vec.cpp](../../embedded-inverter-blueprint-c/tests/test_middleware_vec.cpp) | UT-VEC-01 | 検証 | SPEC-VEC-004 |
| tests | [tests/test_middleware_vec.cpp](../../embedded-inverter-blueprint-c/tests/test_middleware_vec.cpp) | UT-VEC-02 | 検証 | SPEC-VEC-004 |
| tests | [tests/test_middleware_vec.cpp](../../embedded-inverter-blueprint-c/tests/test_middleware_vec.cpp) | UT-VEC-03 | 検証 | SPEC-VEC-004 |
| tests | [tests/test_middleware_vec.cpp](../../embedded-inverter-blueprint-c/tests/test_middleware_vec.cpp) | UT-VEC-04 | 検証 | SPEC-VEC-001 |
| tests | [tests/test_middleware_vec.cpp](../../embedded-inverter-blueprint-c/tests/test_middleware_vec.cpp) | UT-VEC-05 | 検証 | SPEC-VEC-003 |
| tests | [tests/test_middleware_vec.cpp](../../embedded-inverter-blueprint-c/tests/test_middleware_vec.cpp) | UT-VEC-06 | 検証 | SPEC-VEC-002 |
| tests | [tests/test_middleware_vec.cpp](../../embedded-inverter-blueprint-c/tests/test_middleware_vec.cpp) | UT-VEC-07 | 検証 | SPEC-VEC-003 |
| tests | [tests/test_middleware_vec.cpp](../../embedded-inverter-blueprint-c/tests/test_middleware_vec.cpp) | UT-VEC-08 | 検証 | SPEC-VEC-001, SPEC-VEC-002, SPEC-VEC-003 |
| tests | [tests/test_middleware_vec.cpp](../../embedded-inverter-blueprint-c/tests/test_middleware_vec.cpp) | UT-VEC-09 | 検証 | SPEC-VEC-005 |
| tests | [tests/test_middleware_vec.cpp](../../embedded-inverter-blueprint-c/tests/test_middleware_vec.cpp) | UT-VEC-10 | 検証 | SPEC-VEC-005 |
| tests | [tests/test_middleware_vec.cpp](../../embedded-inverter-blueprint-c/tests/test_middleware_vec.cpp) | UT-VEC-11 | 検証 | SPEC-VEC-006 |
| tests | [tests/test_middleware_vec.cpp](../../embedded-inverter-blueprint-c/tests/test_middleware_vec.cpp) | UT-VEC-12 | 検証 | SPEC-VEC-005 |
| tests | [tests/test_middleware_vec.cpp](../../embedded-inverter-blueprint-c/tests/test_middleware_vec.cpp) | UT-VEC-13 | 検証 | SPEC-VEC-007 |
| tests | [tests/test_middleware_vec.cpp](../../embedded-inverter-blueprint-c/tests/test_middleware_vec.cpp) | UT-VEC-14 | 検証 | SPEC-VEC-008 |
| tests | [tests/test_middleware_vec.cpp](../../embedded-inverter-blueprint-c/tests/test_middleware_vec.cpp) | UT-VEC-15 | 検証 | SPEC-VEC-011 |
| tests | [tests/test_middleware_vec.cpp](../../embedded-inverter-blueprint-c/tests/test_middleware_vec.cpp) | UT-VEC-16 | 検証 | SPEC-VEC-013 |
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
| tests | [tests/test_middleware_vf.cpp](../../embedded-inverter-blueprint-c/tests/test_middleware_vf.cpp) | UT-MW-15 | 検証 | SPEC-PROT-010 |
| tests | [tests/test_middleware_vf.cpp](../../embedded-inverter-blueprint-c/tests/test_middleware_vf.cpp) | UT-MW-16 | 検証 | SPEC-PROT-011 |
| tests | [tests/test_middleware_vf.cpp](../../embedded-inverter-blueprint-c/tests/test_middleware_vf.cpp) | UT-MW-17 | 検証 | SPEC-PROT-011 |
| tests | [tests/test_middleware_vf.cpp](../../embedded-inverter-blueprint-c/tests/test_middleware_vf.cpp) | UT-MW-18 | 検証 | SPEC-PROT-011, SPEC-PROT-012 |
| tests | [tests/test_middleware_vf.cpp](../../embedded-inverter-blueprint-c/tests/test_middleware_vf.cpp) | UT-MW-19 | 検証 | SPEC-PROT-012 |
| tests | [tests/test_sim_command.cpp](../../embedded-inverter-blueprint-c/tests/test_sim_command.cpp) | UT-SCMD-01 | 検証 | SPEC-SIM-007, SPEC-SIM-008 |
| tests | [tests/test_sim_command.cpp](../../embedded-inverter-blueprint-c/tests/test_sim_command.cpp) | UT-SCMD-02 | 検証 | SPEC-SIM-007 |
| tests | [tests/test_sim_command.cpp](../../embedded-inverter-blueprint-c/tests/test_sim_command.cpp) | UT-SCMD-03 | 検証 | SPEC-SIM-007 |
| tests | [tests/test_sim_command.cpp](../../embedded-inverter-blueprint-c/tests/test_sim_command.cpp) | UT-SCMD-04 | 検証 | SPEC-SIM-007 |
| tests | [tests/test_sim_command.cpp](../../embedded-inverter-blueprint-c/tests/test_sim_command.cpp) | UT-SCMD-05 | 検証 | SPEC-SIM-008 |
| tests | [tests/test_sim_command.cpp](../../embedded-inverter-blueprint-c/tests/test_sim_command.cpp) | UT-SCMD-06 | 検証 | SPEC-SIM-008 |
| tests | [tests/test_sim_command.cpp](../../embedded-inverter-blueprint-c/tests/test_sim_command.cpp) | UT-SCMD-07 | 検証 | SPEC-SIM-008 |
| tests | [tests/test_sim_command.cpp](../../embedded-inverter-blueprint-c/tests/test_sim_command.cpp) | UT-SCMD-09 | 検証 | SPEC-VEC-023 |
| tests | [tests/test_sim_command.cpp](../../embedded-inverter-blueprint-c/tests/test_sim_command.cpp) | UT-SCMD-10 | 検証 | SPEC-SIM-007, SPEC-VEC-023 |
| tests | [tests/test_sim_options.cpp](../../embedded-inverter-blueprint-c/tests/test_sim_options.cpp) | UT-OPT-01 | 検証 | SPEC-SIM-005, SPEC-SIM-006 |
| tests | [tests/test_sim_options.cpp](../../embedded-inverter-blueprint-c/tests/test_sim_options.cpp) | UT-OPT-02 | 検証 | SPEC-SIM-005, SPEC-SIM-006 |
| tests | [tests/test_sim_options.cpp](../../embedded-inverter-blueprint-c/tests/test_sim_options.cpp) | UT-OPT-03 | 検証 | SPEC-SIM-006 |
| tests | [tests/test_sim_options.cpp](../../embedded-inverter-blueprint-c/tests/test_sim_options.cpp) | UT-OPT-04 | 検証 | SPEC-SIM-006 |
| tests | [tests/test_sim_options.cpp](../../embedded-inverter-blueprint-c/tests/test_sim_options.cpp) | UT-OPT-05 | 検証 | SPEC-SIM-005 |
| tests | [tests/test_sim_options.cpp](../../embedded-inverter-blueprint-c/tests/test_sim_options.cpp) | UT-OPT-06 | 検証 | SPEC-SIM-006 |
| tests | [tests/test_sim_options.cpp](../../embedded-inverter-blueprint-c/tests/test_sim_options.cpp) | UT-OPT-07 | 検証 | SPEC-SIM-005 |
| tests | [tests/test_sim_options.cpp](../../embedded-inverter-blueprint-c/tests/test_sim_options.cpp) | UT-OPT-08 | 検証 | SPEC-SIM-007, SPEC-SIM-008 |
| tests | [tests/test_sim_options.cpp](../../embedded-inverter-blueprint-c/tests/test_sim_options.cpp) | UT-OPT-09 | 検証 | SPEC-SIM-007 |
| tests | [tests/test_sim_options.cpp](../../embedded-inverter-blueprint-c/tests/test_sim_options.cpp) | UT-OPT-10 | 検証 | SPEC-VEC-015 |
| tests | [tests/test_sim_realtime.cpp](../../embedded-inverter-blueprint-c/tests/test_sim_realtime.cpp) | ST-RT-01 | 検証 | SPEC-SIM-005, SPEC-SIM-006 |
| tests | [tests/test_sim_realtime.cpp](../../embedded-inverter-blueprint-c/tests/test_sim_realtime.cpp) | ST-RT-02 | 検証 | SPEC-SIM-005 |
| tests | [tests/test_sim_realtime.cpp](../../embedded-inverter-blueprint-c/tests/test_sim_realtime.cpp) | ST-RT-03 | 検証 | SPEC-SIM-006 |
| tests | [tests/test_sim_realtime.cpp](../../embedded-inverter-blueprint-c/tests/test_sim_realtime.cpp) | ST-RT-04 | 検証 | SPEC-SIM-007 |
| tests | [tests/test_sim_realtime.cpp](../../embedded-inverter-blueprint-c/tests/test_sim_realtime.cpp) | ST-RT-05 | 検証 | SPEC-SIM-008 |
| tests | [tests/test_sim_realtime.cpp](../../embedded-inverter-blueprint-c/tests/test_sim_realtime.cpp) | ST-RT-06 | 検証 | SPEC-SIM-007, SPEC-SIM-008 |
| tests | [tests/test_sim_scenario.cpp](../../embedded-inverter-blueprint-c/tests/test_sim_scenario.cpp) | ST-01 | 検証 | SPEC-CMD-001, SPEC-SIM-002, SPEC-SIM-003 |
| tests | [tests/test_sim_scenario.cpp](../../embedded-inverter-blueprint-c/tests/test_sim_scenario.cpp) | ST-02 | 検証 | SPEC-CMD-002, SPEC-CMD-003, SPEC-VF-001, SPEC-VF-005, SPEC-SIM-001, SPEC-SIM-002 |
| tests | [tests/test_sim_scenario.cpp](../../embedded-inverter-blueprint-c/tests/test_sim_scenario.cpp) | ST-03 | 検証 | SPEC-VF-002, SPEC-VF-007, SPEC-SIM-001 |
| tests | [tests/test_sim_scenario.cpp](../../embedded-inverter-blueprint-c/tests/test_sim_scenario.cpp) | ST-04 | 検証 | SPEC-PROT-002, SPEC-PROT-011, SPEC-SIM-001, SPEC-SIM-002 |
| tests | [tests/test_sim_scenario.cpp](../../embedded-inverter-blueprint-c/tests/test_sim_scenario.cpp) | ST-05 | 検証 | SPEC-PROT-002, SPEC-PROT-003, SPEC-PROT-005, SPEC-PROT-011 |
| tests | [tests/test_sim_scenario.cpp](../../embedded-inverter-blueprint-c/tests/test_sim_scenario.cpp) | ST-06 | 検証 | SPEC-PROT-007, SPEC-SIM-001, SPEC-SIM-002 |
| tests | [tests/test_sim_vector.cpp](../../embedded-inverter-blueprint-c/tests/test_sim_vector.cpp) | ST-07 | 検証 | SPEC-VEC-015, SPEC-VEC-017, SPEC-VEC-009, SPEC-VEC-012 |
| tests | [tests/test_sim_vector.cpp](../../embedded-inverter-blueprint-c/tests/test_sim_vector.cpp) | ST-08 | 検証 | SPEC-VEC-021, SPEC-VEC-013, SPEC-VEC-020, SPEC-VEC-023 |
| tests | [tests/test_sim_vector.cpp](../../embedded-inverter-blueprint-c/tests/test_sim_vector.cpp) | ST-09 | 検証 | SPEC-VEC-014, SPEC-VEC-019, SPEC-VEC-023, SPEC-CMD-006 |
| tests | [tests/test_stm32_inverter.cpp](../../embedded-inverter-blueprint-c/tests/test_stm32_inverter.cpp) | UT-STM-01 | 検証 | SPEC-HW-002 |
| tests | [tests/test_stm32_inverter.cpp](../../embedded-inverter-blueprint-c/tests/test_stm32_inverter.cpp) | UT-STM-02 | 検証 | SPEC-HW-005 |
| tests | [tests/test_stm32_inverter.cpp](../../embedded-inverter-blueprint-c/tests/test_stm32_inverter.cpp) | UT-STM-03 | 検証 | SPEC-HW-004 |
| tests | [tests/test_stm32_inverter.cpp](../../embedded-inverter-blueprint-c/tests/test_stm32_inverter.cpp) | UT-STM-04 | 検証 | SPEC-HW-007 |
| tests | [tests/test_stm32_inverter.cpp](../../embedded-inverter-blueprint-c/tests/test_stm32_inverter.cpp) | UT-STM-05 | 検証 | SPEC-HW-003, SPEC-HW-004, SPEC-HW-015 |
| tests | [tests/test_stm32_inverter.cpp](../../embedded-inverter-blueprint-c/tests/test_stm32_inverter.cpp) | UT-STM-06 | 検証 | SPEC-HW-006 |
| tests | [tests/test_stm32_inverter.cpp](../../embedded-inverter-blueprint-c/tests/test_stm32_inverter.cpp) | UT-STM-07 | 検証 | SPEC-HW-009 |
| tests | [tests/test_stm32_inverter.cpp](../../embedded-inverter-blueprint-c/tests/test_stm32_inverter.cpp) | UT-STM-08 | 検証 | SPEC-HW-002, SPEC-HW-003 |
| tests | [tests/test_stm32_inverter.cpp](../../embedded-inverter-blueprint-c/tests/test_stm32_inverter.cpp) | UT-STM-09 | 検証 | SPEC-HW-008 |
| tests | [tests/test_stm32_inverter.cpp](../../embedded-inverter-blueprint-c/tests/test_stm32_inverter.cpp) | UT-STM-10 | 検証 | SPEC-HW-007 |
| tests | [tests/test_stm32_inverter.cpp](../../embedded-inverter-blueprint-c/tests/test_stm32_inverter.cpp) | UT-STM-11 | 検証 | SPEC-HW-010 |
| tests | [tests/test_stm32_inverter.cpp](../../embedded-inverter-blueprint-c/tests/test_stm32_inverter.cpp) | UT-STM-12 | 検証 | SPEC-HW-010 |
| tests | [tests/test_stm32_inverter.cpp](../../embedded-inverter-blueprint-c/tests/test_stm32_inverter.cpp) | UT-STM-13 | 検証 | SPEC-HW-011 |
| tests | [tests/test_stm32_inverter.cpp](../../embedded-inverter-blueprint-c/tests/test_stm32_inverter.cpp) | UT-STM-14 | 検証 | SPEC-HW-001, SPEC-HW-008 |
| tests | [tests/test_stm32_inverter.cpp](../../embedded-inverter-blueprint-c/tests/test_stm32_inverter.cpp) | UT-STM-15 | 検証 | SPEC-HW-016 |
| tests | [tests/test_stm32_inverter.cpp](../../embedded-inverter-blueprint-c/tests/test_stm32_inverter.cpp) | UT-STM-16 | 検証 | SPEC-HW-016, SPEC-PROT-009 |
| tests | [tests/test_stm32_inverter.cpp](../../embedded-inverter-blueprint-c/tests/test_stm32_inverter.cpp) | UT-STM-17 | 検証 | SPEC-HW-014 |

### Rust 版

| モジュール | ファイル | 関数・テスト | 種別 | 仕様 |
|---|---|---|---|---|
| 01_app | [crates/01_app/Cargo.toml](../../embedded-inverter-blueprint-rs/crates/01_app/Cargo.toml) | Cargo.toml | 実装 | SPEC-ARCH-002 |
| 01_app | [crates/01_app/src/control_task.rs](../../embedded-inverter-blueprint-rs/crates/01_app/src/control_task.rs) | TimingMeter::enter | 実装 | SPEC-TASK-002 |
| 01_app | [crates/01_app/src/control_task.rs](../../embedded-inverter-blueprint-rs/crates/01_app/src/control_task.rs) | TimingMeter::result | 実装 | SPEC-TASK-002 |
| 01_app | [crates/01_app/src/control_task.rs](../../embedded-inverter-blueprint-rs/crates/01_app/src/control_task.rs) | ControlTask::lock | 実装 | SPEC-TASK-003, SPEC-TASK-004 |
| 01_app | [crates/01_app/src/control_task.rs](../../embedded-inverter-blueprint-rs/crates/01_app/src/control_task.rs) | ControlTask::install | 実装 | SPEC-TASK-005 |
| 01_app | [crates/01_app/src/control_task.rs](../../embedded-inverter-blueprint-rs/crates/01_app/src/control_task.rs) | ControlTask::on_timer | 実装 | SPEC-TASK-001, SPEC-TASK-002, SPEC-TASK-003, SPEC-TASK-005 |
| 01_app | [crates/01_app/src/control_task.rs](../../embedded-inverter-blueprint-rs/crates/01_app/src/control_task.rs) | ControlTask::with | 実装 | SPEC-TASK-003, SPEC-TASK-005 |
| 01_app | [crates/01_app/src/control_task.rs](../../embedded-inverter-blueprint-rs/crates/01_app/src/control_task.rs) | ControlTask::timing | 実装 | SPEC-TASK-002, SPEC-TASK-003 |
| 01_app | [crates/01_app/src/control_task.rs](../../embedded-inverter-blueprint-rs/crates/01_app/src/control_task.rs) | ControlTask::reset_timing | 実装 | SPEC-TASK-002, SPEC-TASK-003 |
| 01_app | [crates/01_app/src/control_task.rs](../../embedded-inverter-blueprint-rs/crates/01_app/src/control_task.rs) | UT-TASK-01 | 検証 | SPEC-TASK-001 |
| 01_app | [crates/01_app/src/control_task.rs](../../embedded-inverter-blueprint-rs/crates/01_app/src/control_task.rs) | UT-TASK-02 | 検証 | SPEC-TASK-005 |
| 01_app | [crates/01_app/src/control_task.rs](../../embedded-inverter-blueprint-rs/crates/01_app/src/control_task.rs) | UT-TASK-03 | 検証 | SPEC-TASK-002 |
| 01_app | [crates/01_app/src/control_task.rs](../../embedded-inverter-blueprint-rs/crates/01_app/src/control_task.rs) | UT-TASK-04 | 検証 | SPEC-TASK-002 |
| 01_app | [crates/01_app/src/control_task.rs](../../embedded-inverter-blueprint-rs/crates/01_app/src/control_task.rs) | UT-TASK-05 | 検証 | SPEC-TASK-002 |
| 01_app | [crates/01_app/src/control_task.rs](../../embedded-inverter-blueprint-rs/crates/01_app/src/control_task.rs) | UT-TASK-06 | 検証 | SPEC-TASK-004 |
| 01_app | [crates/01_app/src/control_task.rs](../../embedded-inverter-blueprint-rs/crates/01_app/src/control_task.rs) | UT-TASK-07 | 検証 | SPEC-TASK-003 |
| 01_app | [crates/01_app/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs) | 01_app (crate) | 実装 | SPEC-ARCH-003 |
| 01_app | [crates/01_app/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs) | InverterState::as_str | 実装 | SPEC-CMD-008 |
| 01_app | [crates/01_app/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs) | InverterApp::new | 実装 | SPEC-CMD-001, SPEC-PROT-012 |
| 01_app | [crates/01_app/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs) | InverterApp::start | 実装 | SPEC-CMD-002, SPEC-PROT-006 |
| 01_app | [crates/01_app/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs) | InverterApp::stop | 実装 | SPEC-CMD-005 |
| 01_app | [crates/01_app/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs) | InverterApp::reset_fault | 実装 | SPEC-PROT-008 |
| 01_app | [crates/01_app/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs) | InverterApp::tick | 実装 | SPEC-CMD-002, SPEC-CMD-003, SPEC-CMD-004, SPEC-PROT-001, SPEC-PROT-003, SPEC-PROT-004, SPEC-PROT-005, SPEC-PROT-007, SPEC-PROT-009, SPEC-PROT-011, SPEC-PROT-012 |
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
| 01_app | [crates/01_app/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs) | UT-APP-08 | 検証 | SPEC-PROT-003, SPEC-PROT-004, SPEC-PROT-005, SPEC-PROT-011 |
| 01_app | [crates/01_app/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs) | UT-APP-09 | 検証 | SPEC-PROT-002, SPEC-PROT-003 |
| 01_app | [crates/01_app/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs) | UT-APP-10 | 検証 | SPEC-PROT-003 |
| 01_app | [crates/01_app/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs) | UT-APP-11 | 検証 | SPEC-PROT-002 |
| 01_app | [crates/01_app/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs) | UT-APP-12 | 検証 | SPEC-PROT-006, SPEC-PROT-007 |
| 01_app | [crates/01_app/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs) | UT-APP-13 | 検証 | SPEC-PROT-008 |
| 01_app | [crates/01_app/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs) | UT-APP-14 | 検証 | SPEC-PROT-008 |
| 01_app | [crates/01_app/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs) | UT-APP-15 | 検証 | SPEC-CMD-008 |
| 01_app | [crates/01_app/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs) | UT-APP-16 | 検証 | SPEC-PROT-008 |
| 01_app | [crates/01_app/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs) | UT-APP-17 | 検証 | SPEC-CMD-004 |
| 01_app | [crates/01_app/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs) | UT-APP-18 | 検証 | SPEC-PROT-009 |
| 01_app | [crates/01_app/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs) | UT-APP-19 | 検証 | SPEC-PROT-009 |
| 01_app | [crates/01_app/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs) | UT-APP-20 | 検証 | SPEC-PROT-010, SPEC-PROT-008 |
| 01_app | [crates/01_app/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs) | UT-APP-21 | 検証 | SPEC-PROT-011, SPEC-PROT-012 |
| 01_app | [crates/01_app/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/01_app/src/lib.rs) | UT-APP-22 | 検証 | SPEC-PROT-012, SPEC-PROT-009 |
| 01_app | [crates/01_app/src/vector.rs](../../embedded-inverter-blueprint-rs/crates/01_app/src/vector.rs) | SpeedRamp::step | 実装 | SPEC-VEC-012 |
| 01_app | [crates/01_app/src/vector.rs](../../embedded-inverter-blueprint-rs/crates/01_app/src/vector.rs) | VectorApp::new | 実装 | SPEC-CMD-001, SPEC-VEC-005, SPEC-PROT-012 |
| 01_app | [crates/01_app/src/vector.rs](../../embedded-inverter-blueprint-rs/crates/01_app/src/vector.rs) | VectorApp::start | 実装 | SPEC-CMD-002, SPEC-PROT-006, SPEC-VEC-012 |
| 01_app | [crates/01_app/src/vector.rs](../../embedded-inverter-blueprint-rs/crates/01_app/src/vector.rs) | VectorApp::stop | 実装 | SPEC-CMD-005, SPEC-VEC-014 |
| 01_app | [crates/01_app/src/vector.rs](../../embedded-inverter-blueprint-rs/crates/01_app/src/vector.rs) | VectorApp::reset_fault | 実装 | SPEC-PROT-008 |
| 01_app | [crates/01_app/src/vector.rs](../../embedded-inverter-blueprint-rs/crates/01_app/src/vector.rs) | VectorApp::tick | 実装 | SPEC-CMD-002, SPEC-CMD-003, SPEC-CMD-004, SPEC-PROT-001, SPEC-PROT-003, SPEC-PROT-004, SPEC-PROT-005, SPEC-PROT-007, SPEC-PROT-009, SPEC-PROT-011, SPEC-PROT-012, SPEC-VEC-009, SPEC-VEC-010, SPEC-VEC-016 |
| 01_app | [crates/01_app/src/vector.rs](../../embedded-inverter-blueprint-rs/crates/01_app/src/vector.rs) | VectorApp::handle_run | 実装 | SPEC-CMD-003, SPEC-CMD-006, SPEC-VEC-009, SPEC-VEC-010, SPEC-VEC-012, SPEC-VEC-014 |
| 01_app | [crates/01_app/src/vector.rs](../../embedded-inverter-blueprint-rs/crates/01_app/src/vector.rs) | VectorApp::shutdown_output | 実装 | SPEC-CMD-006, SPEC-PROT-003 |
| 01_app | [crates/01_app/src/vector.rs](../../embedded-inverter-blueprint-rs/crates/01_app/src/vector.rs) | VectorApp::state | 実装 | SPEC-CMD-007 |
| 01_app | [crates/01_app/src/vector.rs](../../embedded-inverter-blueprint-rs/crates/01_app/src/vector.rs) | VectorApp::freq_hz | 実装 | SPEC-CMD-007, SPEC-VEC-017 |
| 01_app | [crates/01_app/src/vector.rs](../../embedded-inverter-blueprint-rs/crates/01_app/src/vector.rs) | VectorApp::speed_hz | 実装 | SPEC-VEC-017 |
| 01_app | [crates/01_app/src/vector.rs](../../embedded-inverter-blueprint-rs/crates/01_app/src/vector.rs) | VectorApp::voltage_v | 実装 | SPEC-CMD-007, SPEC-VEC-017 |
| 01_app | [crates/01_app/src/vector.rs](../../embedded-inverter-blueprint-rs/crates/01_app/src/vector.rs) | VectorApp::current_a | 実装 | SPEC-CMD-007, SPEC-VEC-017 |
| 01_app | [crates/01_app/src/vector.rs](../../embedded-inverter-blueprint-rs/crates/01_app/src/vector.rs) | VectorApp::current_dq | 実装 | SPEC-VEC-017 |
| 01_app | [crates/01_app/src/vector.rs](../../embedded-inverter-blueprint-rs/crates/01_app/src/vector.rs) | UT-AVEC-01 | 検証 | SPEC-CMD-001 |
| 01_app | [crates/01_app/src/vector.rs](../../embedded-inverter-blueprint-rs/crates/01_app/src/vector.rs) | UT-AVEC-02 | 検証 | SPEC-CMD-002, SPEC-VEC-009, SPEC-VEC-010, SPEC-VEC-012 |
| 01_app | [crates/01_app/src/vector.rs](../../embedded-inverter-blueprint-rs/crates/01_app/src/vector.rs) | UT-AVEC-03 | 検証 | SPEC-VEC-010, SPEC-VEC-011, SPEC-VEC-017 |
| 01_app | [crates/01_app/src/vector.rs](../../embedded-inverter-blueprint-rs/crates/01_app/src/vector.rs) | UT-AVEC-04 | 検証 | SPEC-VEC-016, SPEC-PROT-001, SPEC-PROT-003, SPEC-PROT-010, SPEC-PROT-011 |
| 01_app | [crates/01_app/src/vector.rs](../../embedded-inverter-blueprint-rs/crates/01_app/src/vector.rs) | UT-AVEC-05 | 検証 | SPEC-PROT-009 |
| 01_app | [crates/01_app/src/vector.rs](../../embedded-inverter-blueprint-rs/crates/01_app/src/vector.rs) | UT-AVEC-06 | 検証 | SPEC-CMD-005, SPEC-CMD-006, SPEC-VEC-014 |
| 01_app | [crates/01_app/src/vector.rs](../../embedded-inverter-blueprint-rs/crates/01_app/src/vector.rs) | UT-AVEC-07 | 検証 | SPEC-PROT-006, SPEC-PROT-008, SPEC-VEC-005 |
| 01_app | [crates/01_app/src/vector.rs](../../embedded-inverter-blueprint-rs/crates/01_app/src/vector.rs) | UT-AVEC-08 | 検証 | SPEC-VEC-007, SPEC-VEC-010 |
| 02_middleware | [crates/02_middleware/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs) | 02_middleware (crate) | 実装 | SPEC-ARCH-003 |
| 02_middleware | [crates/02_middleware/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs) | ControlVf::new | 実装 | SPEC-CMD-001 |
| 02_middleware | [crates/02_middleware/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs) | ControlVf::reset | 実装 | SPEC-PROT-005 |
| 02_middleware | [crates/02_middleware/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs) | ControlVf::set_target | 実装 | SPEC-CMD-002, SPEC-CMD-005 |
| 02_middleware | [crates/02_middleware/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs) | ControlVf::freq_hz | 実装 | SPEC-CMD-007 |
| 02_middleware | [crates/02_middleware/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs) | ControlVf::ramp_step | 実装 | SPEC-VF-005, SPEC-VF-006, SPEC-VF-007, SPEC-VF-008 |
| 02_middleware | [crates/02_middleware/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs) | calc_voltage | 実装 | SPEC-VF-001, SPEC-VF-002, SPEC-VF-003 |
| 02_middleware | [crates/02_middleware/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs) | is_overcurrent | 実装 | SPEC-PROT-002, SPEC-PROT-010 |
| 02_middleware | [crates/02_middleware/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs) | OcFilter::new | 実装 | SPEC-PROT-012 |
| 02_middleware | [crates/02_middleware/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs) | OcFilter::reset | 実装 | SPEC-PROT-012 |
| 02_middleware | [crates/02_middleware/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs) | OcFilter::update | 実装 | SPEC-PROT-011, SPEC-PROT-012 |
| 02_middleware | [crates/02_middleware/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs) | OcFilter::count | 実装 | SPEC-PROT-011 |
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
| 02_middleware | [crates/02_middleware/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs) | UT-MW-15 | 検証 | SPEC-PROT-010 |
| 02_middleware | [crates/02_middleware/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs) | UT-MW-16 | 検証 | SPEC-PROT-011 |
| 02_middleware | [crates/02_middleware/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs) | UT-MW-17 | 検証 | SPEC-PROT-011 |
| 02_middleware | [crates/02_middleware/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs) | UT-MW-18 | 検証 | SPEC-PROT-011, SPEC-PROT-012 |
| 02_middleware | [crates/02_middleware/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/lib.rs) | UT-MW-19 | 検証 | SPEC-PROT-012 |
| 02_middleware | [crates/02_middleware/src/vector.rs](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/vector.rs) | SinCos::new | 実装 | SPEC-VEC-004 |
| 02_middleware | [crates/02_middleware/src/vector.rs](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/vector.rs) | magnitude | 実装 | SPEC-VEC-004 |
| 02_middleware | [crates/02_middleware/src/vector.rs](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/vector.rs) | clarke | 実装 | SPEC-VEC-001 |
| 02_middleware | [crates/02_middleware/src/vector.rs](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/vector.rs) | inv_clarke | 実装 | SPEC-VEC-003 |
| 02_middleware | [crates/02_middleware/src/vector.rs](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/vector.rs) | park | 実装 | SPEC-VEC-002 |
| 02_middleware | [crates/02_middleware/src/vector.rs](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/vector.rs) | inv_park | 実装 | SPEC-VEC-003 |
| 02_middleware | [crates/02_middleware/src/vector.rs](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/vector.rs) | VectorController::new | 実装 | SPEC-VEC-005 |
| 02_middleware | [crates/02_middleware/src/vector.rs](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/vector.rs) | VectorController::reset | 実装 | SPEC-VEC-005 |
| 02_middleware | [crates/02_middleware/src/vector.rs](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/vector.rs) | VectorController::update_speed | 実装 | SPEC-VEC-011 |
| 02_middleware | [crates/02_middleware/src/vector.rs](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/vector.rs) | VectorController::speed_pi | 実装 | SPEC-VEC-013 |
| 02_middleware | [crates/02_middleware/src/vector.rs](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/vector.rs) | VectorController::current_pi | 実装 | SPEC-VEC-005, SPEC-VEC-006, SPEC-VEC-007, SPEC-VEC-008 |
| 02_middleware | [crates/02_middleware/src/vector.rs](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/vector.rs) | UT-VEC-01 | 検証 | SPEC-VEC-004 |
| 02_middleware | [crates/02_middleware/src/vector.rs](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/vector.rs) | UT-VEC-02 | 検証 | SPEC-VEC-004 |
| 02_middleware | [crates/02_middleware/src/vector.rs](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/vector.rs) | UT-VEC-03 | 検証 | SPEC-VEC-004 |
| 02_middleware | [crates/02_middleware/src/vector.rs](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/vector.rs) | UT-VEC-04 | 検証 | SPEC-VEC-001 |
| 02_middleware | [crates/02_middleware/src/vector.rs](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/vector.rs) | UT-VEC-05 | 検証 | SPEC-VEC-003 |
| 02_middleware | [crates/02_middleware/src/vector.rs](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/vector.rs) | UT-VEC-06 | 検証 | SPEC-VEC-002 |
| 02_middleware | [crates/02_middleware/src/vector.rs](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/vector.rs) | UT-VEC-07 | 検証 | SPEC-VEC-003 |
| 02_middleware | [crates/02_middleware/src/vector.rs](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/vector.rs) | UT-VEC-08 | 検証 | SPEC-VEC-001, SPEC-VEC-002, SPEC-VEC-003 |
| 02_middleware | [crates/02_middleware/src/vector.rs](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/vector.rs) | UT-VEC-09 | 検証 | SPEC-VEC-005 |
| 02_middleware | [crates/02_middleware/src/vector.rs](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/vector.rs) | UT-VEC-10 | 検証 | SPEC-VEC-005 |
| 02_middleware | [crates/02_middleware/src/vector.rs](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/vector.rs) | UT-VEC-11 | 検証 | SPEC-VEC-006 |
| 02_middleware | [crates/02_middleware/src/vector.rs](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/vector.rs) | UT-VEC-12 | 検証 | SPEC-VEC-005 |
| 02_middleware | [crates/02_middleware/src/vector.rs](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/vector.rs) | UT-VEC-13 | 検証 | SPEC-VEC-007 |
| 02_middleware | [crates/02_middleware/src/vector.rs](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/vector.rs) | UT-VEC-14 | 検証 | SPEC-VEC-008 |
| 02_middleware | [crates/02_middleware/src/vector.rs](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/vector.rs) | UT-VEC-15 | 検証 | SPEC-VEC-011 |
| 02_middleware | [crates/02_middleware/src/vector.rs](../../embedded-inverter-blueprint-rs/crates/02_middleware/src/vector.rs) | UT-VEC-16 | 検証 | SPEC-VEC-013 |
| 02_middleware | [crates/02_middleware/tests/properties.rs](../../embedded-inverter-blueprint-rs/crates/02_middleware/tests/properties.rs) | UT-PBT-01 | 検証 | SPEC-VF-007, SPEC-VF-008 |
| 02_middleware | [crates/02_middleware/tests/properties.rs](../../embedded-inverter-blueprint-rs/crates/02_middleware/tests/properties.rs) | UT-PBT-02 | 検証 | SPEC-VF-005, SPEC-VF-006 |
| 02_middleware | [crates/02_middleware/tests/properties.rs](../../embedded-inverter-blueprint-rs/crates/02_middleware/tests/properties.rs) | UT-PBT-03 | 検証 | SPEC-VF-007, SPEC-VF-008 |
| 02_middleware | [crates/02_middleware/tests/properties.rs](../../embedded-inverter-blueprint-rs/crates/02_middleware/tests/properties.rs) | UT-PBT-04 | 検証 | SPEC-VF-002, SPEC-VF-003 |
| 02_middleware | [crates/02_middleware/tests/properties.rs](../../embedded-inverter-blueprint-rs/crates/02_middleware/tests/properties.rs) | UT-PBT-05 | 検証 | SPEC-VF-001, SPEC-VF-002 |
| 02_middleware | [crates/02_middleware/tests/properties.rs](../../embedded-inverter-blueprint-rs/crates/02_middleware/tests/properties.rs) | UT-PBT-06 | 検証 | SPEC-PROT-002 |
| 03_hal | [crates/03_hal/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/03_hal/src/lib.rs) | 03_hal (crate) | 実装 | SPEC-ARCH-003 |
| 03_hal | [crates/03_hal/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/03_hal/src/lib.rs) | HalInverter | 実装 | SPEC-ARCH-001 |
| 03_hal | [crates/03_hal/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/03_hal/src/lib.rs) | poll_hw_trip | 実装 | SPEC-PROT-009 |
| 03_hal | [crates/03_hal/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/03_hal/src/lib.rs) | HalVectorInverter | 実装 | SPEC-ARCH-001 |
| 04_driver_sim | [crates/04_driver_sim/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/04_driver_sim/src/lib.rs) | SimMotor::set_resistance | 実装 | SPEC-SIM-002 |
| 04_driver_sim | [crates/04_driver_sim/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/04_driver_sim/src/lib.rs) | SimMotor::step | 実装 | SPEC-SIM-001 |
| 04_driver_sim | [crates/04_driver_sim/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/04_driver_sim/src/lib.rs) | impl HalInverter for SimMotor | 実装 | SPEC-ARCH-001 |
| 04_driver_sim | [crates/04_driver_sim/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/04_driver_sim/src/lib.rs) | SimMotor::gate_shutdown | 実装 | SPEC-SIM-001 |
| 04_driver_sim | [crates/04_driver_sim/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/04_driver_sim/src/lib.rs) | UT-DRV-01 | 検証 | SPEC-SIM-001 |
| 04_driver_sim | [crates/04_driver_sim/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/04_driver_sim/src/lib.rs) | UT-DRV-02 | 検証 | SPEC-SIM-001 |
| 04_driver_sim | [crates/04_driver_sim/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/04_driver_sim/src/lib.rs) | UT-DRV-03 | 検証 | SPEC-SIM-002 |
| 04_driver_sim | [crates/04_driver_sim/src/pmsm.rs](../../embedded-inverter-blueprint-rs/crates/04_driver_sim/src/pmsm.rs) | SimPmsm::new | 実装 | SPEC-VEC-018 |
| 04_driver_sim | [crates/04_driver_sim/src/pmsm.rs](../../embedded-inverter-blueprint-rs/crates/04_driver_sim/src/pmsm.rs) | SimPmsm::set_load_torque | 実装 | SPEC-VEC-020 |
| 04_driver_sim | [crates/04_driver_sim/src/pmsm.rs](../../embedded-inverter-blueprint-rs/crates/04_driver_sim/src/pmsm.rs) | SimPmsm::torque_nm | 実装 | SPEC-VEC-018 |
| 04_driver_sim | [crates/04_driver_sim/src/pmsm.rs](../../embedded-inverter-blueprint-rs/crates/04_driver_sim/src/pmsm.rs) | SimPmsm::step | 実装 | SPEC-VEC-018, SPEC-VEC-019, SPEC-VEC-020 |
| 04_driver_sim | [crates/04_driver_sim/src/pmsm.rs](../../embedded-inverter-blueprint-rs/crates/04_driver_sim/src/pmsm.rs) | impl HalVectorInverter for SimPmsm | 実装 | SPEC-ARCH-001, SPEC-VEC-018 |
| 04_driver_sim | [crates/04_driver_sim/src/pmsm.rs](../../embedded-inverter-blueprint-rs/crates/04_driver_sim/src/pmsm.rs) | SimPmsm::gate_shutdown | 実装 | SPEC-VEC-019 |
| 04_driver_sim | [crates/04_driver_sim/src/pmsm.rs](../../embedded-inverter-blueprint-rs/crates/04_driver_sim/src/pmsm.rs) | UT-PMSM-01 | 検証 | SPEC-VEC-018 |
| 04_driver_sim | [crates/04_driver_sim/src/pmsm.rs](../../embedded-inverter-blueprint-rs/crates/04_driver_sim/src/pmsm.rs) | UT-PMSM-02 | 検証 | SPEC-VEC-018 |
| 04_driver_sim | [crates/04_driver_sim/src/pmsm.rs](../../embedded-inverter-blueprint-rs/crates/04_driver_sim/src/pmsm.rs) | UT-PMSM-03 | 検証 | SPEC-VEC-018 |
| 04_driver_sim | [crates/04_driver_sim/src/pmsm.rs](../../embedded-inverter-blueprint-rs/crates/04_driver_sim/src/pmsm.rs) | UT-PMSM-04 | 検証 | SPEC-VEC-018 |
| 04_driver_sim | [crates/04_driver_sim/src/pmsm.rs](../../embedded-inverter-blueprint-rs/crates/04_driver_sim/src/pmsm.rs) | UT-PMSM-05 | 検証 | SPEC-VEC-021 |
| 04_driver_sim | [crates/04_driver_sim/src/pmsm.rs](../../embedded-inverter-blueprint-rs/crates/04_driver_sim/src/pmsm.rs) | UT-PMSM-06 | 検証 | SPEC-VEC-019, SPEC-VEC-020 |
| 04_driver_sim | [crates/04_driver_sim/src/pmsm.rs](../../embedded-inverter-blueprint-rs/crates/04_driver_sim/src/pmsm.rs) | UT-PMSM-07 | 検証 | SPEC-VEC-020 |
| 04_driver_stm32 | [crates/04_driver_stm32/Cargo.toml](../../embedded-inverter-blueprint-rs/crates/04_driver_stm32/Cargo.toml) | Cargo.toml | 実装 | SPEC-HW-001 |
| 04_driver_stm32 | [crates/04_driver_stm32/src/calc.rs](../../embedded-inverter-blueprint-rs/crates/04_driver_stm32/src/calc.rs) | duty | 実装 | SPEC-HW-002, SPEC-HW-005 |
| 04_driver_stm32 | [crates/04_driver_stm32/src/calc.rs](../../embedded-inverter-blueprint-rs/crates/04_driver_stm32/src/calc.rs) | peak_current | 実装 | SPEC-HW-007 |
| 04_driver_stm32 | [crates/04_driver_stm32/src/calc.rs](../../embedded-inverter-blueprint-rs/crates/04_driver_stm32/src/calc.rs) | dead_time_code | 実装 | SPEC-HW-004 |
| 04_driver_stm32 | [crates/04_driver_stm32/src/calc.rs](../../embedded-inverter-blueprint-rs/crates/04_driver_stm32/src/calc.rs) | UT-STM-01 | 検証 | SPEC-HW-002 |
| 04_driver_stm32 | [crates/04_driver_stm32/src/calc.rs](../../embedded-inverter-blueprint-rs/crates/04_driver_stm32/src/calc.rs) | UT-STM-02 | 検証 | SPEC-HW-005 |
| 04_driver_stm32 | [crates/04_driver_stm32/src/calc.rs](../../embedded-inverter-blueprint-rs/crates/04_driver_stm32/src/calc.rs) | UT-STM-03 | 検証 | SPEC-HW-007 |
| 04_driver_stm32 | [crates/04_driver_stm32/src/calc.rs](../../embedded-inverter-blueprint-rs/crates/04_driver_stm32/src/calc.rs) | UT-STM-15 | 検証 | SPEC-HW-004 |
| 04_driver_stm32 | [crates/04_driver_stm32/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/04_driver_stm32/src/lib.rs) | Config::is_valid | 実装 | SPEC-HW-013 |
| 04_driver_stm32 | [crates/04_driver_stm32/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/04_driver_stm32/src/lib.rs) | new | 実装 | SPEC-HW-009, SPEC-HW-013 |
| 04_driver_stm32 | [crates/04_driver_stm32/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/04_driver_stm32/src/lib.rs) | set_frequency | 実装 | SPEC-HW-011, SPEC-HW-012 |
| 04_driver_stm32 | [crates/04_driver_stm32/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/04_driver_stm32/src/lib.rs) | on_pwm_update | 実装 | SPEC-HW-002, SPEC-HW-012, SPEC-HW-017 |
| 04_driver_stm32 | [crates/04_driver_stm32/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/04_driver_stm32/src/lib.rs) | write_duty | 実装 | SPEC-HW-002 |
| 04_driver_stm32 | [crates/04_driver_stm32/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/04_driver_stm32/src/lib.rs) | impl HalInverter for Stm32Inverter | 実装 | SPEC-HW-001 |
| 04_driver_stm32 | [crates/04_driver_stm32/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/04_driver_stm32/src/lib.rs) | set_pwm_voltage | 実装 | SPEC-HW-002, SPEC-HW-008, SPEC-HW-011, SPEC-HW-016, SPEC-HW-017 |
| 04_driver_stm32 | [crates/04_driver_stm32/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/04_driver_stm32/src/lib.rs) | read_current_a | 実装 | SPEC-HW-007, SPEC-HW-014, SPEC-HW-017 |
| 04_driver_stm32 | [crates/04_driver_stm32/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/04_driver_stm32/src/lib.rs) | gate_shutdown | 実装 | SPEC-HW-008, SPEC-HW-017 |
| 04_driver_stm32 | [crates/04_driver_stm32/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/04_driver_stm32/src/lib.rs) | poll_hw_trip | 実装 | SPEC-HW-016 |
| 04_driver_stm32 | [crates/04_driver_stm32/src/tests.rs](../../embedded-inverter-blueprint-rs/crates/04_driver_stm32/src/tests.rs) | UT-STM-04 | 検証 | SPEC-HW-009 |
| 04_driver_stm32 | [crates/04_driver_stm32/src/tests.rs](../../embedded-inverter-blueprint-rs/crates/04_driver_stm32/src/tests.rs) | UT-STM-05 | 検証 | SPEC-HW-002 |
| 04_driver_stm32 | [crates/04_driver_stm32/src/tests.rs](../../embedded-inverter-blueprint-rs/crates/04_driver_stm32/src/tests.rs) | UT-STM-06 | 検証 | SPEC-HW-012 |
| 04_driver_stm32 | [crates/04_driver_stm32/src/tests.rs](../../embedded-inverter-blueprint-rs/crates/04_driver_stm32/src/tests.rs) | UT-STM-07 | 検証 | SPEC-HW-008 |
| 04_driver_stm32 | [crates/04_driver_stm32/src/tests.rs](../../embedded-inverter-blueprint-rs/crates/04_driver_stm32/src/tests.rs) | UT-STM-08 | 検証 | SPEC-HW-007 |
| 04_driver_stm32 | [crates/04_driver_stm32/src/tests.rs](../../embedded-inverter-blueprint-rs/crates/04_driver_stm32/src/tests.rs) | UT-STM-09 | 検証 | SPEC-HW-011 |
| 04_driver_stm32 | [crates/04_driver_stm32/src/tests.rs](../../embedded-inverter-blueprint-rs/crates/04_driver_stm32/src/tests.rs) | UT-STM-10 | 検証 | SPEC-HW-013 |
| 04_driver_stm32 | [crates/04_driver_stm32/src/tests.rs](../../embedded-inverter-blueprint-rs/crates/04_driver_stm32/src/tests.rs) | UT-STM-11 | 検証 | SPEC-HW-014, SPEC-HW-017 |
| 04_driver_stm32 | [crates/04_driver_stm32/src/tests.rs](../../embedded-inverter-blueprint-rs/crates/04_driver_stm32/src/tests.rs) | UT-STM-12 | 検証 | SPEC-HW-001, SPEC-HW-008 |
| 04_driver_stm32 | [crates/04_driver_stm32/src/tests.rs](../../embedded-inverter-blueprint-rs/crates/04_driver_stm32/src/tests.rs) | UT-STM-13 | 検証 | SPEC-HW-016 |
| 04_driver_stm32 | [crates/04_driver_stm32/src/tests.rs](../../embedded-inverter-blueprint-rs/crates/04_driver_stm32/src/tests.rs) | UT-STM-14 | 検証 | SPEC-HW-016, SPEC-PROT-009 |
| app_main | [crates/app_main/src/command.rs](../../embedded-inverter-blueprint-rs/crates/app_main/src/command.rs) | apply | 実装 | SPEC-SIM-007 |
| app_main | [crates/app_main/src/command.rs](../../embedded-inverter-blueprint-rs/crates/app_main/src/command.rs) | apply_vec | 実装 | SPEC-SIM-007, SPEC-VEC-023 |
| app_main | [crates/app_main/src/command.rs](../../embedded-inverter-blueprint-rs/crates/app_main/src/command.rs) | Script::next | 実装 | SPEC-SIM-007, SPEC-SIM-008 |
| app_main | [crates/app_main/src/command.rs](../../embedded-inverter-blueprint-rs/crates/app_main/src/command.rs) | load_script | 実装 | SPEC-SIM-008 |
| app_main | [crates/app_main/src/command.rs](../../embedded-inverter-blueprint-rs/crates/app_main/src/command.rs) | UT-SCMD-04 | 検証 | SPEC-SIM-007 |
| app_main | [crates/app_main/src/command.rs](../../embedded-inverter-blueprint-rs/crates/app_main/src/command.rs) | UT-SCMD-05 | 検証 | SPEC-SIM-008 |
| app_main | [crates/app_main/src/command.rs](../../embedded-inverter-blueprint-rs/crates/app_main/src/command.rs) | UT-SCMD-06 | 検証 | SPEC-SIM-008 |
| app_main | [crates/app_main/src/command.rs](../../embedded-inverter-blueprint-rs/crates/app_main/src/command.rs) | UT-SCMD-07 | 検証 | SPEC-SIM-008 |
| app_main | [crates/app_main/src/command.rs](../../embedded-inverter-blueprint-rs/crates/app_main/src/command.rs) | UT-SCMD-10 | 検証 | SPEC-SIM-007, SPEC-VEC-023 |
| app_main | [crates/app_main/src/main.rs](../../embedded-inverter-blueprint-rs/crates/app_main/src/main.rs) | Target::apply | 実装 | SPEC-SIM-007, SPEC-VEC-023 |
| app_main | [crates/app_main/src/main.rs](../../embedded-inverter-blueprint-rs/crates/app_main/src/main.rs) | Target::run_row | 実装 | SPEC-SIM-003, SPEC-VEC-010, SPEC-VEC-017, SPEC-VEC-018 |
| app_main | [crates/app_main/src/main.rs](../../embedded-inverter-blueprint-rs/crates/app_main/src/main.rs) | load_scenario | 実装 | SPEC-SIM-002, SPEC-SIM-008 |
| app_main | [crates/app_main/src/main.rs](../../embedded-inverter-blueprint-rs/crates/app_main/src/main.rs) | spawn_stdin_reader | 実装 | SPEC-SIM-007 |
| app_main | [crates/app_main/src/main.rs](../../embedded-inverter-blueprint-rs/crates/app_main/src/main.rs) | apply_commands | 実装 | SPEC-SIM-007 |
| app_main | [crates/app_main/src/main.rs](../../embedded-inverter-blueprint-rs/crates/app_main/src/main.rs) | run | 実装 | SPEC-SIM-002, SPEC-SIM-003, SPEC-SIM-005, SPEC-SIM-006, SPEC-SIM-007, SPEC-VEC-015, SPEC-VEC-017 |
| app_main | [crates/app_main/src/options.rs](../../embedded-inverter-blueprint-rs/crates/app_main/src/options.rs) | SimOptions::last_step | 実装 | SPEC-SIM-006 |
| app_main | [crates/app_main/src/options.rs](../../embedded-inverter-blueprint-rs/crates/app_main/src/options.rs) | parse | 実装 | SPEC-SIM-005, SPEC-SIM-006, SPEC-SIM-007, SPEC-SIM-008, SPEC-VEC-015 |
| app_main | [crates/app_main/src/options.rs](../../embedded-inverter-blueprint-rs/crates/app_main/src/options.rs) | UT-OPT-01 | 検証 | SPEC-SIM-005, SPEC-SIM-006 |
| app_main | [crates/app_main/src/options.rs](../../embedded-inverter-blueprint-rs/crates/app_main/src/options.rs) | UT-OPT-02 | 検証 | SPEC-SIM-005, SPEC-SIM-006 |
| app_main | [crates/app_main/src/options.rs](../../embedded-inverter-blueprint-rs/crates/app_main/src/options.rs) | UT-OPT-03 | 検証 | SPEC-SIM-006 |
| app_main | [crates/app_main/src/options.rs](../../embedded-inverter-blueprint-rs/crates/app_main/src/options.rs) | UT-OPT-04 | 検証 | SPEC-SIM-006 |
| app_main | [crates/app_main/src/options.rs](../../embedded-inverter-blueprint-rs/crates/app_main/src/options.rs) | UT-OPT-05 | 検証 | SPEC-SIM-005 |
| app_main | [crates/app_main/src/options.rs](../../embedded-inverter-blueprint-rs/crates/app_main/src/options.rs) | UT-OPT-06 | 検証 | SPEC-SIM-006 |
| app_main | [crates/app_main/src/options.rs](../../embedded-inverter-blueprint-rs/crates/app_main/src/options.rs) | UT-OPT-07 | 検証 | SPEC-SIM-005 |
| app_main | [crates/app_main/src/options.rs](../../embedded-inverter-blueprint-rs/crates/app_main/src/options.rs) | UT-OPT-08 | 検証 | SPEC-SIM-007, SPEC-SIM-008 |
| app_main | [crates/app_main/src/options.rs](../../embedded-inverter-blueprint-rs/crates/app_main/src/options.rs) | UT-OPT-09 | 検証 | SPEC-SIM-007 |
| app_main | [crates/app_main/src/options.rs](../../embedded-inverter-blueprint-rs/crates/app_main/src/options.rs) | UT-OPT-10 | 検証 | SPEC-VEC-015 |
| app_main | [crates/app_main/tests/realtime.rs](../../embedded-inverter-blueprint-rs/crates/app_main/tests/realtime.rs) | ST-RT-01 | 検証 | SPEC-SIM-005, SPEC-SIM-006 |
| app_main | [crates/app_main/tests/realtime.rs](../../embedded-inverter-blueprint-rs/crates/app_main/tests/realtime.rs) | ST-RT-02 | 検証 | SPEC-SIM-005 |
| app_main | [crates/app_main/tests/realtime.rs](../../embedded-inverter-blueprint-rs/crates/app_main/tests/realtime.rs) | ST-RT-03 | 検証 | SPEC-SIM-006 |
| app_main | [crates/app_main/tests/realtime.rs](../../embedded-inverter-blueprint-rs/crates/app_main/tests/realtime.rs) | ST-RT-04 | 検証 | SPEC-SIM-007 |
| app_main | [crates/app_main/tests/realtime.rs](../../embedded-inverter-blueprint-rs/crates/app_main/tests/realtime.rs) | ST-RT-05 | 検証 | SPEC-SIM-008 |
| app_main | [crates/app_main/tests/realtime.rs](../../embedded-inverter-blueprint-rs/crates/app_main/tests/realtime.rs) | ST-RT-06 | 検証 | SPEC-SIM-007, SPEC-SIM-008 |
| app_main | [crates/app_main/tests/scenario.rs](../../embedded-inverter-blueprint-rs/crates/app_main/tests/scenario.rs) | ST-01 | 検証 | SPEC-CMD-001, SPEC-SIM-002, SPEC-SIM-003 |
| app_main | [crates/app_main/tests/scenario.rs](../../embedded-inverter-blueprint-rs/crates/app_main/tests/scenario.rs) | ST-02 | 検証 | SPEC-CMD-002, SPEC-CMD-003, SPEC-VF-001, SPEC-VF-005, SPEC-SIM-001, SPEC-SIM-002 |
| app_main | [crates/app_main/tests/scenario.rs](../../embedded-inverter-blueprint-rs/crates/app_main/tests/scenario.rs) | ST-03 | 検証 | SPEC-VF-002, SPEC-VF-007, SPEC-SIM-001 |
| app_main | [crates/app_main/tests/scenario.rs](../../embedded-inverter-blueprint-rs/crates/app_main/tests/scenario.rs) | ST-04 | 検証 | SPEC-PROT-002, SPEC-PROT-011, SPEC-SIM-001, SPEC-SIM-002 |
| app_main | [crates/app_main/tests/scenario.rs](../../embedded-inverter-blueprint-rs/crates/app_main/tests/scenario.rs) | ST-05 | 検証 | SPEC-PROT-002, SPEC-PROT-003, SPEC-PROT-005, SPEC-PROT-011 |
| app_main | [crates/app_main/tests/scenario.rs](../../embedded-inverter-blueprint-rs/crates/app_main/tests/scenario.rs) | ST-06 | 検証 | SPEC-PROT-007, SPEC-SIM-001, SPEC-SIM-002 |
| app_main | [crates/app_main/tests/vector.rs](../../embedded-inverter-blueprint-rs/crates/app_main/tests/vector.rs) | ST-07 | 検証 | SPEC-VEC-015, SPEC-VEC-017, SPEC-VEC-009, SPEC-VEC-012 |
| app_main | [crates/app_main/tests/vector.rs](../../embedded-inverter-blueprint-rs/crates/app_main/tests/vector.rs) | ST-08 | 検証 | SPEC-VEC-021, SPEC-VEC-013, SPEC-VEC-020, SPEC-VEC-023 |
| app_main | [crates/app_main/tests/vector.rs](../../embedded-inverter-blueprint-rs/crates/app_main/tests/vector.rs) | ST-09 | 検証 | SPEC-VEC-014, SPEC-VEC-019, SPEC-VEC-023, SPEC-CMD-006 |
| build | [Cargo.toml](../../embedded-inverter-blueprint-rs/Cargo.toml) | Cargo.toml | 実装 | SPEC-ARCH-002 |
| build | [justfile](../../embedded-inverter-blueprint-rs/justfile) | just nostd | 検証 | SPEC-ARCH-003 |
| build | [justfile](../../embedded-inverter-blueprint-rs/justfile) | just stm32 | 検証 | SPEC-HW-001 |
| build | [justfile](../../embedded-inverter-blueprint-rs/justfile) | just parity | 検証 | SPEC-SIM-002, SPEC-SIM-003, SPEC-SIM-004, SPEC-SIM-008, SPEC-VEC-022 |
| command | [crates/command/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/command/src/lib.rs) | parse_command | 実装 | SPEC-SIM-007, SPEC-SIM-008, SPEC-FW-002, SPEC-VEC-023 |
| command | [crates/command/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/command/src/lib.rs) | LineBuffer::push | 実装 | SPEC-FW-002 |
| command | [crates/command/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/command/src/lib.rs) | UT-SCMD-01 | 検証 | SPEC-SIM-007, SPEC-SIM-008 |
| command | [crates/command/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/command/src/lib.rs) | UT-SCMD-02 | 検証 | SPEC-SIM-007 |
| command | [crates/command/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/command/src/lib.rs) | UT-SCMD-03 | 検証 | SPEC-SIM-007 |
| command | [crates/command/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/command/src/lib.rs) | UT-SCMD-08 | 検証 | SPEC-FW-002 |
| command | [crates/command/src/lib.rs](../../embedded-inverter-blueprint-rs/crates/command/src/lib.rs) | UT-SCMD-09 | 検証 | SPEC-VEC-023 |
| firmware | [crates/firmware/src/adc.rs](../../embedded-inverter-blueprint-rs/crates/firmware/src/adc.rs) | InjectedAdc::read_counts | 実装 | SPEC-HW-006, SPEC-HW-014 |
| firmware | [crates/firmware/src/adc.rs](../../embedded-inverter-blueprint-rs/crates/firmware/src/adc.rs) | start | 実装 | SPEC-HW-006, SPEC-HW-013 |
| firmware | [crates/firmware/src/board.rs](../../embedded-inverter-blueprint-rs/crates/firmware/src/board.rs) | init | 実装 | SPEC-FW-001, SPEC-FW-007 |
| firmware | [crates/firmware/src/board.rs](../../embedded-inverter-blueprint-rs/crates/firmware/src/board.rs) | start_interrupts | 実装 | SPEC-FW-001 |
| firmware | [crates/firmware/src/main.rs](../../embedded-inverter-blueprint-rs/crates/firmware/src/main.rs) | SysTick | 実装 | SPEC-FW-001 |
| firmware | [crates/firmware/src/main.rs](../../embedded-inverter-blueprint-rs/crates/firmware/src/main.rs) | TIM1_UP_TIM16 | 実装 | SPEC-HW-003 |
| firmware | [crates/firmware/src/main.rs](../../embedded-inverter-blueprint-rs/crates/firmware/src/main.rs) | HardFault | 実装 | SPEC-FW-004 |
| firmware | [crates/firmware/src/main.rs](../../embedded-inverter-blueprint-rs/crates/firmware/src/main.rs) | panic | 実装 | SPEC-FW-004 |
| firmware | [crates/firmware/src/main.rs](../../embedded-inverter-blueprint-rs/crates/firmware/src/main.rs) | send_row | 実装 | SPEC-FW-002 |
| firmware | [crates/firmware/src/main.rs](../../embedded-inverter-blueprint-rs/crates/firmware/src/main.rs) | send_timing | 実装 | SPEC-FW-003 |
| firmware | [crates/firmware/src/main.rs](../../embedded-inverter-blueprint-rs/crates/firmware/src/main.rs) | handle_line | 実装 | SPEC-FW-002, SPEC-FW-003 |
| firmware | [crates/firmware/src/main.rs](../../embedded-inverter-blueprint-rs/crates/firmware/src/main.rs) | main | 実装 | SPEC-FW-001, SPEC-FW-002, SPEC-FW-004 |
| firmware | [crates/firmware/src/tim1.rs](../../embedded-inverter-blueprint-rs/crates/firmware/src/tim1.rs) | BreakInput::is_tripped | 実装 | SPEC-HW-016 |
| firmware | [crates/firmware/src/tim1.rs](../../embedded-inverter-blueprint-rs/crates/firmware/src/tim1.rs) | shutdown | 実装 | SPEC-FW-004, SPEC-HW-008 |
| firmware | [crates/firmware/src/tim1.rs](../../embedded-inverter-blueprint-rs/crates/firmware/src/tim1.rs) | start | 実装 | SPEC-HW-003, SPEC-HW-004, SPEC-HW-006, SPEC-HW-009, SPEC-HW-015 |
| firmware | [crates/firmware/src/uart.rs](../../embedded-inverter-blueprint-rs/crates/firmware/src/uart.rs) | Uart::start | 実装 | SPEC-FW-002 |

### 波形表示ツール（Python）

| モジュール | ファイル | 関数・テスト | 種別 | 仕様 |
|---|---|---|---|---|
| __main__ | [src/waveform_viewer/__main__.py](../../tools/waveform-viewer/src/waveform_viewer/__main__.py) | make_source | 実装 | SPEC-TOOL-006, SPEC-TOOL-011 |
| __main__ | [src/waveform_viewer/__main__.py](../../tools/waveform-viewer/src/waveform_viewer/__main__.py) | main | 実装 | SPEC-TOOL-013 |
| acquisition | [src/waveform_viewer/acquisition.py](../../tools/waveform-viewer/src/waveform_viewer/acquisition.py) | Acquisition | 実装 | SPEC-TOOL-007, SPEC-TOOL-008 |
| acquisition | [src/waveform_viewer/acquisition.py](../../tools/waveform-viewer/src/waveform_viewer/acquisition.py) | Acquisition.send | 実装 | SPEC-TOOL-009 |
| buffer | [src/waveform_viewer/buffer.py](../../tools/waveform-viewer/src/waveform_viewer/buffer.py) | SampleBuffer | 実装 | SPEC-TOOL-008 |
| build | [pyproject.toml](../../tools/waveform-viewer/pyproject.toml) | pyproject.toml | 実装 | SPEC-TOOL-006, SPEC-TOOL-013, SPEC-TOOL-014 |
| commands | [src/waveform_viewer/commands.py](../../tools/waveform-viewer/src/waveform_viewer/commands.py) | run | 実装 | SPEC-TOOL-009 |
| commands | [src/waveform_viewer/commands.py](../../tools/waveform-viewer/src/waveform_viewer/commands.py) | stop | 実装 | SPEC-TOOL-009 |
| commands | [src/waveform_viewer/commands.py](../../tools/waveform-viewer/src/waveform_viewer/commands.py) | reset | 実装 | SPEC-TOOL-009 |
| commands | [src/waveform_viewer/commands.py](../../tools/waveform-viewer/src/waveform_viewer/commands.py) | load | 実装 | SPEC-TOOL-010 |
| display | [src/waveform_viewer/display.py](../../tools/waveform-viewer/src/waveform_viewer/display.py) | to_series | 実装 | SPEC-TOOL-001 |
| display | [src/waveform_viewer/display.py](../../tools/waveform-viewer/src/waveform_viewer/display.py) | state_segments | 実装 | SPEC-TOOL-001 |
| display | [src/waveform_viewer/display.py](../../tools/waveform-viewer/src/waveform_viewer/display.py) | TriggerDetector | 実装 | SPEC-TOOL-005 |
| display | [src/waveform_viewer/display.py](../../tools/waveform-viewer/src/waveform_viewer/display.py) | DisplayController | 実装 | SPEC-TOOL-003, SPEC-TOOL-004, SPEC-TOOL-005 |
| display | [src/waveform_viewer/display.py](../../tools/waveform-viewer/src/waveform_viewer/display.py) | DisplayController.show_all | 実装 | SPEC-TOOL-011 |
| display | [src/waveform_viewer/display.py](../../tools/waveform-viewer/src/waveform_viewer/display.py) | DisplayController.reset | 実装 | SPEC-TOOL-011 |
| gui | [src/waveform_viewer/gui.py](../../tools/waveform-viewer/src/waveform_viewer/gui.py) | ControlPanel | 実装 | SPEC-TOOL-009, SPEC-TOOL-010 |
| gui | [src/waveform_viewer/gui.py](../../tools/waveform-viewer/src/waveform_viewer/gui.py) | WaveformWindow | 実装 | SPEC-TOOL-001, SPEC-TOOL-002, SPEC-TOOL-003, SPEC-TOOL-004, SPEC-TOOL-005, SPEC-TOOL-011, SPEC-TOOL-012 |
| gui | [src/waveform_viewer/gui.py](../../tools/waveform-viewer/src/waveform_viewer/gui.py) | WaveformWindow.save_csv | 実装 | SPEC-TOOL-011 |
| gui | [src/waveform_viewer/gui.py](../../tools/waveform-viewer/src/waveform_viewer/gui.py) | WaveformWindow.save_png | 実装 | SPEC-TOOL-012 |
| gui | [src/waveform_viewer/gui.py](../../tools/waveform-viewer/src/waveform_viewer/gui.py) | WaveformWindow.open_recording | 実装 | SPEC-TOOL-011 |
| recording | [src/waveform_viewer/recording.py](../../tools/waveform-viewer/src/waveform_viewer/recording.py) | save_csv | 実装 | SPEC-TOOL-011 |
| recording | [src/waveform_viewer/recording.py](../../tools/waveform-viewer/src/waveform_viewer/recording.py) | FileSource | 実装 | SPEC-TOOL-011 |
| samples | [src/waveform_viewer/samples.py](../../tools/waveform-viewer/src/waveform_viewer/samples.py) | Sample | 実装 | SPEC-TOOL-007 |
| samples | [src/waveform_viewer/samples.py](../../tools/waveform-viewer/src/waveform_viewer/samples.py) | parse_line | 実装 | SPEC-TOOL-007 |
| samples | [src/waveform_viewer/samples.py](../../tools/waveform-viewer/src/waveform_viewer/samples.py) | LineSplitter | 実装 | SPEC-TOOL-007 |
| sources | [src/waveform_viewer/sources.py](../../tools/waveform-viewer/src/waveform_viewer/sources.py) | Source | 実装 | SPEC-TOOL-006 |
| sources | [src/waveform_viewer/sources.py](../../tools/waveform-viewer/src/waveform_viewer/sources.py) | Source.send | 実装 | SPEC-TOOL-009 |
| sources | [src/waveform_viewer/sources.py](../../tools/waveform-viewer/src/waveform_viewer/sources.py) | ProcessSource | 実装 | SPEC-TOOL-006 |
| sources | [src/waveform_viewer/sources.py](../../tools/waveform-viewer/src/waveform_viewer/sources.py) | SerialSource | 実装 | SPEC-TOOL-006 |
| sources | [src/waveform_viewer/sources.py](../../tools/waveform-viewer/src/waveform_viewer/sources.py) | UdpSource | 実装 | SPEC-TOOL-006 |
| tests | [tests/test_acquisition.py](../../tools/waveform-viewer/tests/test_acquisition.py) | UT-ACQ-01 | 検証 | SPEC-TOOL-007, SPEC-TOOL-008 |
| tests | [tests/test_acquisition.py](../../tools/waveform-viewer/tests/test_acquisition.py) | UT-ACQ-02 | 検証 | SPEC-TOOL-008 |
| tests | [tests/test_acquisition.py](../../tools/waveform-viewer/tests/test_acquisition.py) | UT-ACQ-03 | 検証 | SPEC-TOOL-007 |
| tests | [tests/test_acquisition.py](../../tools/waveform-viewer/tests/test_acquisition.py) | UT-ACQ-04 | 検証 | SPEC-TOOL-006, SPEC-TOOL-008 |
| tests | [tests/test_acquisition.py](../../tools/waveform-viewer/tests/test_acquisition.py) | UT-CLI-01 | 検証 | SPEC-TOOL-006 |
| tests | [tests/test_acquisition.py](../../tools/waveform-viewer/tests/test_acquisition.py) | UT-CLI-02 | 検証 | SPEC-TOOL-006 |
| tests | [tests/test_acquisition.py](../../tools/waveform-viewer/tests/test_acquisition.py) | UT-CLI-03 | 検証 | SPEC-TOOL-013 |
| tests | [tests/test_buffer.py](../../tools/waveform-viewer/tests/test_buffer.py) | UT-BUF-01 | 検証 | SPEC-TOOL-008 |
| tests | [tests/test_buffer.py](../../tools/waveform-viewer/tests/test_buffer.py) | UT-BUF-02 | 検証 | SPEC-TOOL-008 |
| tests | [tests/test_buffer.py](../../tools/waveform-viewer/tests/test_buffer.py) | UT-BUF-03 | 検証 | SPEC-TOOL-008 |
| tests | [tests/test_buffer.py](../../tools/waveform-viewer/tests/test_buffer.py) | UT-BUF-04 | 検証 | SPEC-TOOL-008 |
| tests | [tests/test_buffer.py](../../tools/waveform-viewer/tests/test_buffer.py) | UT-BUF-05 | 検証 | SPEC-TOOL-008 |
| tests | [tests/test_commands.py](../../tools/waveform-viewer/tests/test_commands.py) | UT-TCMD-01 | 検証 | SPEC-TOOL-009, SPEC-TOOL-010 |
| tests | [tests/test_commands.py](../../tools/waveform-viewer/tests/test_commands.py) | UT-TCMD-02 | 検証 | SPEC-TOOL-009, SPEC-TOOL-010 |
| tests | [tests/test_commands.py](../../tools/waveform-viewer/tests/test_commands.py) | UT-TCMD-03 | 検証 | SPEC-TOOL-010 |
| tests | [tests/test_commands.py](../../tools/waveform-viewer/tests/test_commands.py) | UT-SND-01 | 検証 | SPEC-TOOL-009 |
| tests | [tests/test_commands.py](../../tools/waveform-viewer/tests/test_commands.py) | UT-SND-02 | 検証 | SPEC-TOOL-009 |
| tests | [tests/test_commands.py](../../tools/waveform-viewer/tests/test_commands.py) | UT-SND-03 | 検証 | SPEC-TOOL-009 |
| tests | [tests/test_commands.py](../../tools/waveform-viewer/tests/test_commands.py) | UT-SND-04 | 検証 | SPEC-TOOL-009 |
| tests | [tests/test_commands.py](../../tools/waveform-viewer/tests/test_commands.py) | ST-TOOL-02 | 検証 | SPEC-TOOL-009, SPEC-TOOL-010 |
| tests | [tests/test_display.py](../../tools/waveform-viewer/tests/test_display.py) | UT-DSP-01 | 検証 | SPEC-TOOL-001 |
| tests | [tests/test_display.py](../../tools/waveform-viewer/tests/test_display.py) | UT-DSP-02 | 検証 | SPEC-TOOL-003 |
| tests | [tests/test_display.py](../../tools/waveform-viewer/tests/test_display.py) | UT-DSP-03 | 検証 | SPEC-TOOL-003 |
| tests | [tests/test_display.py](../../tools/waveform-viewer/tests/test_display.py) | UT-DSP-04 | 検証 | SPEC-TOOL-004 |
| tests | [tests/test_display.py](../../tools/waveform-viewer/tests/test_display.py) | UT-DSP-05 | 検証 | SPEC-TOOL-005 |
| tests | [tests/test_display.py](../../tools/waveform-viewer/tests/test_display.py) | UT-DSP-06 | 検証 | SPEC-TOOL-005 |
| tests | [tests/test_display.py](../../tools/waveform-viewer/tests/test_display.py) | UT-DSP-07 | 検証 | SPEC-TOOL-005 |
| tests | [tests/test_display.py](../../tools/waveform-viewer/tests/test_display.py) | UT-DSP-08 | 検証 | SPEC-TOOL-005 |
| tests | [tests/test_display.py](../../tools/waveform-viewer/tests/test_display.py) | UT-DSP-09 | 検証 | SPEC-TOOL-005 |
| tests | [tests/test_display.py](../../tools/waveform-viewer/tests/test_display.py) | UT-DSP-10 | 検証 | SPEC-TOOL-002 |
| tests | [tests/test_display.py](../../tools/waveform-viewer/tests/test_display.py) | UT-DSP-11 | 検証 | SPEC-TOOL-011 |
| tests | [tests/test_gui.py](../../tools/waveform-viewer/tests/test_gui.py) | UT-GUI-01 | 検証 | SPEC-TOOL-001, SPEC-TOOL-002 |
| tests | [tests/test_gui.py](../../tools/waveform-viewer/tests/test_gui.py) | UT-GUI-02 | 検証 | SPEC-TOOL-003 |
| tests | [tests/test_gui.py](../../tools/waveform-viewer/tests/test_gui.py) | UT-GUI-03 | 検証 | SPEC-TOOL-004 |
| tests | [tests/test_gui.py](../../tools/waveform-viewer/tests/test_gui.py) | UT-GUI-04 | 検証 | SPEC-TOOL-005 |
| tests | [tests/test_gui.py](../../tools/waveform-viewer/tests/test_gui.py) | UT-GUI-05 | 検証 | SPEC-TOOL-002 |
| tests | [tests/test_gui.py](../../tools/waveform-viewer/tests/test_gui.py) | UT-GUI-06 | 検証 | SPEC-TOOL-001 |
| tests | [tests/test_gui.py](../../tools/waveform-viewer/tests/test_gui.py) | UT-PNL-01 | 検証 | SPEC-TOOL-009, SPEC-TOOL-010 |
| tests | [tests/test_gui.py](../../tools/waveform-viewer/tests/test_gui.py) | UT-PNL-02 | 検証 | SPEC-TOOL-010 |
| tests | [tests/test_gui.py](../../tools/waveform-viewer/tests/test_gui.py) | UT-PNL-03 | 検証 | SPEC-TOOL-009 |
| tests | [tests/test_gui.py](../../tools/waveform-viewer/tests/test_gui.py) | UT-GUI-07 | 検証 | SPEC-TOOL-011 |
| tests | [tests/test_gui.py](../../tools/waveform-viewer/tests/test_gui.py) | UT-GUI-08 | 検証 | SPEC-TOOL-012 |
| tests | [tests/test_gui.py](../../tools/waveform-viewer/tests/test_gui.py) | UT-GUI-09 | 検証 | SPEC-TOOL-011, SPEC-TOOL-005 |
| tests | [tests/test_recording.py](../../tools/waveform-viewer/tests/test_recording.py) | UT-REC-01 | 検証 | SPEC-TOOL-011 |
| tests | [tests/test_recording.py](../../tools/waveform-viewer/tests/test_recording.py) | UT-REC-02 | 検証 | SPEC-TOOL-011, SPEC-TOOL-007 |
| tests | [tests/test_recording.py](../../tools/waveform-viewer/tests/test_recording.py) | UT-REC-03 | 検証 | SPEC-TOOL-011 |
| tests | [tests/test_recording.py](../../tools/waveform-viewer/tests/test_recording.py) | UT-REC-04 | 検証 | SPEC-TOOL-011 |
| tests | [tests/test_recording.py](../../tools/waveform-viewer/tests/test_recording.py) | UT-REC-05 | 検証 | SPEC-TOOL-011, SPEC-TOOL-010 |
| tests | [tests/test_recording.py](../../tools/waveform-viewer/tests/test_recording.py) | UT-REC-06 | 検証 | SPEC-TOOL-011, SPEC-TOOL-006 |
| tests | [tests/test_recording.py](../../tools/waveform-viewer/tests/test_recording.py) | ST-TOOL-03 | 検証 | SPEC-TOOL-011 |
| tests | [tests/test_samples.py](../../tools/waveform-viewer/tests/test_samples.py) | UT-SMP-01 | 検証 | SPEC-TOOL-007 |
| tests | [tests/test_samples.py](../../tools/waveform-viewer/tests/test_samples.py) | UT-SMP-02 | 検証 | SPEC-TOOL-007 |
| tests | [tests/test_samples.py](../../tools/waveform-viewer/tests/test_samples.py) | UT-SMP-03 | 検証 | SPEC-TOOL-007 |
| tests | [tests/test_samples.py](../../tools/waveform-viewer/tests/test_samples.py) | UT-SMP-04 | 検証 | SPEC-TOOL-007 |
| tests | [tests/test_samples.py](../../tools/waveform-viewer/tests/test_samples.py) | UT-SMP-05 | 検証 | SPEC-TOOL-007 |
| tests | [tests/test_samples.py](../../tools/waveform-viewer/tests/test_samples.py) | UT-SMP-06 | 検証 | SPEC-TOOL-007 |
| tests | [tests/test_samples.py](../../tools/waveform-viewer/tests/test_samples.py) | UT-SMP-07 | 検証 | SPEC-TOOL-007 |
| tests | [tests/test_sources.py](../../tools/waveform-viewer/tests/test_sources.py) | UT-SRC-01 | 検証 | SPEC-TOOL-006 |
| tests | [tests/test_sources.py](../../tools/waveform-viewer/tests/test_sources.py) | UT-SRC-02 | 検証 | SPEC-TOOL-006 |
| tests | [tests/test_sources.py](../../tools/waveform-viewer/tests/test_sources.py) | UT-SRC-03 | 検証 | SPEC-TOOL-006 |
| tests | [tests/test_sources.py](../../tools/waveform-viewer/tests/test_sources.py) | UT-SRC-04 | 検証 | SPEC-TOOL-006 |
| tests | [tests/test_sources.py](../../tools/waveform-viewer/tests/test_sources.py) | UT-SRC-05 | 検証 | SPEC-TOOL-006, SPEC-TOOL-007 |
| tests | [tests/test_sources.py](../../tools/waveform-viewer/tests/test_sources.py) | UT-SRC-08 | 検証 | SPEC-TOOL-006, SPEC-TOOL-009 |
| tests | [tests/test_sources.py](../../tools/waveform-viewer/tests/test_sources.py) | UT-SRC-06 | 検証 | SPEC-TOOL-006, SPEC-TOOL-007 |
| tests | [tests/test_sources.py](../../tools/waveform-viewer/tests/test_sources.py) | UT-SRC-07 | 検証 | SPEC-TOOL-006 |
| tests | [tests/test_sources.py](../../tools/waveform-viewer/tests/test_sources.py) | ST-TOOL-01 | 検証 | SPEC-TOOL-006 |
