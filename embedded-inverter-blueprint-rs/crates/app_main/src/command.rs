//! `sim_inv` への指令（運転・停止・異常リセット・負荷抵抗・終了）の解析と反映
//! （C 言語版 `app_main/sim_command.c` と同じ形式）
//!
//! 指令は 1 行 1 指令のテキスト:
//!
//! | 指令        | 意味                                                    |
//! |-------------|---------------------------------------------------------|
//! | `run <Hz>`  | 目標周波数を指定して運転（FAULT 中は無視）              |
//! | `stop`      | 減速して停止                                            |
//! | `reset`     | FAULT をリセットして STOP へ（FAULT 以外は何もしない）  |
//! | `load <Ω>`  | シミュレーションの負荷抵抗を変える                      |
//! | `quit`      | シミュレーションを終える                                |
//!
//! 前後の空白と行末の CR は無視する。空の行は指令なしとして読み飛ばす。
//!
//! 時刻付きの指令ファイル（`--commands`）は、1 行に `<時刻 s> <指令>` を書く（例: `0.10 run 50`）。
//! `#` で始まる行と空の行は読み飛ばす。時刻は前の行と同じか後でなければならない。
//! 指令は、時刻 ÷ 制御周期を四捨五入した番号の周期の始めに反映する。

use inv_app::InverterApp;
use inv_driver_sim::SimMotor;

/// `run` で指定できる最大の周波数 \[Hz\]
pub const MAX_FREQ_HZ: f64 = 400.0;
/// `load` で指定できる最小の抵抗 \[Ω\]
pub const MIN_LOAD_OHM: f64 = 0.1;
/// `load` で指定できる最大の抵抗 \[Ω\]
pub const MAX_LOAD_OHM: f64 = 1000.0;
/// 1 行の最大の長さ \[byte\]（これ以上の長さの行は形式違い。C 言語版の `SIM_CMD_LINE` と同じ）
const MAX_LINE: usize = 128;
/// 指令ファイルの 1 行の最大の長さ \[byte\]（改行を含まない。C 言語版の読み込みバッファに合わせる）
const MAX_SCRIPT_LINE: usize = 158;

/// 指令 1 つ
#[derive(Debug, Clone, Copy, PartialEq)]
pub enum Command {
    /// 運転（目標周波数 \[Hz\]）
    Run(f64),
    /// 停止
    Stop,
    /// 異常リセット
    Reset,
    /// 負荷抵抗の変更（抵抗 \[Ω\]）
    Load(f64),
    /// 終了
    Quit,
}

/// 語を有限の数にする
fn parse_number(text: &str) -> Option<f64> {
    text.parse::<f64>().ok().filter(|v| v.is_finite())
}

/// 1 行を指令として読む
///
/// `run` の周波数は 0 より大きく [`MAX_FREQ_HZ`] 以下、`load` の抵抗は [`MIN_LOAD_OHM`] 以上
/// [`MAX_LOAD_OHM`] 以下の有限の数とする。
///
/// # Errors
/// 形式が違うとき、理由を返す。
///
/// Trace: SPEC-SIM-007, SPEC-SIM-008
pub fn parse_command(line: &str) -> Result<Option<Command>, String> {
    if line.len() >= MAX_LINE {
        return Err("指令が長すぎます".to_owned());
    }
    let tok: Vec<&str> = line.split_whitespace().collect();
    let Some(&name) = tok.first() else {
        return Ok(None);
    };
    match name {
        "run" | "load" => {
            let is_run = name == "run";
            let v = match (tok.len(), tok.get(1).and_then(|t| parse_number(t))) {
                (2, Some(v)) => v,
                _ => {
                    let msg = if is_run {
                        "run には周波数 [Hz] を 1 つ指定してください"
                    } else {
                        "load には抵抗 [Ω] を 1 つ指定してください"
                    };
                    return Err(match tok.get(1) {
                        Some(arg) => format!("{msg}: {arg}"),
                        None => msg.to_owned(),
                    });
                }
            };
            if is_run {
                if !(v > 0.0 && v <= MAX_FREQ_HZ) {
                    return Err(format!(
                        "run の周波数は 0 より大きく 400 Hz 以下です: {}",
                        tok[1]
                    ));
                }
                Ok(Some(Command::Run(v)))
            } else {
                if !(MIN_LOAD_OHM..=MAX_LOAD_OHM).contains(&v) {
                    return Err(format!("load の抵抗は 0.1〜1000 Ω です: {}", tok[1]));
                }
                Ok(Some(Command::Load(v)))
            }
        }
        "stop" | "reset" | "quit" => {
            if tok.len() != 1 {
                return Err(format!("この指令に値はいりません: {name}"));
            }
            Ok(Some(match name {
                "stop" => Command::Stop,
                "reset" => Command::Reset,
                _ => Command::Quit,
            }))
        }
        _ => Err(format!("不明な指令: {name}")),
    }
}

/// 指令を制御ソフトとシミュレーションに反映する（`Quit` は何もしない。呼び出し側で終える）
///
/// Trace: SPEC-SIM-007
pub fn apply(cmd: Command, app: &mut InverterApp<SimMotor>) {
    match cmd {
        Command::Run(hz) => app.start(hz),
        Command::Stop => app.stop(),
        Command::Reset => app.reset_fault(),
        Command::Load(ohm) => app.hal_mut().set_resistance(ohm),
        Command::Quit => {}
    }
}

/// 時刻付きの指令の列（周期の番号の順）
#[derive(Debug, Default, Clone, PartialEq)]
pub struct Script {
    /// (反映する制御周期の番号, 指令)
    items: Vec<(u64, Command)>,
    /// 次に反映する指令の位置
    next: usize,
}

impl Script {
    /// 指令の列を作る（周期の番号の順に並べておくこと）
    #[must_use]
    pub fn new(items: Vec<(u64, Command)>) -> Self {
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
    pub fn next(&mut self, step: u64) -> Option<Command> {
        let &(at, cmd) = self.items.get(self.next)?;
        if at > step {
            return None;
        }
        self.next += 1;
        Some(cmd)
    }
}

/// 時刻付きの 1 行を読む（`<時刻 s> <指令>`）。`#` で始まる行と空の行は `None`
fn parse_timed(line: &str, dt_s: f64) -> Result<Option<(u64, Command)>, String> {
    let s = line.trim_start();
    if s.is_empty() || s.starts_with('#') {
        return Ok(None);
    }
    let (time, rest) = s.split_at(s.find(char::is_whitespace).unwrap_or(s.len()));
    let t = parse_number(time)
        .filter(|t| *t >= 0.0)
        .ok_or_else(|| "行の始めに 0 以上の時刻 [s] を書いてください".to_owned())?;
    let cmd = parse_command(rest)?.ok_or_else(|| "時刻の後に指令がありません".to_owned())?;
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
    let mut items: Vec<(u64, Command)> = Vec::new();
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
    //! `sim_inv` への指令の単体テスト（UT-SCMD-01〜07、C 言語版 `tests/test_sim_command.cpp` と同じケース）

    use super::*;
    use inv_app::{ControlConfig, InverterState};

    /// 1 行を解析し、指令を取り出す（エラー・空なら失敗）
    fn cmd(line: &str) -> Command {
        parse_command(line).expect("ok").expect("not empty")
    }

    /// UT-SCMD-01 5 種類の指令を読める
    ///
    /// - **目的**: 運転・停止・異常リセット・負荷抵抗・終了の指令を、表示ツールが送る形式で読めることを確認する。
    /// - **技法**: 同値分割（指令の種類ごとに 1 つ）
    /// - **手順**:
    ///   1. "run 50"、"stop"、"reset"、"load 5"、"quit" を解析する
    ///   2. 前後の空白と CR 付きの "  run 12.5\r\n" を解析する
    /// - **期待値**:
    ///   - すべて読めて、種類と値が合う
    ///   - 手順 2 は `Run(12.5)`
    /// - **Verifies**: SPEC-SIM-007, SPEC-SIM-008
    #[test]
    fn parses_all_commands() {
        assert_eq!(cmd("run 50"), Command::Run(50.0));
        assert_eq!(cmd("stop"), Command::Stop);
        assert_eq!(cmd("reset"), Command::Reset);
        assert_eq!(cmd("load 5"), Command::Load(5.0));
        assert_eq!(cmd("quit"), Command::Quit);
        assert_eq!(cmd("  run 12.5\r\n"), Command::Run(12.5));
    }

    /// UT-SCMD-02 空の行は指令なしとして読み飛ばす
    ///
    /// - **目的**: 改行だけの行で警告を出さないことを確認する。
    /// - **技法**: 同値分割（空の行）
    /// - **手順**:
    ///   1. ""、"\n"、"  \t\r\n" を解析する
    /// - **期待値**:
    ///   - すべて `Ok(None)`
    /// - **Verifies**: SPEC-SIM-007
    #[test]
    fn empty_lines_are_skipped() {
        for line in ["", "\n", "  \t\r\n"] {
            assert_eq!(parse_command(line), Ok(None), "{line:?}");
        }
    }

    /// UT-SCMD-03 形式の違う指令は理由を付けて拒否する
    ///
    /// - **目的**: 誤った指令で制御ソフトの状態を変えず、理由を標準エラーに出せることを確認する。
    /// - **技法**: 同値分割（不明な指令・値の不足・余分な値・数でない値）と境界値（周波数 0 / 400 / 400.1 Hz、
    ///   抵抗 0.09 / 0.1 / 1000 / 1000.5 Ω、行の長さ 127 / 128 byte）
    /// - **手順**:
    ///   1. 形式の違う行と範囲の外の値を解析する
    ///   2. 範囲の端の値を解析する
    /// - **期待値**:
    ///   - 手順 1: すべてエラー。不明な指令の理由に指令名を含む
    ///   - 手順 2: run 400、load 0.1、load 1000、127 byte の行（空白で埋めた "stop"）は読める
    /// - **Verifies**: SPEC-SIM-007
    #[test]
    fn rejects_malformed_commands() {
        assert!(parse_command("jump 3").unwrap_err().contains("jump"));
        for bad in [
            "run",
            "run fast",
            "run 50 60",
            "run 1e999",
            "run 0",
            "run -5",
            "run 400.1",
            "load",
            "load 0.09",
            "load 1000.5",
            "stop now",
            "RUN 50",
        ] {
            assert!(parse_command(bad).is_err(), "{bad}");
        }
        assert_eq!(cmd("run 400"), Command::Run(400.0));
        assert_eq!(cmd("load 0.1"), Command::Load(0.1));
        assert_eq!(cmd("load 1000"), Command::Load(1000.0));
        assert_eq!(cmd(&format!("stop{}", " ".repeat(123))), Command::Stop);
        assert!(parse_command(&format!("stop{}", " ".repeat(124))).is_err());
    }

    /// UT-SCMD-04 指令を制御ソフトとシミュレーションに反映する
    ///
    /// - **目的**: 指令が App 層の運転・停止・異常リセットと、模擬モータの負荷抵抗に届くことを確認する。
    /// - **技法**: 状態遷移（Stop → Run → Fault → Stop）
    /// - **前提**: 本物の App 層に模擬モータ（20 Ω、0.5 H）を DI でつなぐ（`sim_inv` と同じ構成）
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
        let mut app = InverterApp::new(SimMotor::new(20.0, 0.5), cfg);
        let step = |app: &mut InverterApp<SimMotor>| {
            app.hal_mut().step(0.01);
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
        assert_eq!(s.next(10), Some(Command::Run(50.0)));
        assert_eq!(s.next(11), None);
        assert_eq!(s.next(150), Some(Command::Load(5.0)));
        assert_eq!(s.next(150), Some(Command::Stop));
        assert_eq!(s.next(150), None);
        assert_eq!(s.next(200), Some(Command::Quit));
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
}
