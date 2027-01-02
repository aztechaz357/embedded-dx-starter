//! 調整用のファームウェアの指令（`inv_tune`）と制御の処理のコンポーネント統合テスト
//! （IT-TUNE-01〜07、C 言語版 `tests/integration/test_inverter_tune.cpp` と同じケース）
//!
//! UART に送る部分は、仮想評価ボードで確かめる。

use inv_app::control_task::ControlTask;
use inv_app::{ControlConfig, InverterApp, InverterState, VfParam};
use inv_hal_sim::SimInverter;
use inv_hal_stm32::Measure;
use inv_middleware::inverter_io::{InverterInput, InverterIo, InverterPort};
use inv_tune::{execute, List, Values, Watch};

/// 制御周期 \[s\]
const DT_S: f64 = 0.01;
/// 次に記録する行の番号（1.23 s）
const TICK: u32 = 123;

/// 電流を計測できないインバータ
struct NoSensor;

impl InverterPort for NoSensor {
    fn measure(&mut self) -> InverterInput {
        InverterInput {
            current_a: f64::INFINITY,
            hw_tripped: false,
        }
    }
    fn output(&mut self, _: f64) {}
    fn shutdown(&mut self) {}
}

/// 標準パラメータ
const CONFIG: ControlConfig = ControlConfig {
    v_per_hz: 4.0,
    max_voltage_v: 200.0,
    accel_rate_hz_s: 50.0,
    oc_threshold_a: 15.0,
};

/// 制御周期の処理と、選んだ変数
struct Bench {
    /// 制御周期の処理
    task: ControlTask<InverterIo<SimInverter>>,
    /// 選んだ変数
    watch: Watch,
}

impl Bench {
    /// 標準パラメータで組み立てる
    fn new() -> Self {
        let task = ControlTask::new(DT_S, 1);
        task.install(InverterApp::new(
            InverterIo::new(SimInverter::new(20.0, 0.5)),
            CONFIG,
        ));
        Self {
            task,
            watch: Watch::new(),
        }
    }

    /// アプリケーションを使う
    fn app<R>(&self, f: impl FnOnce(&mut InverterApp<InverterIo<SimInverter>>) -> R) -> R {
        self.task.with(f).expect("installed")
    }

    /// 制御周期の処理を 1 回行い、模擬モータを進める
    fn tick(&self) {
        self.task
            .on_timer(|| 0, |app| app.io_mut().hal_mut().step(DT_S));
    }

    /// 指令を 1 つ実行し、UART に送る返事をつなげて返す
    fn run(&mut self, line: &str) -> String {
        let mut out = String::new();
        let list = execute(line, &self.task, TICK, &mut self.watch, &mut out).expect("write");
        if let Some(list) = list {
            let mut index = 0;
            while list.write_line(index, &self.task, &mut out).expect("write") {
                index += 1;
            }
        }
        out
    }

    /// 選んだ変数の行
    fn row(&self, tick: u32) -> String {
        let mut out = String::new();
        let values = self.app(|app| Values::of(app, &Measure::default()));
        self.watch
            .write_row(tick, &values, &mut out)
            .expect("write");
        out
    }
}

/// IT-TUNE-01 設定値と変数の一覧を返す
///
/// - **目的**: 波形表示ツールが、シミュレータと同じように一覧を読めることを確認する。
/// - **技法**: 期待する文字列との一致
/// - **手順**:
///   1. params と vars を実行する
/// - **期待値**:
///   - 設定値 5 つと "# end params"、変数 19 と "# max 4" と "# end vars"。モータの定数はない
/// - **Verifies**: SPEC-FW-012, SPEC-FW-014
#[test]
fn lists_parameters_and_variables() {
    let mut bench = Bench::new();
    assert_eq!(
        bench.run("params"),
        "# param v_per_hz 4 0.5 8 V/Hz any\n\
         # param accel_rate_hz_s 50 1 200 Hz/s any\n\
         # param max_voltage_v 200 10 200 V stop\n\
         # param oc_threshold_a 15 1 15 A stop\n\
         # param oc_trip_count 3 1 3 回 stop\n\
         # end params\n"
    );
    assert_eq!(
        bench.run("vars"),
        "# var freq_hz Hz analog\n# var voltage_v V analog\n# var current_a A analog\n\
         # var target_hz Hz variable\n# var run_cmd - digital\n# var oc_count 回 variable\n\
         # var gate_on - digital\n\
         # var state - variable\n\
         # var fault - digital\n\
         # var iu_a A analog\n\
         # var iv_a A analog\n\
         # var iw_a A analog\n\
         # var vu_v V analog\n\
         # var vv_v V analog\n\
         # var vw_v V analog\n\
         # var duty_u % variable\n\
         # var duty_v % variable\n\
         # var duty_w % variable\n\
         # var phase_rad rad variable\n\
         # max 4\n# end vars\n"
    );
    let mut out = String::new();
    for list in [List::Params, List::Vars] {
        assert_eq!(list.write_line(99, &bench.task, &mut out), Ok(false));
    }
    assert_eq!(out, "");
}

/// IT-TUNE-02 set の返事が、シミュレータと同じ文になる
///
/// - **目的**: 受け付ける値と断る理由が、シミュレータとファームウェアで違わないことを確認する。
/// - **技法**: 期待する文字列（シミュレータの返事）との一致 × 境界値分析
/// - **手順**:
///   1. STOP で、範囲の端・その外・小数・数でない値・知らない名前・値の数の違う指令を実行する
///   2. RUN にして、いつでも変えられる値と、STOP だけの値を変える
/// - **期待値**:
///   - 手順 1・2: シミュレータと同じ返事になり、断った値は反映されない
/// - **Verifies**: SPEC-FW-012, SPEC-FW-013
#[test]
fn set_replies_like_simulator() {
    let mut bench = Bench::new();
    let count = "# error set 名前と値を 1 つずつ指定してください";
    for (line, reply) in [
        ("set v_per_hz 0.5", "# ok set v_per_hz 0.5 1.23"),
        ("set v_per_hz 8", "# ok set v_per_hz 8 1.23"),
        (
            "set v_per_hz 8.001",
            "# error set v_per_hz 範囲は 0.5〜8 V/Hz です: 8.001",
        ),
        ("set v_per_hz 1.234567", "# ok set v_per_hz 1.23457 1.23"),
        ("set v_per_hz 0.9999999", "# ok set v_per_hz 1 1.23"),
        (
            "set v_per_hz nan",
            "# error set v_per_hz 範囲は 0.5〜8 V/Hz です: nan",
        ),
        (
            "set v_per_hz inf",
            "# error set v_per_hz 範囲は 0.5〜8 V/Hz です: inf",
        ),
        (
            "set v_per_hz 3x",
            "# error set v_per_hz 数ではありません: 3x",
        ),
        ("set v_per_hz", count),
        ("set v_per_hz 3 4", count),
        ("set", count),
        (
            "set accel_rate_hz_s 123.4567",
            "# ok set accel_rate_hz_s 123.457 1.23",
        ),
        (
            "set accel_rate_hz_s 0.9",
            "# error set accel_rate_hz_s 範囲は 1〜200 Hz/s です: 0.9",
        ),
        (
            "set max_voltage_v 99.999999",
            "# ok set max_voltage_v 100 1.23",
        ),
        (
            "set max_voltage_v 200.1",
            "# error set max_voltage_v 範囲は 10〜200 V です: 200.1",
        ),
        (
            "set oc_threshold_a 12.5",
            "# ok set oc_threshold_a 12.5 1.23",
        ),
        ("set  oc_trip_count\t2", "# ok set oc_trip_count 2 1.23"),
        (
            "set oc_trip_count 1.5",
            "# error set oc_trip_count 整数で指定してください: 1.5",
        ),
        (
            "set oc_trip_count 4",
            "# error set oc_trip_count 範囲は 1〜3 回 です: 4",
        ),
        (
            "set unknown 1",
            "# error set unknown この名前の設定値はありません",
        ),
        ("params 1", "# error params この指令に値はいりません"),
        ("vars 1", "# error vars この指令に値はいりません"),
    ] {
        assert_eq!(bench.run(line), format!("{reply}\n"), "{line}");
    }
    bench.app(|app| app.start(50.0));
    bench.tick();
    assert_eq!(
        bench.run("set accel_rate_hz_s 75"),
        "# ok set accel_rate_hz_s 75 1.23\n"
    );
    for name in ["oc_threshold_a", "oc_trip_count", "max_voltage_v"] {
        assert_eq!(
            bench.run(&format!("set {name} 10")),
            format!("# error set {name} STOP のときだけ変えられます（今は RUN）\n")
        );
    }
    bench.app(|app| {
        assert_eq!(app.param(VfParam::AccelRate), 75.0);
        assert_eq!(app.param(VfParam::MaxVoltage), 100.0);
        assert_eq!(app.param(VfParam::OcThreshold), 12.5);
        assert_eq!(app.oc_trip_count(), 2);
    });
}

/// IT-TUNE-03 保護の値は、STOP のときだけ、安全な側にだけ変わる
///
/// - **目的**: 断ったときに値が変わらず、下げたしきい値で FAULT になることを確認する。
/// - **技法**: 状態遷移（STOP・RUN）
/// - **手順**:
///   1. STOP で、しきい値を 16 A、次に 2 A にする
///   2. 50 Hz で運転して RUN にし、しきい値を 15 A に戻す指令を出す
///   3. FAULT になるまで、100 周期を上限に続ける
/// - **期待値**:
///   - 手順 1: 16 A は断り、2 A は受け付ける
///   - 手順 2: 断り、しきい値は 2 A のまま
///   - 手順 3: FAULT になる。そのときの電流は 2 A を超え、標準の 15 A より小さい
/// - **Verifies**: SPEC-FW-013
#[test]
fn protection_only_gets_stricter() {
    let mut bench = Bench::new();
    assert_eq!(
        bench.run("set oc_threshold_a 16"),
        "# error set oc_threshold_a 範囲は 1〜15 A です: 16\n"
    );
    assert_eq!(
        bench.run("set oc_threshold_a 2"),
        "# ok set oc_threshold_a 2 1.23\n"
    );
    bench.app(|app| app.start(50.0));
    bench.tick();
    assert!(bench.run("set oc_threshold_a 15").contains("今は RUN"));
    assert_eq!(bench.app(|app| app.param(VfParam::OcThreshold)), 2.0);
    for _ in 0..100 {
        if bench.app(|app| app.state()) != InverterState::Run {
            break;
        }
        bench.tick();
    }
    let (state, current_a) = bench.app(|app| (app.state(), app.current_a()));
    assert_eq!(state, InverterState::Fault);
    assert!(2.0 < current_a && current_a < 15.0, "{current_a}");
}

/// IT-TUNE-04 変数を 4 個まで選び、断ったときは前の選択を残す
///
/// - **目的**: 名前の間違い・重複・多すぎる指定を断り、選んだ順に値を送ることを確認する。
/// - **技法**: 境界値分析（4 個・5 個）× エラー推測
/// - **手順**:
///   1. RUN にして、変数を 4 個選び、値の行を作る
///   2. 5 個・知らない名前・重複・名前なし・空白で区切った名前を指定する
///   3. watch off、period 10・1・値なしを実行する
/// - **期待値**:
///   - 手順 1: 選んだ順に値が並ぶ
///   - 手順 2: 理由を返し、選択は変わらない
///   - 手順 3: 選択が空になり、行を書かない。間隔は 10 だけ受け付ける
/// - **Verifies**: SPEC-FW-014
#[test]
fn selects_up_to_four_variables() {
    let mut bench = Bench::new();
    bench.app(|app| app.start(50.0));
    bench.tick();
    assert_eq!(
        bench.run("watch oc_count,freq_hz,target_hz,voltage_v"),
        "# ok watch oc_count,freq_hz,target_hz,voltage_v\n"
    );
    let row = "@1.23,0.0000,0.5000,50.0000,2.0000\n";
    assert_eq!(bench.row(TICK), row);

    let names = "変数の名前をコンマで区切って（空白なしで）指定してください";
    for (line, why) in [
        (
            "watch freq_hz,voltage_v,current_a,target_hz,run_cmd",
            "一度に選べるのは 4 個までです",
        ),
        ("watch unknown", "この名前の変数はありません: unknown"),
        ("watch freq_hz,freq_hz", "同じ変数が 2 回あります: freq_hz"),
        ("watch freq_hz,", "この名前の変数はありません: "),
        ("watch", names),
        ("watch freq_hz voltage_v", names),
    ] {
        assert_eq!(bench.run(line), format!("# error watch {why}\n"), "{line}");
    }
    assert_eq!(bench.row(TICK), row);

    assert_eq!(bench.run("watch off"), "# ok watch off\n");
    assert_eq!(bench.row(TICK), "");
    assert_eq!(bench.run("period 10"), "# ok period 10\n");
    for ms in ["1", ""] {
        assert_eq!(
            bench.run(&format!("period {ms}")),
            format!("# error period 選べる間隔は 10 [ms] だけです: {ms}\n")
        );
    }
}

/// IT-TUNE-05 どの値も数として送り、1 行の長さが UART で送れる量に収まる
///
/// - **目的**: 電流を計測できないとき（無限大）も波形表示ツールが読め、4 個の値の行が長くなりすぎないことを確認する。
/// - **技法**: 境界値分析（無限大・いちばん長い値）
/// - **手順**:
///   1. 電流センサが読めない状態で制御周期の処理を 1 回行い、電流の行を作る
///   2. 変数を 4 個選び、時刻 99999.99 s の行の長さを、CSV の行（最大 48 文字）に足す
/// - **期待値**:
///   - 手順 1: 電流は 999.9990
///   - 手順 2: 10 ms に送れる 115 文字より短い
/// - **Verifies**: SPEC-FW-014
#[test]
fn row_is_always_numeric_and_short() {
    let mut app = InverterApp::new(NoSensor, CONFIG);
    app.tick(DT_S);
    let values = Values::of(&app, &Measure::default());
    let mut bench = Bench::new();
    let mut row = |names: &str, tick| {
        let mut out = String::new();
        bench.run(&format!("watch {names}"));
        bench
            .watch
            .write_row(tick, &values, &mut out)
            .expect("write");
        out
    };
    assert_eq!(row("current_a", 0), "@0.00,999.9990\n");
    let long = row("freq_hz,voltage_v,current_a,target_hz", 9_999_999);
    assert_eq!(long, "@99999.99,0.0000,0.0000,999.9990,0.0000\n");
    // 周波数・電圧・目標周波数は、最大で 400・200・400（ここでの値より、それぞれ 2 文字長い）
    assert!(long.len() + (3 * 2) + 48 < 115);
}

/// IT-TUNE-06 この部品が扱う指令だけを見分ける
///
/// - **目的**: 運転・停止の指令を横取りしないことを確認する。
/// - **技法**: 同値分割
/// - **手順**:
///   1. 設定値と変数の指令、運転の指令、似た語、空の行を調べる
/// - **期待値**:
///   - 設定値と変数の指令だけが当てはまる
/// - **Verifies**: SPEC-FW-012
#[test]
fn recognizes_only_tuning_commands() {
    for line in ["params", " set v_per_hz 3", "vars", "watch off", "period 1"] {
        assert!(inv_tune::is_command(line), "{line}");
    }
    for line in ["run 50", "stop", "reset", "timing", "settle", "", "run set"] {
        assert!(!inv_tune::is_command(line), "{line}");
    }
}

/// IT-TUNE-07 実機インバータの値と状態を、決まった単位で送る
///
/// - **目的**: 三相の順番・単位の換算・ディジタル信号の 0 と 1 を取り違えないことを確認する。
/// - **技法**: すべて違う値による、対応の確認。同値分割（運転中・異常停止）
/// - **手順**:
///   1. 運転中の値を用意し、足した 13 の変数を 4 個ずつ選んで、値の行を作る
///   2. 電流を計測できず FAULT になったときの値で、ゲート・状態・異常停止・W 相の電流の行を作る
/// - **期待値**:
///   - 手順 1: デューティ比は % に換算し、ほかはそのままの値になる
///   - 手順 2: ゲートは 0、状態は 2、異常停止は 1、電流は -999.9990
/// - **Verifies**: SPEC-FW-014
#[test]
fn sends_inverter_signals() {
    let mut bench = Bench::new();
    let mut row = |names: &str, values: &Values| {
        let mut out = String::new();
        assert_eq!(
            bench.run(&format!("watch {names}")),
            format!("# ok watch {names}\n")
        );
        bench.watch.write_row(0, values, &mut out).expect("write");
        out
    };
    let mut app = InverterApp::new(InverterIo::new(SimInverter::new(20.0, 0.5)), CONFIG);
    app.start(50.0);
    app.tick(DT_S);
    let run = Values::of(
        &app,
        &Measure {
            gate_on: true,
            current_a: [1.0, 2.0, -3.0],
            voltage_v: [10.5, 20.5, -31.0],
            duty: [0.25, 0.5, 0.75],
            phase_rad: 3.25,
        },
    );
    for (names, values) in [
        (
            "gate_on,state,fault,phase_rad",
            "1.0000,1.0000,0.0000,3.2500",
        ),
        ("iu_a,iv_a,iw_a", "1.0000,2.0000,-3.0000"),
        ("vu_v,vv_v,vw_v", "10.5000,20.5000,-31.0000"),
        ("duty_u,duty_v,duty_w", "25.0000,50.0000,75.0000"),
    ] {
        assert_eq!(row(names, &run), format!("@0.00,{values}\n"));
    }

    let mut app = InverterApp::new(NoSensor, CONFIG);
    app.start(50.0);
    for _ in 0..5 {
        app.tick(DT_S);
    }
    let fault = Values::of(
        &app,
        &Measure {
            current_a: [f32::INFINITY, f32::INFINITY, f32::NEG_INFINITY],
            ..Measure::default()
        },
    );
    assert_eq!(
        row("gate_on,state,fault,iw_a", &fault),
        "@0.00,0.0000,2.0000,1.0000,-999.9990\n"
    );
}
