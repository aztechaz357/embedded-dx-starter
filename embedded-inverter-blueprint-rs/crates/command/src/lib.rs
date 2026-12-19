//! # inv_command — 運転・停止などの指令を、1 行のテキストから読む
//!
//! PC の `sim_inv`（標準入力・指令ファイル）と、評価ボードのファームウェア（UART）で共有する。
//! 形式は C 言語版の `app_main/sim_command.c` と同じで、1 行に 1 つの指令を書く。
//!
//! | 指令        | 意味                                                    |
//! |-------------|---------------------------------------------------------|
//! | `run <Hz>`  | 目標周波数を指定して運転（FAULT 中は無視）              |
//! | `stop`      | 減速して停止                                            |
//! | `reset`     | FAULT をリセットして STOP へ（FAULT 以外は何もしない）  |
//! | `load <Ω>`  | シミュレーションの負荷抵抗を変える（`sim_inv` の V/f 制御だけ） |
//! | `torque <N·m>` | 仮想 PMSM の負荷トルクを変える（`sim_inv` のベクトル制御だけ） |
//! | `quit`      | シミュレーションを終える（`sim_inv` だけ）              |
//!
//! 前後の空白と行末の CR は無視する。空の行は指令なしとして読み飛ばす。
#![cfg_attr(not(test), no_std)]

use core::fmt;

/// `run` で指定できる最大の周波数 \[Hz\]
pub const MAX_FREQ_HZ: f64 = 400.0;
/// `load` で指定できる最小の抵抗 \[Ω\]
pub const MIN_LOAD_OHM: f64 = 0.1;
/// `load` で指定できる最大の抵抗 \[Ω\]
pub const MAX_LOAD_OHM: f64 = 1000.0;
/// `torque` で指定できる最大の負荷トルク \[N·m\]
pub const MAX_TORQUE_NM: f64 = 10.0;
/// 1 行の最大の長さ \[byte\]（これ以上の長さの行は形式違い。C 言語版の `SIM_CMD_LINE` と同じ）
pub const MAX_LINE: usize = 128;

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
    /// 負荷トルクの変更（トルク \[N·m\]）
    Torque(f64),
}

/// 指令として読めない理由（`Display` で説明文になる）
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum CommandError<'a> {
    /// 行が長すぎる
    TooLong,
    /// UTF-8 の文字列でない
    NotText,
    /// `run` の値が 1 つの数でない（書かれていた値）
    RunValue(Option<&'a str>),
    /// `load` の値が 1 つの数でない（書かれていた値）
    LoadValue(Option<&'a str>),
    /// `run` の周波数が範囲の外
    RunRange(&'a str),
    /// `load` の抵抗が範囲の外
    LoadRange(&'a str),
    /// `torque` の値が 1 つの数でない（書かれていた値）
    TorqueValue(Option<&'a str>),
    /// `torque` のトルクが範囲の外
    TorqueRange(&'a str),
    /// 値のいらない指令に値がある（指令の名前）
    UnexpectedValue(&'a str),
    /// 知らない指令
    Unknown(&'a str),
}

impl fmt::Display for CommandError<'_> {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        let value = |f: &mut fmt::Formatter<'_>, message: &str, arg: Option<&str>| match arg {
            Some(arg) => write!(f, "{message}: {arg}"),
            None => f.write_str(message),
        };
        match *self {
            Self::TooLong => f.write_str("指令が長すぎます"),
            Self::NotText => f.write_str("文字として読めません"),
            Self::RunValue(arg) => value(f, "run には周波数 [Hz] を 1 つ指定してください", arg),
            Self::LoadValue(arg) => value(f, "load には抵抗 [Ω] を 1 つ指定してください", arg),
            Self::RunRange(arg) => {
                write!(f, "run の周波数は 0 より大きく 400 Hz 以下です: {arg}")
            }
            Self::LoadRange(arg) => write!(f, "load の抵抗は 0.1〜1000 Ω です: {arg}"),
            Self::TorqueValue(arg) => {
                value(f, "torque にはトルク [N·m] を 1 つ指定してください", arg)
            }
            Self::TorqueRange(arg) => write!(f, "torque のトルクは 0〜10 N·m です: {arg}"),
            Self::UnexpectedValue(name) => write!(f, "この指令に値はいりません: {name}"),
            Self::Unknown(name) => write!(f, "不明な指令: {name}"),
        }
    }
}

/// 1 行を指令として読む（空の行は `None`）
///
/// `run` の周波数は 0 より大きく [`MAX_FREQ_HZ`] 以下、`load` の抵抗は [`MIN_LOAD_OHM`] 以上
/// [`MAX_LOAD_OHM`] 以下、`torque` のトルクは 0 以上 [`MAX_TORQUE_NM`] 以下の有限の数とする。
///
/// # Errors
/// 形式が違うとき、理由を返す。
///
/// Trace: SPEC-SIM-007, SPEC-SIM-008, SPEC-FW-002, SPEC-VEC-023
pub fn parse_command(line: &str) -> Result<Option<Command>, CommandError<'_>> {
    if line.len() >= MAX_LINE {
        return Err(CommandError::TooLong);
    }
    let mut words = line.split_whitespace();
    let Some(name) = words.next() else {
        return Ok(None);
    };
    let arg = words.next();
    let extra = words.next().is_some();
    // 値が 1 つだけで、有限の数のときだけ取り出す
    let number = arg.filter(|_| !extra).and_then(|text| {
        let v = text.parse::<f64>().ok().filter(|v| v.is_finite())?;
        Some((text, v))
    });
    let command = match name {
        "run" => match number {
            Some((_, hz)) if hz > 0.0 && hz <= MAX_FREQ_HZ => Command::Run(hz),
            Some((text, _)) => return Err(CommandError::RunRange(text)),
            None => return Err(CommandError::RunValue(arg)),
        },
        "load" => match number {
            Some((_, ohm)) if (MIN_LOAD_OHM..=MAX_LOAD_OHM).contains(&ohm) => Command::Load(ohm),
            Some((text, _)) => return Err(CommandError::LoadRange(text)),
            None => return Err(CommandError::LoadValue(arg)),
        },
        "torque" => match number {
            Some((_, nm)) if (0.0..=MAX_TORQUE_NM).contains(&nm) => Command::Torque(nm),
            Some((text, _)) => return Err(CommandError::TorqueRange(text)),
            None => return Err(CommandError::TorqueValue(arg)),
        },
        "stop" | "reset" | "quit" if arg.is_some() => {
            return Err(CommandError::UnexpectedValue(name));
        }
        "stop" => Command::Stop,
        "reset" => Command::Reset,
        "quit" => Command::Quit,
        _ => return Err(CommandError::Unknown(name)),
    };
    Ok(Some(command))
}

/// 1 byte ずつ届く文字を、1 行にまとめる（UART の受信に使う）
#[derive(Debug)]
pub struct LineBuffer {
    /// 読みかけの行
    bytes: [u8; MAX_LINE],
    /// 読みかけの行の長さ \[byte\]（[`MAX_LINE`] 以上なら、長すぎる行を読み捨てている）
    len: usize,
}

impl LineBuffer {
    /// 空の状態で作る
    pub const fn new() -> Self {
        Self {
            bytes: [0; MAX_LINE],
            len: 0,
        }
    }

    /// 1 byte を加え、CR または LF で行が終わればその行を返す（改行は含まない）
    ///
    /// 長すぎる行は最後まで読み捨ててから、`TooLong` を 1 回だけ返す。
    ///
    /// Trace: SPEC-FW-002
    pub fn push(&mut self, byte: u8) -> Option<Result<&str, CommandError<'static>>> {
        if byte == b'\r' || byte == b'\n' {
            let line = self.bytes.get(..self.len);
            self.len = 0;
            return Some(match line {
                Some(line) => core::str::from_utf8(line).map_err(|_| CommandError::NotText),
                None => Err(CommandError::TooLong),
            });
        }
        if let Some(slot) = self.bytes.get_mut(self.len) {
            *slot = byte;
        }
        self.len = (self.len + 1).min(MAX_LINE + 1);
        None
    }
}

impl Default for LineBuffer {
    fn default() -> Self {
        Self::new()
    }
}

#[cfg(test)]
mod tests {
    //! 指令の解析（UT-SCMD-01〜03・09、C 言語版 `tests/component/test_sim_command.cpp` と同じケース）と、
    //! 行の組み立て（UT-SCMD-08）のコンポーネントテスト

    use super::*;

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
        assert!(parse_command("jump 3")
            .unwrap_err()
            .to_string()
            .contains("jump"));
        assert!(parse_command("run fast")
            .unwrap_err()
            .to_string()
            .contains("fast"));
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

    /// UT-SCMD-08 届いた文字を 1 行ずつにまとめる
    ///
    /// - **目的**: UART で分かれて届く文字から行を正しく取り出し、長すぎる行や文字化けで止まらないことを確認する。
    /// - **技法**: 同値分割（LF・CR LF・空の行・文字化け）と境界値（行の長さ 128 / 129 byte）
    /// - **手順**:
    ///   1. "run 50\n"、"stop\r\n"、0xFF の行、128 byte の行、129 byte の行、300 byte の行、"reset\n" を続けて入れる
    /// - **期待値**:
    ///   - 行は "run 50"、"stop"、""（CR と LF の間）、`NotText`、128 byte の行、`TooLong` が 2 回、"reset" の順になる
    /// - **Verifies**: SPEC-FW-002
    #[test]
    fn line_buffer_splits_lines() {
        let mut input = b"run 50\nstop\r\n\xFF\n".to_vec();
        for n in [128, 129, 300] {
            input.extend(std::iter::repeat_n(b'x', n));
            input.push(b'\n');
        }
        input.extend(b"reset\n");
        let mut buffer = LineBuffer::default();
        let lines: Vec<Result<String, CommandError>> = input
            .iter()
            .filter_map(|&b| buffer.push(b).map(|r| r.map(str::to_owned)))
            .collect();
        assert_eq!(
            lines,
            [
                Ok("run 50".to_owned()),
                Ok("stop".to_owned()),
                Ok(String::new()),
                Err(CommandError::NotText),
                Ok("x".repeat(128)),
                Err(CommandError::TooLong),
                Err(CommandError::TooLong),
                Ok("reset".to_owned()),
            ]
        );
    }

    /// UT-SCMD-09 torque で負荷トルクを指定し、範囲の外と値なしは拒否する
    ///
    /// - **目的**: ベクトル制御の仮想 PMSM に負荷をかける指令を読めることと、範囲の境界を確認する。
    /// - **技法**: 境界値分析（0 N·m・10 N·m・その外）と同値分割（値なし・数でない値・値が 2 つ）
    /// - **手順**:
    ///   1. "torque 1.5"、"torque 0"、"torque 10" を解析する
    ///   2. "torque -0.1"、"torque 10.1"、"torque"、"torque abc"、"torque 1 2" を解析する
    /// - **期待値**:
    ///   - 手順 1: `Torque(1.5)`・`Torque(0.0)`・`Torque(10.0)`
    ///   - 手順 2: エラー。範囲の外は理由に "0〜10 N·m"、ほかは "torque には" を含む
    /// - **Verifies**: SPEC-VEC-023
    #[test]
    fn parses_torque_within_range() {
        assert_eq!(cmd("torque 1.5"), Command::Torque(1.5));
        assert_eq!(cmd("torque 0"), Command::Torque(0.0));
        assert_eq!(cmd("torque 10"), Command::Torque(10.0));
        for bad in ["torque -0.1", "torque 10.1"] {
            let why = parse_command(bad).unwrap_err().to_string();
            assert!(why.contains("0〜10 N·m"), "{bad}: {why}");
        }
        for bad in ["torque", "torque abc", "torque 1 2"] {
            let why = parse_command(bad).unwrap_err().to_string();
            assert!(why.contains("torque には"), "{bad}: {why}");
        }
    }
}
