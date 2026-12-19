//! `sim_inv` の変数を名前で選び、制御周期ごとに出す指令（C 言語版 `app_main/sim_watch.c` と同じ形式）
//!
//! | 指令 | 返事 |
//! |---|---|
//! | `vars` | `# var <名前> <単位>` を変数の数だけ、最後に `# end vars`。1 ms を選べる制御方式では `# period 10`・`# period 1` も出す |
//! | `watch <名前>,…` | `# ok watch …`。以後、CSV の行の次に `@<時刻 s>,<値>,…` を出す（[`WATCH_MAX`] 個まで） |
//! | `watch off` | `# ok watch off`。`@` の行を止める |
//! | `period <ms>` | `# ok period <ms>`。`@` の行を出す間隔を 10 ms か 1 ms にする |

use std::io::{self, Write};

use crate::target::{VecTarget, VfTarget};

/// 一度に選べる変数の数
const WATCH_MAX: usize = 8;

/// 変数の一覧の 1 行
pub struct Var<T> {
    /// 名前（指令で使う）
    name: &'static str,
    /// 単位（なければ "-"）
    unit: &'static str,
    /// 今の値を読む関数
    read: fn(&T) -> f64,
}

/// 1 行を作る
const fn var<T>(name: &'static str, unit: &'static str, read: fn(&T) -> f64) -> Var<T> {
    Var { name, unit, read }
}

/// 変数を計測できる、制御ソフトとモータの組
pub trait Watchable: Sized + 'static {
    /// 変数の一覧（足すときは、ここに 1 行足す）
    const VARS: &'static [Var<Self>];
    /// 1 ms ごとの計測を選べるか
    const HAS_FAST: bool;
}

/// `true` を 1、`false` を 0 にする
fn flag(on: bool) -> f64 {
    f64::from(u8::from(on))
}

/// Trace: SPEC-PARAM-006
impl Watchable for VfTarget {
    const VARS: &'static [Var<Self>] = &[
        var("freq_hz", "Hz", |t| t.freq_hz()),
        var("voltage_v", "V", |t| t.voltage_v()),
        var("current_a", "A", |t| t.current_a()),
        var("target_hz", "Hz", |t| t.target_hz()),
        var("run_cmd", "-", |t| flag(t.run_cmd())),
        var("oc_count", "回", |t| f64::from(t.oc_count())),
        var("gate_on", "-", |t| flag(t.io().hal().gate_on())),
        var("motor_r_ohm", "Ω", |t| t.io().hal().load_ohm()),
    ];
    // 10 ms ごとに計算するので、細かくしても新しい値がない
    const HAS_FAST: bool = false;
}

/// Trace: SPEC-PARAM-009
impl Watchable for VecTarget {
    const VARS: &'static [Var<Self>] = &[
        var("freq_hz", "Hz", |t| f64::from(t.freq_hz())),
        var("voltage_v", "V", |t| f64::from(t.voltage_v())),
        var("current_a", "A", |t| f64::from(t.current_a())),
        var("target_hz", "Hz", |t| f64::from(t.target_hz())),
        var("speed_hz", "Hz", |t| f64::from(t.speed_hz())),
        var("id_a", "A", |t| f64::from(t.current_dq().d)),
        var("iq_a", "A", |t| f64::from(t.current_dq().q)),
        var("iq_ref_a", "A", |t| f64::from(t.current_ref_dq().q)),
        var("vd_v", "V", |t| f64::from(t.voltage_dq().d)),
        var("vq_v", "V", |t| f64::from(t.voltage_dq().q)),
        var("id_integral_v", "V", |t| {
            f64::from(t.controller().current_integral_v().d)
        }),
        var("iq_integral_v", "V", |t| {
            f64::from(t.controller().current_integral_v().q)
        }),
        var("speed_integral_a", "A", |t| {
            f64::from(t.controller().speed_integral_a())
        }),
        var("voltage_limited", "-", |t| {
            flag(t.controller().voltage_limited())
        }),
        var("run_cmd", "-", |t| flag(t.run_cmd())),
        var("oc_count", "回", |t| f64::from(t.oc_count())),
        var("gate_on", "-", |t| flag(t.io().hal().gate_on())),
        var("load_nm", "N·m", |t| f64::from(t.io().hal().load_nm())),
    ];
    const HAS_FAST: bool = true;
}

/// 選んだ変数と、出す間隔
#[derive(Debug, Default, Clone, PartialEq, Eq)]
pub struct Watch {
    /// 選んだ変数の、一覧の中の位置（選んだ順）
    index: Vec<usize>,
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
    pub fn print<T: Watchable>(
        &self,
        target: &T,
        time_s: f64,
        out: &mut impl Write,
    ) -> io::Result<()> {
        if self.index.is_empty() {
            return Ok(());
        }
        let decimals = if self.fast { 3 } else { 2 };
        write!(out, "@{time_s:.decimals$}")?;
        for v in self.index.iter().filter_map(|&i| T::VARS.get(i)) {
            write!(out, ",{:.4}", (v.read)(target))?;
        }
        writeln!(out)
    }
}

/// 名前の一覧（コンマ区切り）を、変数の位置にする。断るときは理由を返す
fn parse_names<T: Watchable>(names: &str) -> Result<Vec<usize>, String> {
    let mut index = Vec::new();
    for name in names.split(',') {
        let i = T::VARS
            .iter()
            .position(|v| v.name == name)
            .ok_or_else(|| format!("この名前の変数はありません: {name}"))?;
        if index.contains(&i) {
            return Err(format!("同じ変数が 2 回あります: {name}"));
        }
        if index.len() == WATCH_MAX {
            return Err(format!("一度に選べるのは {WATCH_MAX} 個までです"));
        }
        index.push(i);
    }
    Ok(index)
}

/// 変数の一覧と、選べる間隔を書く
///
/// Trace: SPEC-PARAM-006, SPEC-PARAM-011
fn list_vars<T: Watchable>(out: &mut impl Write) -> io::Result<()> {
    for v in T::VARS {
        writeln!(out, "# var {} {}", v.name, v.unit)?;
    }
    if T::HAS_FAST {
        writeln!(out, "# period 10\n# period 1")?;
    }
    writeln!(out, "# end vars")
}

/// 変数を選ぶ（断ったときは、前の選択のまま）
///
/// Trace: SPEC-PARAM-007
fn select<T: Watchable>(names: &str, watch: &mut Watch, out: &mut impl Write) -> io::Result<()> {
    if names == "off" {
        watch.index.clear();
        return writeln!(out, "# ok watch off");
    }
    match parse_names::<T>(names) {
        Ok(index) => {
            watch.index = index;
            writeln!(out, "# ok watch {names}")
        }
        Err(why) => writeln!(out, "# error watch {why}"),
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
        ["vars"] => list_vars::<T>(out)?,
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
    /// - **目的**: 波形表示ツールが、選べる変数の名前と単位を受け取れることを確認する。
    /// - **技法**: 期待する文字列との一致、同値分割（余分な語・ほかの指令）
    /// - **手順**:
    ///   1. V/f 制御で vars を実行する
    ///   2. vars all、params、空の行を実行する
    /// - **期待値**:
    ///   - 手順 1: 8 つの変数が 1 行ずつ出て、最後に "# end vars"
    ///   - 手順 2: vars all は "# error vars"、params は変数の指令ではないので何もしない
    /// - **Verifies**: SPEC-PARAM-006
    #[test]
    fn lists_variables() {
        let mut w = Watch::default();
        assert_eq!(
            run::<VfTarget>(&mut w, "vars"),
            "# var freq_hz Hz\n\
             # var voltage_v V\n\
             # var current_a A\n\
             # var target_hz Hz\n\
             # var run_cmd -\n\
             # var oc_count 回\n\
             # var gate_on -\n\
             # var motor_r_ohm Ω\n\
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
    /// - **目的**: 8 つの変数が、どれも制御ソフトと模擬モータの今の値になることを確認する。
    /// - **技法**: 同値分割（運転前・運転中・過電流の判定中）、境界値分析（上限の 8 個）
    /// - **手順**:
    ///   1. 何も選ばずに出す
    ///   2. 8 つすべてを選んで出す
    ///   3. 50 Hz で運転し、1 周期進めてから出す
    ///   4. しきい値を 1 A に下げて運転し直し、電流が 1 A を超えた周期で出す
    ///   5. watch off の後に出す
    /// - **期待値**:
    ///   - 手順 1・5: 何も出ない
    ///   - 手順 2: 抵抗だけ 20、ほかは 0
    ///   - 手順 3: 周波数 0.5、電圧 2、電流 0、目標 50、運転指令 1、判定 0 回、ゲート 1、抵抗 20
    ///   - 手順 4: 判定が続いた回数は 1
    /// - **Verifies**: SPEC-PARAM-006, SPEC-PARAM-007
    #[test]
    fn prints_selected_values_in_order() {
        let mut t = new_vf();
        let mut w = Watch::default();
        assert_eq!(print(&w, &t), "");
        let all = "freq_hz,voltage_v,current_a,target_hz,run_cmd,oc_count,gate_on,motor_r_ohm";
        assert_eq!(
            run::<VfTarget>(&mut w, &format!("watch {all}")),
            format!("# ok watch {all}\n")
        );
        assert_eq!(
            print(&w, &t),
            "@1.23,0.0000,0.0000,0.0000,0.0000,0.0000,0.0000,0.0000,20.0000\n"
        );

        t.start(50.0);
        t.tick(0.01);
        assert_eq!(
            print(&w, &t),
            "@1.23,0.5000,2.0000,0.0000,50.0000,1.0000,0.0000,1.0000,20.0000\n"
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
    }

    /// IT-SWCH-03 受け付けない watch は、理由を返して選択を変えない
    ///
    /// - **目的**: 誤った指定で、出ている波形が途切れたり入れ替わったりしないことを確認する。
    /// - **技法**: 同値分割（断る理由ごと）、境界値分析（上限の次の 9 個）
    /// - **手順**:
    ///   1. `target_hz` を選ぶ
    ///   2. 知らない名前・名前の一部・空の名前・重複・名前なし・余分な語を指定する
    ///   3. ベクトル制御で、9 個の変数を指定する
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
        let before = w.clone();
        let nine: Vec<&str> = VecTarget::VARS.iter().take(9).map(|v| v.name).collect();
        assert_eq!(
            run::<VecTarget>(&mut w, &format!("watch {}", nine.join(","))),
            "# error watch 一度に選べるのは 8 個までです\n"
        );
        assert_eq!(w, before);
    }

    /// IT-SWCH-04 ベクトル制御の変数の一覧と値
    ///
    /// - **目的**: 18 の変数が、どれもベクトル制御のソフトと仮想 PMSM の今の値になることを確認する。
    /// - **技法**: 期待する文字列との一致、制御ソフトから読んだ値との比較
    /// - **手順**:
    ///   1. ベクトル制御で vars を実行する
    ///   2. 電圧の上限を 10 V、負荷トルクを 1 N·m にし、30 Hz の運転を始めて 0.2 s 進める
    ///   3. 18 の変数を 1 つずつ選んで出す
    /// - **期待値**:
    ///   - 手順 1: 18 の変数と、選べる間隔 10 ms・1 ms、最後に "# end vars"
    ///   - 手順 3: どの値も、制御ソフトと仮想 PMSM から読んだ値と同じ（誤差 1e-4 以内）。電圧は上限に収めている
    /// - **Verifies**: SPEC-PARAM-009, SPEC-PARAM-011
    #[test]
    fn vector_control_variables() {
        let mut t = new_vector();
        let mut w = Watch::default();
        assert_eq!(
            run::<VecTarget>(&mut w, "vars"),
            "# var freq_hz Hz\n\
             # var voltage_v V\n\
             # var current_a A\n\
             # var target_hz Hz\n\
             # var speed_hz Hz\n\
             # var id_a A\n\
             # var iq_a A\n\
             # var iq_ref_a A\n\
             # var vd_v V\n\
             # var vq_v V\n\
             # var id_integral_v V\n\
             # var iq_integral_v V\n\
             # var speed_integral_a A\n\
             # var voltage_limited -\n\
             # var run_cmd -\n\
             # var oc_count 回\n\
             # var gate_on -\n\
             # var load_nm N·m\n\
             # period 10\n\
             # period 1\n\
             # end vars\n"
        );

        assert_eq!(t.set_vec_param(VecParam::MaxVoltage, 10.0), Ok(()));
        t.io_mut().hal_mut().set_load_torque(1.0);
        t.start(30.0);
        for _ in 0..2000 {
            t.tick(1e-4);
            t.io_mut().hal_mut().step(1e-4);
        }
        let (i, v) = (t.current_dq(), t.voltage_dq());
        let integral = t.controller().current_integral_v();
        assert!(t.controller().voltage_limited());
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
        ] {
            run::<VecTarget>(&mut w, &format!("watch {name}"));
            let line = print(&w, &t);
            let text = line.trim_end().strip_prefix("@1.23,").expect("time");
            let shown: f64 = text.parse().expect("number");
            assert!((shown - f64::from(value)).abs() < 1e-4, "{name} {line}");
        }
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
