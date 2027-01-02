//! `sim_inv` の信号（ディジタル・アナログ・変数）を名前で選び、制御周期ごとに出す指令（C 言語版 `app_main/sim_watch.c` と同じ形式）
//!
//! | 指令 | 返事 |
//! |---|---|
//! | `vars` | `# var <名前> <単位> <種類>` を信号の数だけ、`# max <同時に選べる数>`、最後に `# end vars`。1 ms を選べる制御方式では `# period 10`・`# period 1` も出す |
//! | `watch <名前>,…` | `# ok watch …`。以後、CSV の行の次に `@<時刻 s>,<値>,…` を出す |
//! | `watch off` | `# ok watch off`。`@` の行を止める |
//! | `period <ms>` | `# ok period <ms>`。`@` の行を出す間隔を 10 ms か 1 ms にする |

use std::io::{self, Write};

use inv_app::InverterState;
use inv_hal_sim::SimVecMeasure;

use crate::monitor::{Monitor, Monitored, SelectError, Signal};
use crate::target::{VecTarget, VfTarget};

/// 信号を `@` の行に出せる、制御ソフトとモータの組
pub trait Watchable: Monitored {
    /// 1 ms ごとの計測を選べるか
    const HAS_FAST: bool;
}

/// `true` を 1、`false` を 0 にする
fn flag(on: bool) -> f64 {
    f64::from(u8::from(on))
}

/// 状態の番号（C 言語版の `InvState` と同じ）
const fn state_number(state: InverterState) -> f64 {
    match state {
        InverterState::Stop => 0.0,
        InverterState::Run => 1.0,
        InverterState::Fault => 2.0,
    }
}

/// 仮想 PMSM の今の物理量
fn motor(t: &VecTarget) -> SimVecMeasure {
    t.io().hal().measure()
}

/// Trace: SPEC-PARAM-006
impl Monitored for VfTarget {
    const SIGNALS: &'static [Signal<Self>] = &[
        Signal::analog("freq_hz", "Hz", |t| t.freq_hz()),
        Signal::analog("voltage_v", "V", |t| t.voltage_v()),
        Signal::analog("current_a", "A", |t| t.current_a()),
        Signal::variable("target_hz", "Hz", |t| t.target_hz()),
        Signal::digital("run_cmd", |t| flag(t.run_cmd())),
        Signal::variable("oc_count", "回", |t| f64::from(t.oc_count())),
        Signal::digital("gate_on", |t| flag(t.io().hal().gate_on())),
        Signal::analog("motor_r_ohm", "Ω", |t| t.io().hal().load_ohm()),
        Signal::variable("state", "-", |t| state_number(t.state())),
        Signal::digital("fault", |t| flag(t.state() == InverterState::Fault)),
    ];
}

impl Watchable for VfTarget {
    // 10 ms ごとに計算するので、細かくしても新しい値がない
    const HAS_FAST: bool = false;
}

/// Trace: SPEC-PARAM-009
impl Monitored for VecTarget {
    const SIGNALS: &'static [Signal<Self>] = &[
        Signal::variable("freq_hz", "Hz", |t| f64::from(t.freq_hz())),
        Signal::analog("voltage_v", "V", |t| f64::from(t.voltage_v())),
        Signal::analog("current_a", "A", |t| f64::from(t.current_a())),
        Signal::variable("target_hz", "Hz", |t| f64::from(t.target_hz())),
        Signal::analog("speed_hz", "Hz", |t| f64::from(t.speed_hz())),
        Signal::variable("id_a", "A", |t| f64::from(t.current_dq().d)),
        Signal::variable("iq_a", "A", |t| f64::from(t.current_dq().q)),
        Signal::variable("iq_ref_a", "A", |t| f64::from(t.current_ref_dq().q)),
        Signal::variable("vd_v", "V", |t| f64::from(t.voltage_dq().d)),
        Signal::variable("vq_v", "V", |t| f64::from(t.voltage_dq().q)),
        Signal::variable("id_integral_v", "V", |t| {
            f64::from(t.controller().current_integral_v().d)
        }),
        Signal::variable("iq_integral_v", "V", |t| {
            f64::from(t.controller().current_integral_v().q)
        }),
        Signal::variable("speed_integral_a", "A", |t| {
            f64::from(t.controller().speed_integral_a())
        }),
        Signal::digital("voltage_limited", |t| {
            flag(t.controller().voltage_limited())
        }),
        Signal::digital("run_cmd", |t| flag(t.run_cmd())),
        Signal::variable("oc_count", "回", |t| f64::from(t.oc_count())),
        Signal::digital("gate_on", |t| flag(t.io().hal().gate_on())),
        Signal::analog("load_nm", "N·m", |t| f64::from(t.io().hal().load_nm())),
        Signal::variable("state", "-", |t| state_number(t.state())),
        Signal::digital("fault", |t| flag(t.state() == InverterState::Fault)),
        Signal::variable("id_ref_a", "A", |t| f64::from(t.current_ref_dq().d)),
        Signal::analog("iu_a", "A", |t| f64::from(motor(t).currents_a[0])),
        Signal::analog("iv_a", "A", |t| f64::from(motor(t).currents_a[1])),
        Signal::analog("iw_a", "A", |t| f64::from(motor(t).currents_a[2])),
        Signal::analog("vu_v", "V", |t| f64::from(motor(t).voltages_v[0])),
        Signal::analog("vv_v", "V", |t| f64::from(motor(t).voltages_v[1])),
        Signal::analog("vw_v", "V", |t| f64::from(motor(t).voltages_v[2])),
        Signal::analog("angle_rad", "rad", |t| f64::from(motor(t).angle_rad)),
        Signal::analog("motor_speed_rad_s", "rad/s", |t| {
            f64::from(motor(t).speed_rad_s)
        }),
        Signal::analog("torque_nm", "N·m", |t| f64::from(motor(t).torque_nm)),
        Signal::variable("elec_angle_rad", "rad", |t| f64::from(t.elec_angle_rad())),
    ];
}

impl Watchable for VecTarget {
    const HAS_FAST: bool = true;
}

/// 選んだ変数と、出す間隔
#[derive(Debug, Default, Clone, PartialEq, Eq)]
pub struct Watch {
    /// 選んだ信号
    monitor: Monitor,
    /// `true`: 1 ms ごと / `false`: 10 ms ごと
    fast: bool,
}

impl Watch {
    /// 1 ms ごとに出すか
    ///
    /// Trace: SPEC-PARAM-011
    pub const fn fast(&self) -> bool {
        self.fast
    }

    /// 選んだ変数の今の値を 1 行で書く（選んでいなければ何も書かない）
    ///
    /// # Errors
    /// 書けないとき、その理由を返す。
    ///
    /// Trace: SPEC-PARAM-007, SPEC-PARAM-011
    pub fn print<T: Monitored>(
        &self,
        target: &T,
        time_s: f64,
        out: &mut impl Write,
    ) -> io::Result<()> {
        if self.monitor.is_empty() {
            return Ok(());
        }
        let decimals = if self.fast { 3 } else { 2 };
        write!(out, "@{time_s:.decimals$}")?;
        for value in self.monitor.values(target) {
            write!(out, ",{value:.4}")?;
        }
        writeln!(out)
    }
}

/// 信号の一覧・同時に選べる数・選べる間隔を書く
///
/// Trace: SPEC-PARAM-006, SPEC-PARAM-011
fn list_vars<T: Watchable>(watch: &Watch, out: &mut impl Write) -> io::Result<()> {
    for s in T::SIGNALS {
        writeln!(out, "# var {} {} {}", s.name, s.unit, s.kind.as_str())?;
    }
    writeln!(out, "# max {}", watch.monitor.limit())?;
    if T::HAS_FAST {
        writeln!(out, "# period 10\n# period 1")?;
    }
    writeln!(out, "# end vars")
}

/// 変数を選ぶ（断ったときは、前の選択のまま）
///
/// Trace: SPEC-PARAM-007
fn select<T: Monitored>(names: &str, watch: &mut Watch, out: &mut impl Write) -> io::Result<()> {
    if names == "off" {
        watch.monitor.clear();
        return writeln!(out, "# ok watch off");
    }
    match watch.monitor.select::<T>(names) {
        Ok(()) => writeln!(out, "# ok watch {names}"),
        Err(SelectError::Unknown(name)) => {
            writeln!(out, "# error watch この名前の変数はありません: {name}")
        }
        Err(SelectError::Duplicate(name)) => {
            writeln!(out, "# error watch 同じ変数が 2 回あります: {name}")
        }
        Err(SelectError::TooMany) => writeln!(
            out,
            "# error watch 一度に選べるのは {} 個までです",
            watch.monitor.limit()
        ),
    }
}

/// 出す間隔を変える（断ったときは、前の間隔のまま）
///
/// Trace: SPEC-PARAM-011
fn set_period<T: Watchable>(text: &str, watch: &mut Watch, out: &mut impl Write) -> io::Result<()> {
    match text {
        "1" if !T::HAS_FAST => writeln!(
            out,
            "# error period V/f 制御は 10 ms ごとに計算するので、1 ms は選べません"
        ),
        "1" | "10" => {
            watch.fast = text == "1";
            writeln!(out, "# ok period {text}")
        }
        _ => writeln!(out, "# error period 選べる間隔は 10 か 1 [ms] です: {text}"),
    }
}

/// 変数の指令（`vars`・`watch`・`period`）を 1 つ実行し、返事を書く。`false` は、変数の指令ではないので何もしなかった
///
/// # Errors
/// 返事を書けないとき、その理由を返す。受け付けない指令は、エラーではなく返事で知らせる。
///
/// Trace: SPEC-PARAM-006, SPEC-PARAM-007, SPEC-PARAM-011
pub fn execute<T: Watchable>(
    text: &str,
    watch: &mut Watch,
    out: &mut impl Write,
) -> io::Result<bool> {
    let words: Vec<&str> = text.split_whitespace().collect();
    match words[..] {
        ["vars"] => list_vars::<T>(watch, out)?,
        ["vars", ..] => writeln!(out, "# error vars この指令に値はいりません")?,
        ["period", ms] => set_period::<T>(ms, watch, out)?,
        ["period", ..] => set_period::<T>("", watch, out)?,
        ["watch", names] => select::<T>(names, watch, out)?,
        ["watch", ..] => writeln!(
            out,
            "# error watch 変数の名前をコンマで区切って（空白なしで）指定してください"
        )?,
        _ => return Ok(false),
    }
    Ok(true)
}

#[cfg(test)]
mod integration_tests {
    //! 変数の指令と制御ソフト・模擬モータのコンポーネント統合テスト
    //! （IT-SWCH-01〜05、C 言語版 `tests/integration/test_sim_watch.cpp` と同じケース）

    use super::*;
    use crate::target::{new_vector, new_vf};
    use inv_app::vector::VecParam;
    use inv_app::{InverterState, VfParam};

    /// 指令を 1 つ実行し、返事を受け取る（変数の指令でなければ "(no)"）
    fn run<T: Watchable>(watch: &mut Watch, line: &str) -> String {
        let mut out = Vec::new();
        if !execute::<T>(line, watch, &mut out).expect("write") {
            return "(no)".to_owned();
        }
        String::from_utf8(out).expect("utf-8")
    }

    /// 選んだ変数の行を受け取る（時刻は 1.23 s とする）
    fn print(watch: &Watch, target: &impl Watchable) -> String {
        let mut out = Vec::new();
        watch.print(target, 1.23, &mut out).expect("write");
        String::from_utf8(out).expect("utf-8")
    }

    /// IT-SWCH-01 vars で変数の一覧を返す
    ///
    /// - **目的**: 波形表示ツールが、選べる信号の名前・単位・種類と、同時に選べる数を受け取れることを確認する。
    /// - **技法**: 期待する文字列との一致、同値分割（余分な語・ほかの指令）
    /// - **手順**:
    ///   1. V/f 制御で vars を実行する
    ///   2. vars all、params、空の行を実行する
    /// - **期待値**:
    ///   - 手順 1: 10 の信号が 1 行ずつ出て、"# max 32"、最後に "# end vars"
    ///   - 手順 2: vars all は "# error vars"、params は変数の指令ではないので何もしない
    /// - **Verifies**: SPEC-PARAM-006
    #[test]
    fn lists_variables() {
        let mut w = Watch::default();
        assert_eq!(
            run::<VfTarget>(&mut w, "vars"),
            "# var freq_hz Hz analog\n\
             # var voltage_v V analog\n\
             # var current_a A analog\n\
             # var target_hz Hz variable\n\
             # var run_cmd - digital\n\
             # var oc_count 回 variable\n\
             # var gate_on - digital\n\
             # var motor_r_ohm Ω analog\n\
             # var state - variable\n\
             # var fault - digital\n\
             # max 32\n\
             # end vars\n"
        );
        assert_eq!(
            run::<VfTarget>(&mut w, "vars all"),
            "# error vars この指令に値はいりません\n"
        );
        assert_eq!(run::<VfTarget>(&mut w, "params"), "(no)");
        assert_eq!(run::<VfTarget>(&mut w, ""), "(no)");
    }

    /// IT-SWCH-02 選んだ変数の今の値を、選んだ順に出す
    ///
    /// - **目的**: 10 の信号が、どれも制御ソフトと模擬モータの今の値になることを確認する。
    /// - **技法**: 同値分割（運転前・運転中・過電流の判定中）
    /// - **手順**:
    ///   1. 何も選ばずに出す
    ///   2. 10 すべてを選んで出す
    ///   3. 50 Hz で運転し、1 周期進めてから出す
    ///   4. しきい値を 1 A に下げて運転し直し、電流が 1 A を超えた周期で出す
    ///   5. watch off の後に出す
    ///   6. 負荷抵抗を 0.5 Ω に下げ、FAULT になってから状態・異常・ゲートを出す
    /// - **期待値**:
    ///   - 手順 1・5: 何も出ない
    ///   - 手順 2: 抵抗だけ 20、ほかは 0
    ///   - 手順 3: 周波数 0.5、電圧 2、電流 0、目標 50、運転指令 1、判定 0 回、ゲート 1、抵抗 20、状態 1（RUN）、異常 0
    ///   - 手順 4: 判定が続いた回数は 1
    ///   - 手順 6: 状態 2（FAULT）、異常 1、ゲート 0
    /// - **Verifies**: SPEC-PARAM-006, SPEC-PARAM-007
    #[test]
    fn prints_selected_values_in_order() {
        let mut t = new_vf();
        let mut w = Watch::default();
        assert_eq!(print(&w, &t), "");
        let all = "freq_hz,voltage_v,current_a,target_hz,run_cmd,oc_count,gate_on,motor_r_ohm,state,fault";
        assert_eq!(
            run::<VfTarget>(&mut w, &format!("watch {all}")),
            format!("# ok watch {all}\n")
        );
        assert_eq!(
            print(&w, &t),
            "@1.23,0.0000,0.0000,0.0000,0.0000,0.0000,0.0000,0.0000,20.0000,0.0000,0.0000\n"
        );

        t.start(50.0);
        t.tick(0.01);
        assert_eq!(
            print(&w, &t),
            "@1.23,0.5000,2.0000,0.0000,50.0000,1.0000,0.0000,1.0000,20.0000,1.0000,0.0000\n"
        );

        t.stop();
        t.tick(0.01);
        assert_eq!(t.state(), InverterState::Stop);
        assert_eq!(t.set_param(VfParam::OcThreshold, 1.0), Ok(()));
        t.start(50.0);
        for _ in 0..100 {
            if t.current_a() > 1.0 {
                break;
            }
            t.io_mut().hal_mut().step(0.01);
            t.tick(0.01);
        }
        run::<VfTarget>(&mut w, "watch oc_count,gate_on");
        assert_eq!(print(&w, &t), "@1.23,1.0000,1.0000\n");
        assert_eq!(run::<VfTarget>(&mut w, "watch off"), "# ok watch off\n");
        assert_eq!(print(&w, &t), "");

        t.io_mut().hal_mut().set_load_ohm(0.5);
        for _ in 0..1000 {
            if t.state() == InverterState::Fault {
                break;
            }
            t.io_mut().hal_mut().step(0.01);
            t.tick(0.01);
        }
        run::<VfTarget>(&mut w, "watch state,fault,gate_on");
        assert_eq!(print(&w, &t), "@1.23,2.0000,1.0000,0.0000\n");
    }

    /// IT-SWCH-03 受け付けない watch は、理由を返して選択を変えない
    ///
    /// - **目的**: 誤った指定で、出ている波形が途切れたり入れ替わったりしないことを確認する。
    /// - **技法**: 同値分割（断る理由ごと）
    /// - **手順**:
    ///   1. `target_hz` を選ぶ
    ///   2. 知らない名前・名前の一部・空の名前・重複・名前なし・余分な語を指定する
    /// - **期待値**:
    ///   - すべて "# error watch" と理由が返り、選択は変わらない
    /// - **Verifies**: SPEC-PARAM-007
    #[test]
    fn rejects_with_reason_and_keeps_selection() {
        let t = new_vf();
        let mut w = Watch::default();
        run::<VfTarget>(&mut w, "watch target_hz");
        for (line, reason) in [
            ("watch speed", "この名前の変数はありません: speed"),
            ("watch freq", "この名前の変数はありません: freq"),
            ("watch freq_hz,", "この名前の変数はありません: "),
            ("watch freq_hz,,run_cmd", "この名前の変数はありません: "),
            ("watch freq_hz,freq_hz", "同じ変数が 2 回あります: freq_hz"),
            ("watch", "コンマで区切って"),
            ("watch freq_hz run_cmd", "コンマで区切って"),
        ] {
            let reply = run::<VfTarget>(&mut w, line);
            assert!(reply.starts_with("# error watch "), "{reply}");
            assert!(reply.contains(reason), "{reply}");
            assert_eq!(print(&w, &t), "@1.23,0.0000\n", "{line}");
        }
    }

    /// IT-SWCH-04 ベクトル制御の変数の一覧と値
    ///
    /// - **目的**: 31 の信号が、どれもベクトル制御のソフトと仮想 PMSM の今の値になることを確認する。
    /// - **技法**: 期待する文字列との一致、制御ソフトから読んだ値との比較
    /// - **手順**:
    ///   1. ベクトル制御で vars を実行する
    ///   2. 電圧の上限を 10 V、負荷トルクを 1 N·m にし、30 Hz の運転を始めて 0.2 s 進める
    ///   3. 31 の信号を 1 つずつ選んで出す
    ///   4. 31 の信号を 1 行で全部選んで出す
    /// - **期待値**:
    ///   - 手順 1: 31 の信号と、"# max 32"、選べる間隔 10 ms・1 ms、最後に "# end vars"
    ///   - 手順 3: どの値も、制御ソフトと仮想 PMSM から読んだ値と同じ（誤差 1e-4 以内）。電圧は上限に収めている。三相の電圧から求めた大きさは、制御ソフトの電圧ベクトルの大きさと同じ（誤差 1e-3 V 以内）
    ///   - 手順 4: 手順 3 の値が、選んだ順に 1 行に並ぶ
    /// - **Verifies**: SPEC-PARAM-009, SPEC-PARAM-011
    #[test]
    fn vector_control_variables() {
        let mut t = new_vector();
        let mut w = Watch::default();
        assert_eq!(
            run::<VecTarget>(&mut w, "vars"),
            "# var freq_hz Hz variable\n\
             # var voltage_v V analog\n\
             # var current_a A analog\n\
             # var target_hz Hz variable\n\
             # var speed_hz Hz analog\n\
             # var id_a A variable\n\
             # var iq_a A variable\n\
             # var iq_ref_a A variable\n\
             # var vd_v V variable\n\
             # var vq_v V variable\n\
             # var id_integral_v V variable\n\
             # var iq_integral_v V variable\n\
             # var speed_integral_a A variable\n\
             # var voltage_limited - digital\n\
             # var run_cmd - digital\n\
             # var oc_count 回 variable\n\
             # var gate_on - digital\n\
             # var load_nm N·m analog\n\
             # var state - variable\n\
             # var fault - digital\n\
             # var id_ref_a A variable\n\
             # var iu_a A analog\n\
             # var iv_a A analog\n\
             # var iw_a A analog\n\
             # var vu_v V analog\n\
             # var vv_v V analog\n\
             # var vw_v V analog\n\
             # var angle_rad rad analog\n\
             # var motor_speed_rad_s rad/s analog\n\
             # var torque_nm N·m analog\n\
             # var elec_angle_rad rad variable\n\
             # max 32\n\
             # period 10\n\
             # period 1\n\
             # end vars\n"
        );

        assert_eq!(t.set_vec_param(VecParam::MaxVoltage, 10.0), Ok(()));
        t.io_mut().hal_mut().set_load_torque(1.0);
        t.start(30.0);
        let mut elec_angle = 0.0;
        for _ in 0..2000 {
            // 制御ソフトが計測するのは、仮想 PMSM を進める前の角度（極対数 2）
            elec_angle = (2.0 * t.io().hal().measure().angle_rad) % (2.0 * core::f32::consts::PI);
            t.tick(1e-4);
            t.io_mut().hal_mut().step(1e-4);
        }
        let (i, v) = (t.current_dq(), t.voltage_dq());
        let integral = t.controller().current_integral_v();
        assert!(t.controller().voltage_limited());
        let now = t.io().hal().measure();
        let (mut names, mut values) = (Vec::new(), String::new());
        for (name, value) in [
            ("freq_hz", t.freq_hz()),
            ("voltage_v", t.voltage_v()),
            ("current_a", t.current_a()),
            ("target_hz", 30.0),
            ("speed_hz", t.speed_hz()),
            ("id_a", i.d),
            ("iq_a", i.q),
            ("iq_ref_a", t.current_ref_dq().q),
            ("vd_v", v.d),
            ("vq_v", v.q),
            ("id_integral_v", integral.d),
            ("iq_integral_v", integral.q),
            ("speed_integral_a", t.controller().speed_integral_a()),
            ("voltage_limited", 1.0),
            ("run_cmd", 1.0),
            ("oc_count", 0.0),
            ("gate_on", 1.0),
            ("load_nm", 1.0),
            ("state", 1.0),
            ("fault", 0.0),
            ("id_ref_a", 0.0),
            ("iu_a", now.currents_a[0]),
            ("iv_a", now.currents_a[1]),
            ("iw_a", now.currents_a[2]),
            ("vu_v", now.voltages_v[0]),
            ("vv_v", now.voltages_v[1]),
            ("vw_v", now.voltages_v[2]),
            ("angle_rad", now.angle_rad),
            ("motor_speed_rad_s", now.speed_rad_s),
            ("torque_nm", now.torque_nm),
            ("elec_angle_rad", elec_angle),
        ] {
            run::<VecTarget>(&mut w, &format!("watch {name}"));
            let line = print(&w, &t);
            let text = line.trim_end().strip_prefix("@1.23,").expect("time");
            let shown: f64 = text.parse().expect("number");
            assert!((shown - f64::from(value)).abs() < 1e-4, "{name} {line}");
            names.push(name);
            values = format!("{values},{text}");
        }
        let names = names.join(",");
        assert_eq!(
            run::<VecTarget>(&mut w, &format!("watch {names}")),
            format!("# ok watch {names}\n")
        );
        assert_eq!(print(&w, &t), format!("@1.23{values}\n"));
        // 最後に指令した電圧ベクトルの大きさは、三相の瞬時値から求めた大きさと同じ（振幅を保つ変換）
        let square: f32 = now.voltages_v.iter().map(|v| v * v).sum();
        assert!(((square * 2.0 / 3.0).sqrt() - t.voltage_v()).abs() < 1e-3);
    }

    /// IT-SWCH-05 計測の間隔を選ぶ。V/f 制御では 1 ms を断る
    ///
    /// - **目的**: 新しい値のない間隔を選べないことと、断っても前の間隔のままになることを確認する。
    /// - **技法**: デシジョンテーブル（制御方式 × 間隔）、同値分割（選べない間隔・値なし）
    /// - **手順**:
    ///   1. V/f 制御で、period 10・period 1 を実行する
    ///   2. ベクトル制御で、period 1、続けて period 5・period・period 10 を実行する
    /// - **期待値**:
    ///   - V/f 制御: 10 は受け付け、1 は断る。変数の行の時刻は小数点以下 2 桁
    ///   - ベクトル制御: 1 は受け付け、時刻は小数点以下 3 桁になる。5 と値なしは断り、3 桁のまま。10 で 2 桁に戻る
    /// - **Verifies**: SPEC-PARAM-011
    #[test]
    fn selects_period() {
        let mut w = Watch::default();
        run::<VfTarget>(&mut w, "watch run_cmd");
        assert_eq!(run::<VfTarget>(&mut w, "period 10"), "# ok period 10\n");
        let reply = run::<VfTarget>(&mut w, "period 1");
        assert!(reply.starts_with("# error period V/f 制御は"), "{reply}");
        assert_eq!(print(&w, &new_vf()), "@1.23,0.0000\n");

        let t = new_vector();
        run::<VecTarget>(&mut w, "watch run_cmd");
        assert_eq!(run::<VecTarget>(&mut w, "period 1"), "# ok period 1\n");
        assert_eq!(print(&w, &t), "@1.230,0.0000\n");
        assert_eq!(
            run::<VecTarget>(&mut w, "period 5"),
            "# error period 選べる間隔は 10 か 1 [ms] です: 5\n"
        );
        let reply = run::<VecTarget>(&mut w, "period");
        assert!(reply.starts_with("# error period 選べる間隔は"), "{reply}");
        assert_eq!(print(&w, &t), "@1.230,0.0000\n");
        assert_eq!(run::<VecTarget>(&mut w, "period 10"), "# ok period 10\n");
        assert_eq!(print(&w, &t), "@1.23,0.0000\n");
    }
}
