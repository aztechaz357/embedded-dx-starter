//! `sim_inv` の設定値を、動作中に見る・変える指令（C 言語版 `app_main/sim_debug.c` と同じ形式）
//!
//! | 指令 | 返事 |
//! |---|---|
//! | `params` | `# param <名前> <今の値> <最小> <最大> <単位> <any か stop>` を設定値の数だけ、最後に `# end params` |
//! | `set <名前> <値>` | `# ok set <名前> <新しい値> <時刻 s>` か `# error set <名前> <理由>` |
//!
//! `stop` は、STOP のときだけ変えられる値を表す。C 言語版と同じ判定になるように、指定された値は単精度に丸めて使う。

use std::io::{self, Write};

use inv_app::vector::VecParam;
use inv_app::{oc_trip_count_range, ParamError, ParamRange, VfParam};
use inv_command::{MAX_LOAD_OHM, MAX_TORQUE_NM, MIN_LOAD_OHM};
use inv_hal_sim::SimVecInverterConfig;

use crate::command::{to_f32, PARAM_TOLERANCE};
use crate::options::{Control, SIM_DT_S};
use crate::target::{VecTarget, VfTarget, PMSM};

/// 模擬モータのインダクタンスの最小 \[H\]
const MIN_INDUCTANCE_H: f64 = 0.05;
/// 模擬モータのインダクタンスの最大 \[H\]
const MAX_INDUCTANCE_H: f64 = 5.0;
/// 仮想 PMSM の定数を変えてよい範囲（起動したときの値の 1/4〜4 倍）
const PMSM_RANGE: f64 = 4.0;

/// 制御方式の設定値の名前（0: V/f 制御、1: ベクトル制御）
pub const CONTROL_MODE: &str = "control_mode";
/// 制御方式の範囲（C 言語版と同じく、0 か 1 で、`Stop` のときだけ変えられる）
const CONTROL_RANGE: ParamRange = ParamRange {
    min: 0.0,
    max: 1.0,
    integer: true,
    stop_only: true,
};

/// 設定値の一覧の 1 行
pub struct Entry<P> {
    /// 名前（指令で使う）
    name: &'static str,
    /// 単位
    unit: &'static str,
    /// 置き場所
    place: P,
}

/// 1 行を作る
const fn entry<P: Copy>(name: &'static str, unit: &'static str, place: P) -> Entry<P> {
    Entry { name, unit, place }
}

/// 設定値を動作中に変えられる、制御ソフトとモータの組
pub trait Tunable {
    /// 設定値の置き場所
    type Place: Copy + 'static;
    /// 設定値の一覧（足すときは、ここに 1 行足す）
    const PARAMS: &'static [Entry<Self::Place>];

    /// 変えてよい範囲と条件
    fn range(&self, place: Self::Place) -> ParamRange;
    /// 今の値
    fn get(&self, place: Self::Place) -> f64;
    /// 値を変える。受け付けないときは、何も変えない
    fn set(&mut self, place: Self::Place, value: f64) -> Result<(), ParamError>;
    /// 今の状態の名前
    fn state_name(&self) -> &'static str;
}

/// 模擬モータの値を受け付けてよいかを判断する
///
/// 計算で決まる端の値を、丸めの誤差で断らないようにする。
fn check_motor(range: &ParamRange, value: f64) -> Result<(), ParamError> {
    ParamRange::any_time(range.min / PARAM_TOLERANCE, range.max * PARAM_TOLERANCE)
        .check(value, true)
}

/// V/f 制御の設定値の置き場所
#[derive(Debug, Clone, Copy)]
pub enum VfPlace {
    /// 制御ソフト
    App(VfParam),
    /// 過電流の判定回数
    TripCount,
    /// 模擬モータの負荷抵抗
    Load,
    /// 模擬モータのインダクタンス
    Inductance,
}

/// Trace: SPEC-PARAM-001, SPEC-PARAM-002, SPEC-PARAM-003, SPEC-PARAM-004, SPEC-PARAM-005
impl Tunable for VfTarget {
    type Place = VfPlace;
    const PARAMS: &'static [Entry<VfPlace>] = &[
        entry("v_per_hz", "V/Hz", VfPlace::App(VfParam::VPerHz)),
        entry("accel_rate_hz_s", "Hz/s", VfPlace::App(VfParam::AccelRate)),
        entry("max_voltage_v", "V", VfPlace::App(VfParam::MaxVoltage)),
        entry("oc_threshold_a", "A", VfPlace::App(VfParam::OcThreshold)),
        entry("oc_trip_count", "回", VfPlace::TripCount),
        entry("motor_r_ohm", "Ω", VfPlace::Load),
        entry("motor_l_h", "H", VfPlace::Inductance),
    ];

    fn range(&self, place: VfPlace) -> ParamRange {
        let motor = self.io().hal();
        match place {
            VfPlace::App(id) => self.param_range(id),
            VfPlace::TripCount => oc_trip_count_range(),
            VfPlace::Load => {
                ParamRange::any_time(MIN_LOAD_OHM, motor.max_load_ohm(SIM_DT_S).min(MAX_LOAD_OHM))
            }
            VfPlace::Inductance => ParamRange::any_time(
                motor.min_inductance_h(SIM_DT_S).max(MIN_INDUCTANCE_H),
                MAX_INDUCTANCE_H,
            ),
        }
    }

    fn get(&self, place: VfPlace) -> f64 {
        match place {
            VfPlace::App(id) => self.param(id),
            VfPlace::TripCount => f64::from(self.oc_trip_count()),
            VfPlace::Load => self.io().hal().load_ohm(),
            VfPlace::Inductance => self.io().hal().inductance_h(),
        }
    }

    fn set(&mut self, place: VfPlace, value: f64) -> Result<(), ParamError> {
        match place {
            VfPlace::App(id) => self.set_param(id, value)?,
            VfPlace::TripCount => self.set_oc_trip_count(value)?,
            VfPlace::Load => {
                check_motor(&self.range(place), value)?;
                self.io_mut().hal_mut().set_load_ohm(value);
            }
            VfPlace::Inductance => {
                check_motor(&self.range(place), value)?;
                self.io_mut().hal_mut().set_inductance_h(value);
            }
        }
        Ok(())
    }

    fn state_name(&self) -> &'static str {
        self.state().as_str()
    }
}

/// 仮想 PMSM の定数（極対数は、制御とモータで一致が必要なので入れない）
#[derive(Debug, Clone, Copy)]
pub enum PmsmField {
    /// 巻線抵抗
    Resistance,
    /// インダクタンス
    Inductance,
    /// 鎖交磁束
    Flux,
    /// 慣性モーメント
    Inertia,
    /// 粘性摩擦の係数
    Friction,
}

impl PmsmField {
    /// 定数 1 つの置き場所
    const fn slot(self, cfg: &mut SimVecInverterConfig) -> &mut f32 {
        match self {
            Self::Resistance => &mut cfg.r_ohm,
            Self::Inductance => &mut cfg.l_h,
            Self::Flux => &mut cfg.flux_wb,
            Self::Inertia => &mut cfg.inertia_kgm2,
            Self::Friction => &mut cfg.friction_nms,
        }
    }

    /// 定数 1 つの値
    fn read(self, mut cfg: SimVecInverterConfig) -> f64 {
        f64::from(*self.slot(&mut cfg))
    }
}

/// ベクトル制御の設定値の置き場所
#[derive(Debug, Clone, Copy)]
pub enum VecPlace {
    /// 加減速レートと過電流しきい値
    Ramp(VfParam),
    /// 過電流の判定回数
    TripCount,
    /// ゲインと上限
    Gain(VecParam),
    /// 仮想 PMSM の定数
    Motor(PmsmField),
    /// 仮想 PMSM の負荷トルク
    Torque,
}

/// Trace: SPEC-PARAM-001, SPEC-PARAM-002, SPEC-PARAM-003, SPEC-PARAM-008, SPEC-PARAM-010
impl Tunable for VecTarget {
    type Place = VecPlace;
    const PARAMS: &'static [Entry<VecPlace>] = &[
        entry("current_kp", "V/A", VecPlace::Gain(VecParam::CurrentKp)),
        entry("current_ki", "V/(A·s)", VecPlace::Gain(VecParam::CurrentKi)),
        entry("speed_kp", "A/Hz", VecPlace::Gain(VecParam::SpeedKp)),
        entry("speed_ki", "A/(Hz·s)", VecPlace::Gain(VecParam::SpeedKi)),
        entry(
            "accel_rate_hz_s",
            "Hz/s",
            VecPlace::Ramp(VfParam::AccelRate),
        ),
        entry("iq_max_a", "A", VecPlace::Gain(VecParam::IqMax)),
        entry("max_voltage_v", "V", VecPlace::Gain(VecParam::MaxVoltage)),
        entry("oc_threshold_a", "A", VecPlace::Ramp(VfParam::OcThreshold)),
        entry("oc_trip_count", "回", VecPlace::TripCount),
        entry("load_nm", "N·m", VecPlace::Torque),
        entry("motor_r_ohm", "Ω", VecPlace::Motor(PmsmField::Resistance)),
        entry("motor_l_h", "H", VecPlace::Motor(PmsmField::Inductance)),
        entry("motor_flux_wb", "Wb", VecPlace::Motor(PmsmField::Flux)),
        entry(
            "motor_inertia_kgm2",
            "kg·m²",
            VecPlace::Motor(PmsmField::Inertia),
        ),
        entry(
            "motor_friction_nms",
            "N·m·s/rad",
            VecPlace::Motor(PmsmField::Friction),
        ),
    ];

    fn range(&self, place: VecPlace) -> ParamRange {
        match place {
            VecPlace::Ramp(id) => self.param_range(id),
            VecPlace::TripCount => oc_trip_count_range(),
            VecPlace::Gain(id) => self.controller().param_range(id),
            VecPlace::Motor(field) => {
                let base = field.read(PMSM);
                ParamRange::any_time(base / PMSM_RANGE, base * PMSM_RANGE)
            }
            VecPlace::Torque => ParamRange::any_time(0.0, MAX_TORQUE_NM),
        }
    }

    fn get(&self, place: VecPlace) -> f64 {
        match place {
            VecPlace::Ramp(id) => self.param(id),
            VecPlace::TripCount => f64::from(self.oc_trip_count()),
            VecPlace::Gain(id) => f64::from(self.controller().param(id)),
            VecPlace::Motor(field) => field.read(*self.io().hal().config()),
            VecPlace::Torque => f64::from(self.io().hal().load_nm()),
        }
    }

    fn set(&mut self, place: VecPlace, value: f64) -> Result<(), ParamError> {
        match place {
            VecPlace::Ramp(id) => self.set_param(id, value)?,
            VecPlace::TripCount => self.set_oc_trip_count(value)?,
            VecPlace::Gain(id) => self.set_vec_param(id, value)?,
            VecPlace::Motor(field) => {
                check_motor(&self.range(place), value)?;
                let motor = self.io_mut().hal_mut();
                let mut cfg = *motor.config();
                *field.slot(&mut cfg) = to_f32(value);
                motor.set_config(cfg);
            }
            VecPlace::Torque => {
                check_motor(&self.range(place), value)?;
                self.io_mut().hal_mut().set_load_torque(to_f32(value));
            }
        }
        Ok(())
    }

    fn state_name(&self) -> &'static str {
        self.state().as_str()
    }
}

/// 有限の値を、C 言語の `printf` の `%g` と同じ文字列にする（有効数字 6 桁で、終わりの 0 は書かない）
fn format_g(value: f64) -> String {
    /// 有効数字の桁数
    const DIGITS: i32 = 6;
    let trim = |s: &str| {
        if s.contains('.') {
            s.trim_end_matches('0').trim_end_matches('.').to_owned()
        } else {
            s.to_owned()
        }
    };
    let scientific = format!("{value:.5e}");
    let (mantissa, exponent) = scientific.split_once('e').unwrap_or((&scientific, "0"));
    let exponent: i32 = exponent.parse().unwrap_or(0);
    if (-4..DIGITS).contains(&exponent) {
        let decimals = usize::try_from(DIGITS - 1 - exponent).unwrap_or(0);
        return trim(&format!("{value:.decimals$}"));
    }
    let sign = if exponent < 0 { '-' } else { '+' };
    format!("{}e{sign}{:02}", trim(mantissa), exponent.abs())
}

/// 設定値 1 つの、一覧の行を書く
fn list_one(
    name: &str,
    value: f64,
    range: &ParamRange,
    unit: &str,
    out: &mut impl Write,
) -> io::Result<()> {
    writeln!(
        out,
        "# param {name} {} {} {} {unit} {}",
        format_g(value),
        format_g(range.min),
        format_g(range.max),
        if range.stop_only { "stop" } else { "any" }
    )
}

/// 設定値の一覧を書く
///
/// Trace: SPEC-PARAM-001
fn list_params<T: Tunable>(target: &T, out: &mut impl Write) -> io::Result<()> {
    for e in T::PARAMS {
        let (value, range) = (target.get(e.place), target.range(e.place));
        list_one(e.name, value, &range, e.unit, out)?;
    }
    writeln!(out, "# end params")
}

/// 制御方式を、設定値の一覧の最初の行に書く
///
/// # Errors
/// 書けないとき、その理由を返す。
///
/// Trace: SPEC-PARAM-013
pub fn list_control(control: Control, out: &mut impl Write) -> io::Result<()> {
    let value = f64::from(u8::from(control == Control::Vector));
    list_one(CONTROL_MODE, value, &CONTROL_RANGE, "-", out)
}

/// 文字列を数にする
fn parse_value(text: &str) -> Result<f64, String> {
    text.parse()
        .map_err(|_| format!("数ではありません: {text}"))
}

/// 断った理由を、返事の文にする
fn reason(why: ParamError, range: &ParamRange, unit: &str, state: &str, text: &str) -> String {
    match why {
        ParamError::NotStopped => format!("STOP のときだけ変えられます（今は {state}）"),
        ParamError::NotInteger => format!("整数で指定してください: {text}"),
        ParamError::OutOfRange => format!(
            "範囲は {}〜{} {unit} です: {text}",
            format_g(range.min),
            format_g(range.max)
        ),
    }
}

/// 新しい制御方式を調べ、受け付けないときは理由を返す
///
/// # Errors
/// `Stop` でないとき、0 か 1 でないとき、その理由を返す。
///
/// Trace: SPEC-PARAM-013
pub fn parse_control(text: &str, state: &str) -> Result<Control, String> {
    let value = f64::from(to_f32(parse_value(text)?));
    CONTROL_RANGE
        .check(value, state == "STOP")
        .map_err(|why| reason(why, &CONTROL_RANGE, "-", state, text))?;
    Ok(if value > 0.0 {
        Control::Vector
    } else {
        Control::Vf
    })
}

/// 設定値を 1 つ変え、断ったときは理由を返す
fn set_param<T: Tunable>(target: &mut T, name: &str, text: &str) -> Result<f64, String> {
    let entry = T::PARAMS
        .iter()
        .find(|e| e.name == name)
        .ok_or_else(|| "この名前の設定値はありません".to_owned())?;
    let value = parse_value(text)?;
    let range = target.range(entry.place);
    target
        .set(entry.place, f64::from(to_f32(value)))
        .map_err(|why| reason(why, &range, entry.unit, target.state_name(), text))?;
    Ok(target.get(entry.place))
}

/// 設定値の指令（`params`・`set`）を 1 つ実行し、返事を書く
///
/// `time_s` は今の制御周期の時刻で、返事に入れる。
///
/// # Errors
/// 返事を書けないとき、その理由を返す。受け付けない指令は、エラーではなく返事で知らせる。
///
/// Trace: SPEC-PARAM-001, SPEC-PARAM-002
pub fn execute<T: Tunable>(
    text: &str,
    target: &mut T,
    time_s: f64,
    out: &mut impl Write,
) -> io::Result<()> {
    let words: Vec<&str> = text.split_whitespace().collect();
    match words[..] {
        ["params"] => list_params(target, out),
        ["params", ..] => writeln!(out, "# error params この指令に値はいりません"),
        [_, name, value] => match set_param(target, name, value) {
            Ok(now) => writeln!(out, "# ok set {name} {} {time_s:.2}", format_g(now)),
            Err(why) => writeln!(out, "# error set {name} {why}"),
        },
        _ => writeln!(out, "# error set 名前と値を 1 つずつ指定してください"),
    }
}

#[cfg(test)]
mod tests {
    //! 設定値の指令のコンポーネントテスト（UT-SDBG-01。Rust 版だけ）

    use super::format_g;

    /// UT-SDBG-01 数の書き方が C 言語の `%g` と同じ
    ///
    /// - **目的**: 設定値の一覧と返事が、C 言語版と 1 バイト残らず同じになることを確認する。
    /// - **技法**: 境界値分析（書き方が変わる 1e-5・1e-4・999999・1000000）、同値分割（0・負・丸めで桁が上がる値）
    /// - **手順**:
    ///   1. それぞれの値を文字列にする
    /// - **期待値**:
    ///   - C 言語の `printf("%g")` の結果と同じ
    /// - **Verifies**: SPEC-PARAM-001
    #[test]
    fn formats_like_c() {
        for (value, text) in [
            (0.0, "0"),
            (-0.0, "-0"),
            (50.0, "50"),
            (0.5, "0.5"),
            (f64::from(0.1_f32), "0.1"),
            (0.00125, "0.00125"),
            (0.0001, "0.0001"),
            (0.000_01, "1e-05"),
            (0.000_025, "2.5e-05"),
            (123.456_789, "123.457"),
            (-2.5, "-2.5"),
            (999_999.0, "999999"),
            (999_999.9, "1e+06"),
            (1_500_000.0, "1.5e+06"),
        ] {
            assert_eq!(format_g(value), text);
        }
    }
}

#[cfg(test)]
mod integration_tests {
    //! 設定値の指令と制御ソフト・模擬モータのコンポーネント統合テスト
    //! （IT-SDBG-01〜05。06 は `target.rs`。C 言語版 `tests/integration/test_sim_debug.cpp` と同じケース）

    use super::*;
    use crate::target::{new_vector, new_vf};

    /// 指令を 1 つ実行し、返事を受け取る（時刻は 1.23 s とする）
    fn run(target: &mut impl Tunable, line: &str) -> String {
        let mut out = Vec::new();
        execute(line, target, 1.23, &mut out).expect("write");
        String::from_utf8(out).expect("utf-8")
    }

    /// IT-SDBG-01 params で設定値の一覧を返す
    ///
    /// - **目的**: 波形表示ツールが、設定値の名前・今の値・範囲・単位・条件を受け取れることを確認する。
    /// - **技法**: 期待する文字列との一致
    /// - **前提**: 本物の Application 層に模擬モータ（20 Ω、0.5 H）をつなぐ（`sim_inv` と同じ構成）
    /// - **手順**:
    ///   1. params を実行する
    /// - **期待値**:
    ///   - 7 つの設定値が 1 行ずつ出て、最後に "# end params"。負荷抵抗の最大は 50 Ω、インダクタンスの最小は 0.2 H
    /// - **Verifies**: SPEC-PARAM-001
    #[test]
    fn lists_parameters() {
        assert_eq!(
            run(&mut new_vf(), "params"),
            "# param v_per_hz 4 0.5 8 V/Hz any\n\
             # param accel_rate_hz_s 50 1 200 Hz/s any\n\
             # param max_voltage_v 200 10 200 V stop\n\
             # param oc_threshold_a 15 1 15 A stop\n\
             # param oc_trip_count 3 1 3 回 stop\n\
             # param motor_r_ohm 20 0.1 50 Ω any\n\
             # param motor_l_h 0.5 0.2 5 H any\n\
             # end params\n"
        );
    }

    /// IT-SDBG-02 set が制御ソフトと模擬モータの両方に届く
    ///
    /// - **目的**: 設定値の置き場所（Application 層・模擬モータ）ごとに、値が反映されることを確認する。
    /// - **技法**: 同値分割（置き場所ごとに 1 つ以上）
    /// - **手順**:
    ///   1. `accel_rate_hz_s` を 80、`oc_trip_count` を 2、`motor_r_ohm` を 10、`motor_l_h` を 0.7 にする
    /// - **期待値**:
    ///   - 返事は "# ok set <名前> <値> 1.23" で、制御ソフトと模擬モータの値も同じ
    /// - **Verifies**: SPEC-PARAM-001, SPEC-PARAM-004
    #[test]
    #[allow(clippy::float_cmp)]
    fn set_reaches_app_and_motor() {
        let mut t = new_vf();
        for line in [
            "accel_rate_hz_s 80",
            "oc_trip_count 2",
            "motor_r_ohm 10",
            "motor_l_h 0.7",
        ] {
            let reply = run(&mut t, &format!("set {line}"));
            assert_eq!(reply, format!("# ok set {line} 1.23\n"));
        }
        assert_eq!(t.param(VfParam::AccelRate), 80.0);
        assert_eq!(t.oc_trip_count(), 2);
        assert_eq!(t.io().hal().load_ohm(), 10.0);
        assert!((t.io().hal().inductance_h() - 0.7).abs() < 1e-7);
    }

    /// IT-SDBG-03 受け付けない set は、理由を返して何も変えない
    ///
    /// - **目的**: 誤った値や操作の理由が画面に出て、動作が変わらないことを確認する。
    /// - **技法**: 同値分割（断る理由ごと）
    /// - **手順**:
    ///   1. 知らない名前・数でない値・範囲の外・整数でない値・値なし・余分な値・発散する組み合わせ・NaN を指定する
    ///   2. 運転を始め、`oc_threshold_a` 10 を指定する
    ///   3. params の後に余分な語を付ける
    /// - **期待値**:
    ///   - すべて "# error" で始まり、理由の言葉を含む。params の結果は、始めと同じ
    /// - **Verifies**: SPEC-PARAM-002, SPEC-PARAM-003, SPEC-PARAM-005
    #[test]
    fn rejects_with_reason() {
        let mut t = new_vf();
        let before = run(&mut t, "params");
        for (line, reason) in [
            ("set speed 1", "この名前の設定値はありません"),
            ("set v_per_hz fast", "数ではありません: fast"),
            ("set v_per_hz 5x", "数ではありません: 5x"),
            ("set v_per_hz 9", "範囲は 0.5〜8 V/Hz です: 9"),
            ("set oc_threshold_a 16", "範囲は 1〜15 A です: 16"),
            ("set oc_trip_count 1.5", "整数で指定してください"),
            ("set v_per_hz", "名前と値を 1 つずつ"),
            ("set v_per_hz 5 6", "名前と値を 1 つずつ"),
            ("set motor_r_ohm 51", "範囲は 0.1〜50 Ω です: 51"),
            ("set motor_l_h 0.19", "範囲は 0.2〜5 H です: 0.19"),
            ("set motor_l_h nan", "範囲は"),
            ("set accel_rate_hz_s 1e999", "範囲は"),
        ] {
            let reply = run(&mut t, line);
            assert!(reply.starts_with("# error set "), "{reply}");
            assert!(reply.contains(reason), "{reply}");
        }
        t.start(50.0);
        t.tick(0.01);
        assert_eq!(
            run(&mut t, "set oc_threshold_a 10"),
            "# error set oc_threshold_a STOP のときだけ変えられます（今は RUN）\n"
        );
        assert_eq!(
            run(&mut t, "params all"),
            "# error params この指令に値はいりません\n"
        );
        assert_eq!(run(&mut t, "params"), before);
    }

    /// IT-SDBG-04 ベクトル制御の設定値を一覧で返し、制御ソフトと仮想 PMSM に届ける
    ///
    /// - **目的**: 制御方式ごとに正しい一覧が出て、設定値の置き場所（ゲイン・ランプと保護・モータの定数・負荷）に値が反映されることを確認する。
    /// - **技法**: 期待する文字列との一致、同値分割（置き場所ごとに 1 つ以上。モータの定数はすべて）
    /// - **手順**:
    ///   1. ベクトル制御で、params を実行する
    ///   2. 置き場所ごとに値を変え、仮想 PMSM と制御ソフトの値を読む
    ///   3. V/f 制御だけの設定値・範囲の外の値を指定する
    ///   4. 運転を始めてから、過電流しきい値を指定する
    /// - **期待値**:
    ///   - 手順 1: 15 の設定値と "# end params"。モータの定数の範囲は、標準の値の 1/4〜4 倍
    ///   - 手順 2: 指定した値になる。極対数は 2 のまま
    ///   - 手順 3・4: 理由を返して断る
    /// - **Verifies**: SPEC-PARAM-001, SPEC-PARAM-008, SPEC-PARAM-010
    #[test]
    #[allow(clippy::float_cmp)]
    fn vector_control_parameters() {
        let mut t = new_vector();
        assert_eq!(
            run(&mut t, "params"),
            "# param current_kp 6 0.5 20 V/A any\n\
             # param current_ki 600 0 3000 V/(A·s) any\n\
             # param speed_kp 0.8 0 5 A/Hz any\n\
             # param speed_ki 5 0 50 A/(Hz·s) any\n\
             # param accel_rate_hz_s 50 1 200 Hz/s any\n\
             # param iq_max_a 10 0.5 10 A stop\n\
             # param max_voltage_v 200 10 200 V stop\n\
             # param oc_threshold_a 15 1 15 A stop\n\
             # param oc_trip_count 3 1 3 回 stop\n\
             # param load_nm 0 0 10 N·m any\n\
             # param motor_r_ohm 0.5 0.125 2 Ω any\n\
             # param motor_l_h 0.005 0.00125 0.02 H any\n\
             # param motor_flux_wb 0.2 0.05 0.8 Wb any\n\
             # param motor_inertia_kgm2 0.005 0.00125 0.02 kg·m² any\n\
             # param motor_friction_nms 0.001 0.00025 0.004 N·m·s/rad any\n\
             # end params\n"
        );
        for line in [
            "current_kp 8",
            "accel_rate_hz_s 80",
            "oc_trip_count 2",
            "load_nm 3",
            "motor_r_ohm 1",
            "motor_l_h 0.01",
            "motor_flux_wb 0.3",
            "motor_inertia_kgm2 0.02",
            "motor_friction_nms 0.002",
        ] {
            let reply = run(&mut t, &format!("set {line}"));
            assert_eq!(reply, format!("# ok set {line} 1.23\n"));
        }
        assert_eq!(t.controller().param(VecParam::CurrentKp), 8.0);
        assert_eq!(t.param(VfParam::AccelRate), 80.0);
        assert_eq!(t.oc_trip_count(), 2);
        assert_eq!(t.io().hal().load_nm(), 3.0);
        assert_eq!(
            t.io().hal().config(),
            &SimVecInverterConfig {
                r_ohm: 1.0,
                l_h: 0.01,
                flux_wb: 0.3,
                inertia_kgm2: 0.02,
                friction_nms: 0.002,
                pole_pairs: 2.0,
            }
        );

        let before = run(&mut t, "params");
        for (line, reason) in [
            ("set v_per_hz 5", "この名前の設定値はありません"),
            ("set motor_r_ohm 2.1", "範囲は 0.125〜2 Ω です"),
            ("set load_nm 10.1", "範囲は 0〜10 N·m です"),
            ("set speed_ki 51", "範囲は 0〜50 A/(Hz·s) です"),
        ] {
            let reply = run(&mut t, line);
            assert!(reply.contains(reason), "{reply}");
        }
        t.start(10.0);
        t.tick(1e-4);
        assert_eq!(
            run(&mut t, "set oc_threshold_a 10"),
            "# error set oc_threshold_a STOP のときだけ変えられます（今は RUN）\n"
        );
        assert_eq!(run(&mut t, "params"), before);
    }

    /// IT-SDBG-05 ベクトル制御の設定値が範囲の端のどの組み合わせでも、計算が発散しない
    ///
    /// - **目的**: 受け付けた値の組み合わせで、電流が無限大や数でない値（NaN）にならないことを確認する。
    /// - **技法**: 境界値の総当たり（ゲイン 4 つとモータの定数 5 つの最小・最大、512 通り）
    /// - **手順**:
    ///   1. 9 つの設定値を範囲の端にし、加減速レート 200 Hz/s で 100 Hz まで 0.3 s 運転する
    ///   2. 途中の 0.15 s で負荷トルク 10 N·m をかける
    /// - **期待値**:
    ///   - 設定はすべて受け付けられる
    ///   - 電流の大きさは、いつも有限で 30 A 以下（過電流は 15 A で見つけて止めるので、超えるのは判定の 3 回の間だけ）
    /// - **Verifies**: SPEC-PARAM-010
    #[test]
    fn vector_control_stays_finite_at_range_corners() {
        const PARAMS: [(&str, &str, &str); 9] = [
            ("current_kp", "0.5", "20"),
            ("current_ki", "0", "3000"),
            ("speed_kp", "0", "5"),
            ("speed_ki", "0", "50"),
            ("motor_r_ohm", "0.125", "2"),
            ("motor_l_h", "0.00125", "0.02"),
            ("motor_flux_wb", "0.05", "0.8"),
            ("motor_inertia_kgm2", "0.00125", "0.02"),
            ("motor_friction_nms", "0.00025", "0.004"),
        ];
        for bits in 0..512_u32 {
            let mut t = new_vector();
            assert!(run(&mut t, "set accel_rate_hz_s 200").starts_with("# ok"));
            for (k, (name, min, max)) in PARAMS.iter().enumerate() {
                let value = if (bits >> k) & 1 == 1 { max } else { min };
                let reply = run(&mut t, &format!("set {name} {value}"));
                assert!(reply.starts_with("# ok"), "{reply}");
            }
            t.start(100.0);
            let mut peak = 0.0_f32;
            for i in 0..3000 {
                if i == 1500 {
                    t.io_mut().hal_mut().set_load_torque(10.0);
                }
                t.tick(1e-4);
                t.io_mut().hal_mut().step(1e-4);
                assert!(t.current_a().is_finite(), "bits={bits} i={i}");
                peak = peak.max(t.current_a());
            }
            assert!(peak <= 30.0, "bits={bits} peak={peak}");
        }
    }
}
