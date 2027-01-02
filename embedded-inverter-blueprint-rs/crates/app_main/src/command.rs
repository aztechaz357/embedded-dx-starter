//! `sim_inv` への指令の反映と、時刻付きの指令ファイル（C 言語版 `app_main/sim_command.c` と同じ形式）
//!
//! 1 行の指令の形式は [`inv_command`] を参照。そのほかに、設定値の指令（[`crate::debug`]）と変数の指令（[`crate::watch`]）を、
//! 行のまま取り出す。この 2 つは `sim_inv` だけの指令なので、ファームウェアと共有する `inv_command` には入れない。
//!
//! 時刻付きの指令ファイル（`--commands`）は、1 行に `<時刻 s> <指令>` を書く（例: `0.10 run 50`）。
//! `#` で始まる行と空の行は読み飛ばす。時刻は前の行と同じか後でなければならない。
//! 指令は、時刻 ÷ 制御周期を四捨五入した番号の周期の始めに反映する。

use inv_app::vector::VectorApp;
use inv_app::InverterApp;
pub use inv_command::Command;
use inv_command::{parse_command, CommandError, MAX_LINE};
use inv_hal_sim::{SimInverter, SimVecInverter};
use inv_middleware::inverter_io::{InverterIo, VecInverterIo};

use crate::options::SIM_DT_S;

/// 計算で決まる範囲の端に足す余裕（端の値が、丸めの誤差で範囲の外にならないようにする）
pub const PARAM_TOLERANCE: f64 = 1.000_01;

/// 設定値の指令と変数の指令の、始めの語
const DEBUG_WORDS: [&str; 5] = ["set", "params", "watch", "vars", "period"];

/// 信号を選ぶ指令（watch）の 1 行の最大の長さ \[byte\]（すべての信号を 1 行で選べる長さ。C 言語版の `SIM_CMD_WATCH_LINE` と同じ）
const MAX_WATCH_LINE: usize = 512;

/// `sim_inv` が受け付ける 1 行
#[derive(Debug, Clone, PartialEq)]
pub enum Input {
    /// 運転・停止などの指令
    Command(Command),
    /// 設定値の指令か変数の指令（行の全体）
    Debug(String),
}

/// 1 行を読む（空の行は `None`）
///
/// # Errors
/// 形式が違うとき、理由を返す。設定値と変数の指令の値の誤りは、ここでは調べない（返事で知らせる）。
///
/// Trace: SPEC-SIM-007, SPEC-PARAM-001, SPEC-PARAM-006
pub fn parse_line(line: &str) -> Result<Option<Input>, CommandError<'_>> {
    let word = line.split_whitespace().next().unwrap_or_default();
    let limit = if word == "watch" {
        MAX_WATCH_LINE
    } else {
        MAX_LINE
    };
    if line.len() < limit && DEBUG_WORDS.contains(&word) {
        return Ok(Some(Input::Debug(line.to_owned())));
    }
    Ok(parse_command(line)?.map(Input::Command))
}

/// 指令ファイルの 1 行の最大の長さ \[byte\]（改行を含まない。C 言語版の読み込みバッファに合わせる）
const MAX_SCRIPT_LINE: usize = MAX_WATCH_LINE + 30;

/// 指令を V/f 制御のソフトとシミュレーションに反映する（`Quit` と `Torque` は何もしない。`Quit` は呼び出し側で終える）
///
/// `false` は、load の抵抗が大きすぎて模擬モータの計算が発散するので、反映しなかったことを表す。
///
/// Trace: SPEC-SIM-007, SPEC-PARAM-005
pub fn apply(cmd: Command, app: &mut InverterApp<InverterIo<SimInverter>>) -> bool {
    match cmd {
        Command::Run(hz) => app.start(hz),
        Command::Stop => app.stop(),
        Command::Reset => app.reset_fault(),
        Command::Load(ohm) => {
            let motor = app.io_mut().hal_mut();
            if ohm > motor.max_load_ohm(SIM_DT_S) * PARAM_TOLERANCE {
                return false;
            }
            motor.set_load_ohm(ohm);
        }
        // V/f 制御の模擬モータに負荷トルクはない
        Command::Torque(_) | Command::Quit => {}
    }
    true
}

/// 指令をベクトル制御のソフトと仮想 PMSM に反映する（`Quit` と `Load` は何もしない。`Quit` は呼び出し側で終える）
///
/// Trace: SPEC-SIM-007, SPEC-VEC-023
pub fn apply_vec(cmd: Command, app: &mut VectorApp<VecInverterIo<SimVecInverter>>) {
    match cmd {
        Command::Run(hz) => app.start(hz),
        Command::Stop => app.stop(),
        Command::Reset => app.reset_fault(),
        Command::Torque(nm) => app.io_mut().hal_mut().set_load_torque(to_f32(nm)),
        // 仮想 PMSM に負荷抵抗はない
        Command::Load(_) | Command::Quit => {}
    }
}

/// 倍精度の値を単精度に丸める（C 言語版の `(float)` と同じく最も近い値）
#[allow(clippy::cast_possible_truncation)]
pub const fn to_f32(x: f64) -> f32 {
    x as f32
}

/// 時刻付きの指令の列（周期の番号の順）
#[derive(Debug, Default, Clone, PartialEq)]
pub struct Script {
    /// (反映する制御周期の番号, 指令)
    items: Vec<(u64, Input)>,
    /// 次に反映する指令の位置
    next: usize,
}

impl Script {
    /// 指令の列を作る（周期の番号の順に並べておくこと）
    #[must_use]
    pub fn new(items: Vec<(u64, Input)>) -> Self {
        Self { items, next: 0 }
    }

    /// 指令の数（テスト用）
    #[cfg(test)]
    #[must_use]
    pub fn len(&self) -> usize {
        self.items.len()
    }

    /// 指令がないか（テスト用）
    #[cfg(test)]
    #[must_use]
    pub fn is_empty(&self) -> bool {
        self.items.is_empty()
    }

    /// この周期に反映する指令を 1 つ取り出す（同じ周期の指令が複数あれば、呼ぶたびに書いた順に返す）
    ///
    /// Trace: SPEC-SIM-007, SPEC-SIM-008
    pub fn next(&mut self, step: u64) -> Option<Input> {
        let (at, input) = self.items.get(self.next)?;
        if *at > step {
            return None;
        }
        self.next += 1;
        Some(input.clone())
    }
}

/// 語を 0 以上の有限の時刻 \[s\] にする
fn parse_time(text: &str) -> Option<f64> {
    text.parse::<f64>()
        .ok()
        .filter(|t| t.is_finite() && *t >= 0.0)
}

/// 時刻付きの 1 行を読む（`<時刻 s> <指令>`）。`#` で始まる行と空の行は `None`
fn parse_timed(line: &str, dt_s: f64) -> Result<Option<(u64, Input)>, String> {
    let s = line.trim_start();
    if s.is_empty() || s.starts_with('#') {
        return Ok(None);
    }
    let (time, rest) = s.split_at(s.find(char::is_whitespace).unwrap_or(s.len()));
    let t = parse_time(time)
        .ok_or_else(|| "行の始めに 0 以上の時刻 [s] を書いてください".to_owned())?;
    let cmd = parse_line(rest)
        .map_err(|e| e.to_string())?
        .ok_or_else(|| "時刻の後に指令がありません".to_owned())?;
    // t は 0 以上の有限の数
    #[allow(clippy::cast_possible_truncation, clippy::cast_sign_loss)]
    let step = (t / dt_s).round() as u64;
    Ok(Some((step, cmd)))
}

/// 時刻付きの指令ファイルの中身を読む
///
/// # Errors
/// 形式の違う行がある、または時刻が戻っているとき、行の番号を付けた理由を返す。
///
/// Trace: SPEC-SIM-008
pub fn load_script(text: &str, dt_s: f64) -> Result<Script, String> {
    let mut items: Vec<(u64, Input)> = Vec::new();
    for (i, line) in text.lines().enumerate() {
        let lineno = i + 1;
        let parsed = if line.len() > MAX_SCRIPT_LINE {
            Err("行が長すぎます".to_owned())
        } else {
            parse_timed(line, dt_s)
        };
        match parsed {
            Ok(None) => {}
            Ok(Some(item)) => {
                if items.last().is_some_and(|last| item.0 < last.0) {
                    return Err(format!("{lineno} 行目: 時刻が前の行より前です"));
                }
                items.push(item);
            }
            Err(why) => return Err(format!("{lineno} 行目: {why}")),
        }
    }
    Ok(Script::new(items))
}

#[cfg(test)]
mod tests {
    //! `sim_inv` への指令のコンポーネントテスト（UT-SCMD-05〜07・11、C 言語版 `tests/component/test_sim_command.cpp` と同じケース）

    use super::*;

    /// UT-SCMD-05 時刻付きの指令ファイルを周期の順に取り出す
    ///
    /// - **目的**: 指令ファイルの各指令が、時刻 ÷ 制御周期の番号の周期に、書いた順で反映されることを確認する。
    /// - **技法**: 同値分割（コメント・空行・同じ時刻の指令）
    /// - **手順**:
    ///   1. "# コメント"、空行、"0.10 run 50"、"1.5 load 5"、"1.50 stop"、"  2 quit" を読む
    ///   2. 周期 9・10・11・150（2 回）・150・200 で `next` を呼ぶ
    /// - **期待値**:
    ///   - 読めて、指令は 4 つ
    ///   - 周期 9 はなし、10 は run 50、11 はなし
    ///   - 周期 150 は load 5、stop の順に返し、3 回目はなし
    ///   - 周期 200 は quit
    /// - **Verifies**: SPEC-SIM-008
    #[test]
    fn script_yields_commands_by_step() {
        let mut s = load_script(
            "# scenario\n\n0.10 run 50\n1.5 load 5\n1.50 stop\n  2 quit\n",
            0.01,
        )
        .expect("ok");
        assert_eq!(s.len(), 4);
        assert_eq!(s.next(9), None);
        assert_eq!(s.next(10), Some(Input::Command(Command::Run(50.0))));
        assert_eq!(s.next(11), None);
        assert_eq!(s.next(150), Some(Input::Command(Command::Load(5.0))));
        assert_eq!(s.next(150), Some(Input::Command(Command::Stop)));
        assert_eq!(s.next(150), None);
        assert_eq!(s.next(200), Some(Input::Command(Command::Quit)));
    }

    /// UT-SCMD-06 誤った指令ファイルは行の番号を付けて拒否する
    ///
    /// - **目的**: 指令ファイルの誤りを、どの行か分かる形で知らせることを確認する。
    /// - **技法**: 同値分割（時刻なし・負の時刻・指令なし・形式の違う指令・長すぎる行・時刻が戻る）
    /// - **手順**:
    ///   1. 誤りを 1 つ含むファイルをそれぞれ読む
    /// - **期待値**:
    ///   - すべてエラー
    ///   - 時刻が戻るファイル（2 行目）の理由は "2 行目" で始まる
    /// - **Verifies**: SPEC-SIM-008
    #[test]
    fn script_rejects_invalid_lines() {
        let long = format!("0.5 run 10{}\n", " ".repeat(200));
        for bad in [
            "run 50\n",
            "-1 run 50\n",
            "0.5\n",
            "0.5 jump\n",
            "0.5x run 5\n",
            long.as_str(),
        ] {
            assert!(load_script(bad, 0.01).is_err(), "{bad}");
        }
        let e = load_script("0.5 run 10\n0.2 stop\n", 0.01).unwrap_err();
        assert!(e.starts_with("2 行目"), "{e}");
    }

    /// UT-SCMD-07 空の指令ファイルは指令なしになる
    ///
    /// - **目的**: コメントだけのファイルでも読めて、シナリオなしで動かせることを確認する。
    /// - **技法**: 境界値（指令 0 個）
    /// - **手順**:
    ///   1. "# nothing\n" を読み、周期 0 で `next` を呼ぶ
    /// - **期待値**:
    ///   - 読めて、指令は 0 個、取り出せる指令はない
    /// - **Verifies**: SPEC-SIM-008
    #[test]
    fn empty_script_has_no_commands() {
        let mut s = load_script("# nothing\n", 0.01).expect("ok");
        assert!(s.is_empty());
        assert_eq!(s.next(0), None);
    }

    /// UT-SCMD-11 設定値と変数の指令は、行をそのまま取り出す
    ///
    /// - **目的**: 指令ファイルと標準入力のどちらからでも、設定値と変数の指令を同じように渡せることを確認する。
    /// - **技法**: 同値分割（params・set・vars・watch・period・ほかの指令）、境界値分析（行の長さ 127 / 128 byte、watch は 511 / 512 byte）
    /// - **手順**:
    ///   1. "params"、"set v_per_hz 5"、"vars"、"watch freq_hz,run_cmd"、"period 1" を読む
    ///   2. "stop"、空の行、128 文字の "set …" を読む
    ///   3. 指令ファイル "0.2 set v_per_hz 5" を読む
    ///   4. 511 byte と 512 byte の watch を読む
    /// - **期待値**:
    ///   - 手順 1: `Debug` で、中身は元の行と同じ
    ///   - 手順 2: stop は `Command`、空の行はなし、長い行はエラー
    ///   - 手順 3: 周期 20 に、`Debug` として取り出せる
    ///   - 手順 4: 511 byte は受け付け、512 byte はエラー（すべての信号を 1 行で選べる）
    /// - **Verifies**: SPEC-PARAM-001, SPEC-PARAM-006
    #[test]
    fn keeps_debug_command_text() {
        for line in [
            "params",
            "set v_per_hz 5",
            "vars",
            "watch freq_hz,run_cmd",
            "period 1",
        ] {
            assert_eq!(parse_line(line), Ok(Some(Input::Debug(line.to_owned()))));
        }
        assert_eq!(parse_line("stop"), Ok(Some(Input::Command(Command::Stop))));
        assert_eq!(parse_line(""), Ok(None));
        let long = format!("set {}", "x".repeat(124));
        assert_eq!(parse_line(&long), Err(CommandError::TooLong));

        let mut s = load_script("0.2 set v_per_hz 5\n", 0.01).expect("ok");
        match s.next(20) {
            Some(Input::Debug(text)) => assert_eq!(text.trim(), "set v_per_hz 5"),
            other => panic!("{other:?}"),
        }

        let watch = format!("watch {}", "x".repeat(505));
        assert_eq!(parse_line(&watch), Ok(Some(Input::Debug(watch.clone()))));
        assert_eq!(parse_line(&format!("{watch}x")), Err(CommandError::TooLong));
    }
}

#[cfg(test)]
mod integration_tests {
    //! 指令と制御ソフト・模擬モータのコンポーネント統合テスト
    //! （IT-SCMD-01〜03、C 言語版 `tests/integration/test_sim_command_apply.cpp` と同じケース）

    use super::*;
    use inv_app::{ControlConfig, InverterState};

    /// IT-SCMD-01 指令を制御ソフトとシミュレーションに反映する
    ///
    /// - **目的**: 指令が Application 層の運転・停止・異常リセットと、模擬モータの負荷抵抗に届くことを確認する。
    /// - **技法**: 状態遷移（Stop → Run → Fault → Stop）
    /// - **前提**: 本物の Application 層に模擬モータ（20 Ω、0.5 H）を DI でつなぐ（`sim_inv` と同じ構成）
    /// - **手順**:
    ///   1. run 50 を反映して 1 周期進める
    ///   2. load 1 を反映し、過電流になるまで周期を進める
    ///   3. reset を反映する
    ///   4. run 30 を反映して 20 周期進め、stop を反映してさらに 20 周期進める
    ///   5. quit を反映する
    /// - **期待値**:
    ///   - 手順 1: Run
    ///   - 手順 2: Fault（負荷抵抗が下がって電流が増えた）
    ///   - 手順 3: Stop
    ///   - 手順 4: stop の後、周波数が下がっている（運転指令が取り消された）
    ///   - 手順 5: 状態は変わらない（終了は呼び出し側で行う）
    /// - **Verifies**: SPEC-SIM-007
    #[test]
    fn applies_commands_to_app_and_motor() {
        let cfg = ControlConfig {
            v_per_hz: 4.0,
            max_voltage_v: 200.0,
            accel_rate_hz_s: 50.0,
            oc_threshold_a: 15.0,
        };
        let mut app = InverterApp::new(InverterIo::new(SimInverter::new(20.0, 0.5)), cfg);
        let step = |app: &mut InverterApp<InverterIo<SimInverter>>| {
            app.io_mut().hal_mut().step(0.01);
            app.tick(0.01);
        };

        apply(Command::Run(50.0), &mut app);
        app.tick(0.01);
        assert_eq!(app.state(), InverterState::Run);

        apply(Command::Load(1.0), &mut app);
        for _ in 0..300 {
            if app.state() == InverterState::Fault {
                break;
            }
            step(&mut app);
        }
        assert_eq!(app.state(), InverterState::Fault);

        apply(Command::Reset, &mut app);
        assert_eq!(app.state(), InverterState::Stop);

        apply(Command::Load(20.0), &mut app);
        apply(Command::Run(30.0), &mut app);
        for _ in 0..20 {
            step(&mut app);
        }
        let running = app.freq_hz();
        apply(Command::Stop, &mut app);
        for _ in 0..20 {
            step(&mut app);
        }
        assert!(app.freq_hz() < running);

        let before = app.state();
        apply(Command::Quit, &mut app);
        assert_eq!(app.state(), before);
    }

    /// IT-SCMD-03 計算が発散する負荷抵抗は反映しない
    ///
    /// - **目的**: load の指令で、模擬モータの電流が実際にない大きさになることを防ぐ。
    /// - **技法**: 境界値分析（R × 10 ms ÷ L = 1 になる 50 Ω と、その外の 50.1 Ω）
    /// - **前提**: 本物の Application 層に模擬モータ（20 Ω、0.5 H）をつなぐ
    /// - **手順**:
    ///   1. load 1000、load 50.1 を反映する
    ///   2. load 50 を反映する
    /// - **期待値**:
    ///   - 手順 1: どちらも `false` で、抵抗は 20 Ω のまま
    ///   - 手順 2: `true` で、抵抗は 50 Ω
    /// - **Verifies**: SPEC-PARAM-005
    #[test]
    #[allow(clippy::float_cmp)]
    fn rejects_load_that_diverges() {
        let cfg = ControlConfig {
            v_per_hz: 4.0,
            max_voltage_v: 200.0,
            accel_rate_hz_s: 50.0,
            oc_threshold_a: 15.0,
        };
        let mut app = InverterApp::new(InverterIo::new(SimInverter::new(20.0, 0.5)), cfg);
        for bad in [1000.0, 50.1] {
            assert!(!apply(Command::Load(bad), &mut app), "{bad}");
            assert_eq!(app.io().hal().load_ohm(), 20.0);
        }
        assert!(apply(Command::Load(50.0), &mut app));
        assert_eq!(app.io().hal().load_ohm(), 50.0);
    }

    /// IT-SCMD-02 ベクトル制御では指令を `VectorApp` と仮想 PMSM に反映し、load は無視する
    ///
    /// - **目的**: 制御方式ごとに、指令が正しい相手に届くことと、そのモータにない量を変える指令を無視することを確認する。
    /// - **技法**: 状態遷移（Stop → Run → Fault → Stop）と同値分割（使える指令 / 無視する指令）
    /// - **前提**: 本物の Application 層（`VectorApp`）に仮想 PMSM を DI でつなぐ（`sim_inv --control vector` と同じ構成）。
    ///   比べるために、V/f 制御の Application 層と模擬モータ（20 Ω）も用意する
    /// - **手順**:
    ///   1. run 20、torque 1.5 をベクトル制御に反映して 1 周期進める
    ///   2. load 1 をベクトル制御に、torque 3 を V/f 制御に反映する
    ///   3. 仮想 PMSM に大きな電圧を直接加えて電流を 15 A より大きくし、1 周期進めてから reset を反映する
    ///   4. run 30、続けて stop、quit を反映する
    /// - **期待値**:
    ///   - 手順 1: Run、仮想 PMSM の負荷トルク 1.5 N·m
    ///   - 手順 2: 仮想 PMSM の負荷トルクは 1.5 N·m のまま、模擬モータの抵抗は 20 Ω のまま
    ///   - 手順 3: Fault の後、Stop
    ///   - 手順 4: 運転指令が取り消され、状態は Stop のまま
    /// - **Verifies**: SPEC-SIM-007, SPEC-VEC-023
    #[test]
    #[allow(clippy::float_cmp)]
    fn applies_commands_to_vector_app_and_pmsm() {
        use inv_app::vector::VecConfig;
        use inv_hal::HalVectorInverter;
        use inv_hal_sim::SimVecInverterConfig;
        let cfg = ControlConfig {
            v_per_hz: 4.0,
            max_voltage_v: 200.0,
            accel_rate_hz_s: 50.0,
            oc_threshold_a: 15.0,
        };
        let vec_cfg = VecConfig {
            current_kp: 6.0,
            current_ki: 600.0,
            speed_kp: 0.8,
            speed_ki: 5.0,
            iq_max_a: 10.0,
            max_voltage_v: 200.0,
            l_h: 0.005,
            flux_wb: 0.2,
            pole_pairs: 2.0,
        };
        let pmsm_cfg = SimVecInverterConfig {
            r_ohm: 0.5,
            l_h: 0.005,
            flux_wb: 0.2,
            inertia_kgm2: 0.005,
            friction_nms: 0.001,
            pole_pairs: 2.0,
        };
        let mut vapp = VectorApp::new(
            VecInverterIo::new(SimVecInverter::new(pmsm_cfg)),
            cfg,
            vec_cfg,
        );
        let mut app = InverterApp::new(InverterIo::new(SimInverter::new(20.0, 0.5)), cfg);
        apply_vec(Command::Run(20.0), &mut vapp);
        apply_vec(Command::Torque(1.5), &mut vapp);
        vapp.tick(1e-4);
        assert_eq!(vapp.state(), InverterState::Run);
        assert_eq!(vapp.io().hal().load_nm(), 1.5);

        apply_vec(Command::Load(1.0), &mut vapp);
        assert_eq!(vapp.io().hal().load_nm(), 1.5);
        apply(Command::Torque(3.0), &mut app);
        assert_eq!(app.io().hal().load_ohm(), 20.0);

        // 大きな電圧を直接加えて、電流を 15 A より大きくする
        vapp.io_mut()
            .hal_mut()
            .set_phase_voltages(200.0, -100.0, -100.0);
        for _ in 0..10 {
            vapp.io_mut().hal_mut().step(1e-4);
        }
        for _ in 0..inv_app::OC_TRIP_COUNT {
            vapp.tick(1e-4);
        }
        assert_eq!(vapp.state(), InverterState::Fault);
        apply_vec(Command::Reset, &mut vapp);
        assert_eq!(vapp.state(), InverterState::Stop);

        apply_vec(Command::Run(30.0), &mut vapp);
        assert!(vapp.run_cmd());
        apply_vec(Command::Stop, &mut vapp);
        assert!(!vapp.run_cmd());
        apply_vec(Command::Quit, &mut vapp);
        assert_eq!(vapp.state(), InverterState::Stop);
    }
}
