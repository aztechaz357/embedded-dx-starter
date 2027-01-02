//! 調整用のファームウェアだけが受け付ける、設定値と変数の指令（C 言語版 `firmware/inverter_tune.c` と同じ形式）
//!
//! | 指令 | 返事 |
//! |---|---|
//! | `params` | `# param <名前> <今の値> <最小> <最大> <単位> <any か stop>` を 5 行、最後に `# end params` |
//! | `set <名前> <値>` | `# ok set <名前> <新しい値> <時刻 s>` か `# error set <名前> <理由>` |
//! | `vars` | `# var <名前> <単位> <種類>` を 19 行、`# max 4`、最後に `# end vars` |
//! | `watch <名前>,…` | `# ok watch …`。以後、CSV の行の次に `@<時刻 s>,<値>,…` を送る |
//! | `watch off`・`period 10` | 選択をやめる・10 ms ごとに送る（ほかの間隔はない） |
//!
//! 仮想評価ボードだけで使い、実機には書き込まない。レジスタを使わないので、PC でテストできる。
#![no_std]

use core::array;
use core::fmt::{self, Display, Formatter, Write};

use inv_app::control_task::ControlTask;
use inv_app::{oc_trip_count_range, InverterApp, InverterState, ParamError, ParamRange, VfParam};
use inv_hal_stm32::Measure;
use inv_middleware::inverter_io::InverterPort;

/// 一度に選べる変数の数（UART で送れる量から決めた）
pub const WATCH_MAX: usize = 4;
/// 1 秒に記録する行の数
const RECORD_HZ: u32 = 100;
/// 送る電流の上限 \[A\]（計測できないときの無限大を、CSV の行と同じ数にする）
const MAX_SHOWN_A: f64 = 999.999;
/// この部品が扱う指令の、最初の語
const WORDS: [&str; 5] = ["set", "params", "watch", "vars", "period"];

/// 設定値の置き場所
#[derive(Debug, Clone, Copy)]
enum Place {
    /// V/f 制御の設定値
    App(VfParam),
    /// 過電流の判定回数
    TripCount,
}

impl Place {
    /// 変えてよい範囲と条件
    fn range<P: InverterPort>(self, app: &InverterApp<P>) -> ParamRange {
        match self {
            Self::App(id) => app.param_range(id),
            Self::TripCount => oc_trip_count_range(),
        }
    }

    /// 今の値
    fn get<P: InverterPort>(self, app: &InverterApp<P>) -> f64 {
        match self {
            Self::App(id) => app.param(id),
            Self::TripCount => f64::from(app.oc_trip_count()),
        }
    }

    /// 値を変える。受け付けないときは、何も変えない
    fn set<P: InverterPort>(self, app: &mut InverterApp<P>, value: f64) -> Result<(), ParamError> {
        match self {
            Self::App(id) => app.set_param(id, value),
            Self::TripCount => app.set_oc_trip_count(value),
        }
    }
}

/// 設定値の一覧の 1 行
struct Param {
    /// 名前（指令で使う）
    name: &'static str,
    /// 単位
    unit: &'static str,
    /// 置き場所
    place: Place,
}

/// 変えられる設定値（順番と単位は `sim_inv` と同じ）
const PARAMS: [Param; 5] = [
    Param {
        name: "v_per_hz",
        unit: "V/Hz",
        place: Place::App(VfParam::VPerHz),
    },
    Param {
        name: "accel_rate_hz_s",
        unit: "Hz/s",
        place: Place::App(VfParam::AccelRate),
    },
    Param {
        name: "max_voltage_v",
        unit: "V",
        place: Place::App(VfParam::MaxVoltage),
    },
    Param {
        name: "oc_threshold_a",
        unit: "A",
        place: Place::App(VfParam::OcThreshold),
    },
    Param {
        name: "oc_trip_count",
        unit: "回",
        place: Place::TripCount,
    },
];

/// 選べる変数の名前・単位・種類（順番は [`Values`] の中と同じ）
const VARS: [(&str, &str, &str); 19] = [
    ("freq_hz", "Hz", "analog"),
    ("voltage_v", "V", "analog"),
    ("current_a", "A", "analog"),
    ("target_hz", "Hz", "variable"),
    ("run_cmd", "-", "digital"),
    ("oc_count", "回", "variable"),
    ("gate_on", "-", "digital"),
    ("state", "-", "variable"),
    ("fault", "-", "digital"),
    ("iu_a", "A", "analog"),
    ("iv_a", "A", "analog"),
    ("iw_a", "A", "analog"),
    ("vu_v", "V", "analog"),
    ("vv_v", "V", "analog"),
    ("vw_v", "V", "analog"),
    ("duty_u", "%", "variable"),
    ("duty_v", "%", "variable"),
    ("duty_w", "%", "variable"),
    ("phase_rad", "rad", "variable"),
];

/// 同じ周期にそろえて読んだ、すべての変数の値
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct Values([f64; VARS.len()]);

impl Values {
    /// アプリケーションの値と、同じ割り込み禁止区間で読んだ実機インバータの値を組にする
    ///
    /// Trace: SPEC-FW-014
    pub fn of<P: InverterPort>(app: &InverterApp<P>, measure: &Measure) -> Self {
        let [iu_a, iv_a, iw_a] = measure.current_a.map(shown_current);
        let [vu_v, vv_v, vw_v] = measure.voltage_v.map(f64::from);
        let [duty_u, duty_v, duty_w] = measure.duty.map(|d| f64::from(d) * 100.0);
        let (state, fault) = match app.state() {
            InverterState::Stop => (0.0, 0.0),
            InverterState::Run => (1.0, 0.0),
            InverterState::Fault => (2.0, 1.0),
        };
        Self([
            app.freq_hz(),
            app.voltage_v(),
            app.current_a().clamp(-MAX_SHOWN_A, MAX_SHOWN_A),
            app.target_hz(),
            f64::from(u8::from(app.run_cmd())),
            f64::from(app.oc_count()),
            f64::from(u8::from(measure.gate_on)),
            state,
            fault,
            iu_a,
            iv_a,
            iw_a,
            vu_v,
            vv_v,
            vw_v,
            duty_u,
            duty_v,
            duty_w,
            f64::from(measure.phase_rad),
        ])
    }
}

/// 相電流を、CSV の行と同じ範囲に収める
fn shown_current(current_a: f32) -> f64 {
    f64::from(current_a).clamp(-MAX_SHOWN_A, MAX_SHOWN_A)
}

/// 記録の行の番号を、時刻 \[s\] として書く
struct Time(u32);

impl Display for Time {
    fn fmt(&self, f: &mut Formatter<'_>) -> fmt::Result {
        write!(f, "{}.{:02}", self.0 / RECORD_HZ, self.0 % RECORD_HZ)
    }
}

/// 設定値を、有効数字 6 桁で、終わりの 0 を除いて書く（0.1 以上 1000000 未満なら、C 言語の `%g` と同じ）
struct Short(f64);

impl Display for Short {
    fn fmt(&self, f: &mut Formatter<'_>) -> fmt::Result {
        let limits = [1.0, 10.0, 100.0, 1000.0, 10_000.0, 100_000.0];
        // 整数部の桁の分だけ、小数の桁を減らす
        let decimals = limits.iter().filter(|&&limit| self.0 < limit).count();
        let mut text = Text::default();
        write!(text, "{:.decimals$}", self.0)?;
        let text = text.as_str();
        f.write_str(if decimals > 0 {
            text.trim_end_matches('0').trim_end_matches('.')
        } else {
            text
        })
    }
}

/// 数 1 つ分の文字列
#[derive(Default)]
struct Text {
    /// 文字
    bytes: [u8; 24],
    /// 長さ
    len: usize,
}

impl Text {
    /// 書いた文字列
    fn as_str(&self) -> &str {
        self.bytes
            .get(..self.len)
            .and_then(|b| core::str::from_utf8(b).ok())
            .unwrap_or_default()
    }
}

impl Write for Text {
    fn write_str(&mut self, s: &str) -> fmt::Result {
        let end = self.len + s.len();
        self.bytes
            .get_mut(self.len..end)
            .ok_or(fmt::Error)?
            .copy_from_slice(s.as_bytes());
        self.len = end;
        Ok(())
    }
}

/// 選んだ変数
#[derive(Debug, Default, Clone, PartialEq, Eq)]
pub struct Watch {
    /// 選んだ変数の、一覧の中の位置（選んだ順）
    index: [usize; WATCH_MAX],
    /// 選んだ数
    count: usize,
}

/// 変数を選べない理由
enum SelectError<'a> {
    /// 知らない名前
    Unknown(&'a str),
    /// 同じ名前が 2 回ある
    Duplicate(&'a str),
    /// 多すぎる
    TooMany,
}

impl Watch {
    /// 何も選んでいない状態
    pub const fn new() -> Self {
        Self {
            index: [0; WATCH_MAX],
            count: 0,
        }
    }

    /// 名前の一覧（コンマ区切り）から作る
    fn parse(names: &str) -> Result<Self, SelectError<'_>> {
        let mut watch = Self::new();
        for name in names.split(',') {
            let i = VARS
                .iter()
                .position(|(n, ..)| *n == name)
                .ok_or(SelectError::Unknown(name))?;
            if watch.index.iter().take(watch.count).any(|&used| used == i) {
                return Err(SelectError::Duplicate(name));
            }
            *watch
                .index
                .get_mut(watch.count)
                .ok_or(SelectError::TooMany)? = i;
            watch.count += 1;
        }
        Ok(watch)
    }

    /// 選んだ変数の値を 1 行で書く（選んでいなければ何も書かない）
    ///
    /// # Errors
    /// 書けないとき。
    ///
    /// Trace: SPEC-FW-014
    pub fn write_row(&self, tick: u32, values: &Values, out: &mut impl Write) -> fmt::Result {
        if self.count == 0 {
            return Ok(());
        }
        write!(out, "@{}", Time(tick))?;
        for v in self.index.iter().take(self.count) {
            let value = values.0.get(*v).copied().unwrap_or_default();
            // 0 に丸まる負の値に、符号を付けない
            let value = if value.abs() < 0.000_05 { 0.0 } else { value };
            write!(out, ",{value:.4}")?;
        }
        writeln!(out)
    }
}

/// 一覧の返事の種類。長いので、呼び出し側が [`List::write_line`] で 1 行ずつ送る
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum List {
    /// 設定値
    Params,
    /// 変数
    Vars,
}

impl List {
    /// 一覧の `index` 行目を書く。`false` は、もう行がないことを表す
    ///
    /// # Errors
    /// 書けないとき。
    ///
    /// Trace: SPEC-FW-012, SPEC-FW-014
    pub fn write_line<P: InverterPort>(
        self,
        index: usize,
        task: &ControlTask<P>,
        out: &mut impl Write,
    ) -> Result<bool, fmt::Error> {
        match self {
            Self::Params => write_param(index, task, out),
            Self::Vars => write_var(index, out),
        }
    }
}

/// 設定値の一覧の 1 行を書く
fn write_param<P: InverterPort>(
    index: usize,
    task: &ControlTask<P>,
    out: &mut impl Write,
) -> Result<bool, fmt::Error> {
    let Some(p) = PARAMS.get(index) else {
        if index == PARAMS.len() {
            writeln!(out, "# end params")?;
        }
        return Ok(index == PARAMS.len());
    };
    if let Some((now, range)) = task.with(|app| (p.place.get(app), p.place.range(app))) {
        writeln!(
            out,
            "# param {} {} {} {} {} {}",
            p.name,
            Short(now),
            Short(range.min),
            Short(range.max),
            p.unit,
            if range.stop_only { "stop" } else { "any" }
        )?;
    }
    Ok(true)
}

/// 変数の一覧の 1 行を書く
fn write_var(index: usize, out: &mut impl Write) -> Result<bool, fmt::Error> {
    const MAX_LINE: usize = VARS.len();
    const END_LINE: usize = VARS.len() + 1;
    match (VARS.get(index), index) {
        (Some((name, unit, kind)), _) => writeln!(out, "# var {name} {unit} {kind}")?,
        (None, MAX_LINE) => writeln!(out, "# max {WATCH_MAX}")?,
        (None, END_LINE) => writeln!(out, "# end vars")?,
        _ => return Ok(false),
    }
    Ok(true)
}

/// この部品が扱う指令か
pub fn is_command(line: &str) -> bool {
    let word = line.split_whitespace().next().unwrap_or_default();
    WORDS.contains(&word)
}

/// 単精度に丸める（C 言語版と同じ判定にするため）
#[allow(clippy::cast_possible_truncation)]
fn to_single(value: f64) -> f64 {
    f64::from(value as f32)
}

/// 設定値を 1 つ変え、返事を書く。検査と反映は、同じ割り込み禁止区間で行う
///
/// Trace: SPEC-FW-012, SPEC-FW-013
fn set_param<P: InverterPort>(
    name: &str,
    text: &str,
    task: &ControlTask<P>,
    tick: u32,
    out: &mut impl Write,
) -> fmt::Result {
    let Some(p) = PARAMS.iter().find(|p| p.name == name) else {
        return writeln!(out, "# error set {name} この名前の設定値はありません");
    };
    let Ok(value) = text.parse::<f64>() else {
        return writeln!(out, "# error set {name} 数ではありません: {text}");
    };
    let Some((result, now, range, state)) = task.with(|app| {
        let result = p.place.set(app, to_single(value));
        (result, p.place.get(app), p.place.range(app), app.state())
    }) else {
        return Ok(()); // 起動の途中。指令を受け付けるのは組み立ての後なので、ここには来ない
    };
    match result {
        Ok(()) => writeln!(out, "# ok set {name} {} {}", Short(now), Time(tick)),
        Err(ParamError::NotStopped) => writeln!(
            out,
            "# error set {name} STOP のときだけ変えられます（今は {}）",
            state.as_str()
        ),
        Err(ParamError::NotInteger) => {
            writeln!(out, "# error set {name} 整数で指定してください: {text}")
        }
        Err(ParamError::OutOfRange) => writeln!(
            out,
            "# error set {name} 範囲は {}〜{} {} です: {text}",
            Short(range.min),
            Short(range.max),
            p.unit
        ),
    }
}

/// 変数を選び、返事を書く（断ったときは、前の選択のまま）
///
/// Trace: SPEC-FW-014
fn select(names: &str, watch: &mut Watch, out: &mut impl Write) -> fmt::Result {
    let parsed = if names == "off" {
        Ok(Watch::new())
    } else {
        Watch::parse(names)
    };
    match parsed {
        Ok(next) => {
            *watch = next;
            writeln!(out, "# ok watch {names}")
        }
        Err(SelectError::Unknown(name)) => {
            writeln!(out, "# error watch この名前の変数はありません: {name}")
        }
        Err(SelectError::Duplicate(name)) => {
            writeln!(out, "# error watch 同じ変数が 2 回あります: {name}")
        }
        Err(SelectError::TooMany) => {
            writeln!(out, "# error watch 一度に選べるのは {WATCH_MAX} 個までです")
        }
    }
}

/// 指令を 1 つ実行し、返事を書く。一覧を頼まれたときは、書かずに種類を返す
///
/// `tick` は次に記録する行の番号で、変えた値を使い始める時刻として返事に入れる。
///
/// # Errors
/// 返事を書けないとき。受け付けない指令は、エラーではなく返事で知らせる。
///
/// Trace: SPEC-FW-012, SPEC-FW-013, SPEC-FW-014
pub fn execute<P: InverterPort>(
    line: &str,
    task: &ControlTask<P>,
    tick: u32,
    watch: &mut Watch,
    out: &mut impl Write,
) -> Result<Option<List>, fmt::Error> {
    let mut rest = line.split_whitespace();
    // 1 つ多く読み、余分な語があるかを調べる。足りない分は空の文字列
    let words: [&str; 4] = array::from_fn(|_| rest.next().unwrap_or_default());
    match words {
        ["params", "", ..] => return Ok(Some(List::Params)),
        ["vars", "", ..] => return Ok(Some(List::Vars)),
        [word @ ("params" | "vars"), ..] => {
            writeln!(out, "# error {word} この指令に値はいりません")?;
        }
        ["period", "10", "", ..] => writeln!(out, "# ok period 10")?,
        ["period", ms, ..] => {
            writeln!(out, "# error period 選べる間隔は 10 [ms] だけです: {ms}")?;
        }
        ["watch", names, "", ..] if !names.is_empty() => select(names, watch, out)?,
        ["watch", ..] => writeln!(
            out,
            "# error watch 変数の名前をコンマで区切って（空白なしで）指定してください"
        )?,
        [_, name, value, ""] if !value.is_empty() => set_param(name, value, task, tick, out)?,
        _ => writeln!(out, "# error set 名前と値を 1 つずつ指定してください")?,
    }
    Ok(None)
}
