//! `sim_inv` の起動オプション（実時間モード・実行時間）の解析（C 言語版 `app_main/sim_options.c` と同じ仕様）
//!
//! - オプションなし: 標準シナリオ（0〜2.5 s）を一気に計算して CSV を出す（今までどおり）
//! - `--realtime`: 制御周期ごとに実時間に合わせて 1 行ずつ出力し、行ごとに flush する
//! - `--duration <秒>`: 実行時間。実時間モードの 0 は止められるまで続ける
//! - `--commands <ファイル>`: 標準シナリオの代わりに、時刻付きの指令ファイル（[`crate::command`]）を使う
//! - `--manual`: 実時間モードで標準シナリオを使わず、標準入力の指令だけで動かす
//! - `--control vf|vector`: 制御方式（既定は vf。vector は仮想 PMSM をベクトル制御で動かす）

/// 制御周期 \[s\]
pub const SIM_DT_S: f64 = 0.01;
/// 既定の実行時間 \[s\]（標準シナリオの長さ）
pub const SIM_DEFAULT_DURATION_S: f64 = 2.5;
/// ベクトル制御で CSV の 1 行（10 ms）あたりに計算する回数
pub const SIM_VEC_SUBSTEPS: usize = 100;
/// ベクトル制御の制御周期 \[s\]（100 µs。C 言語版の `(float)(SIM_DT_S / SIM_VEC_SUBSTEPS)` と同じ値）
pub const SIM_VEC_DT_S: f32 = 1e-4;

/// 制御方式
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub enum Control {
    /// V/f 制御（RL 一次遅れの模擬モータ）
    #[default]
    Vf,
    /// ベクトル制御（仮想 PMSM）
    Vector,
}

/// 使い方
pub const USAGE: &str =
    "usage: sim_inv [--control vf|vector] [--realtime [--manual]] [--commands <ファイル>]
               [--duration <秒>]
  (なし)          標準シナリオ（0〜2.5 s）を一気に計算して CSV を標準出力に出す
  --control vf|vector
                  制御方式（既定 vf）。vector は仮想 PMSM をベクトル制御（100 µs ごと）で動かし、
                  CSV に speed_hz,id_a,iq_a を加える
  --realtime      制御周期（10 ms）ごとに実時間に合わせて 1 行ずつ出力する
  --duration <秒> 実行時間（既定 2.5。実時間モードの 0 は止められるまで続ける）
  --manual        実時間モードで標準シナリオを使わない（標準入力の指令だけで動かす）
  --commands <ファイル>
                  標準シナリオの代わりに、時刻付きの指令（例: 0.10 run 50）を使う
  -h, --help      この使い方を表示する
実時間モードでは、標準入力から 1 行 1 指令を受け付ける:
  run <Hz> / stop / reset / load <Ω> / torque <N·m> / quit（次の制御周期の始めに反映する）
  load は vf、torque は vector のときだけ効く
";

/// 起動オプション
#[derive(Debug, Clone, PartialEq)]
pub struct SimOptions {
    /// true: 実時間モード（`--realtime`）
    pub realtime: bool,
    /// 実行時間 \[s\]。実時間モードの 0 は終わりなし
    pub duration_s: f64,
    /// 時刻付きの指令ファイル（`--commands`）。`None` は標準シナリオ
    pub commands_path: Option<String>,
    /// true: 標準シナリオを使わない（`--manual`、実時間モードのみ）
    pub manual: bool,
    /// 制御方式（`--control`。既定は [`Control::Vf`]）
    pub control: Control,
}

impl Default for SimOptions {
    fn default() -> Self {
        Self {
            realtime: false,
            duration_s: SIM_DEFAULT_DURATION_S,
            commands_path: None,
            manual: false,
            control: Control::Vf,
        }
    }
}

/// 解析の結果
#[derive(Debug, PartialEq)]
pub enum Parsed {
    /// 解析できた（実行する）
    Run(SimOptions),
    /// `--help` が指定された（使い方を出して終了する）
    Help,
}

impl SimOptions {
    /// 最後に出力する制御周期の番号。`None` は終わりなし（実時間モードで実行時間 0）
    ///
    /// 時刻 0 s の周期を 0 番とし、実行時間 ÷ 制御周期を四捨五入した番号まで出力する（既定の 2.5 s なら 250 番 = 251 行）。
    ///
    /// Trace: SPEC-SIM-006
    #[must_use]
    pub fn last_step(&self) -> Option<u64> {
        if self.realtime && self.duration_s <= 0.0 {
            return None;
        }
        // duration_s は parse で 0 以上の有限の数に限っている
        #[allow(clippy::cast_possible_truncation, clippy::cast_sign_loss)]
        Some((self.duration_s / SIM_DT_S).round() as u64)
    }
}

/// 実行時間の文字列を数値にする（0 以上の有限の数だけ受け付ける）
fn parse_duration(text: &str) -> Option<f64> {
    text.parse::<f64>()
        .ok()
        .filter(|v| v.is_finite() && *v >= 0.0)
}

/// 起動オプションを解析する（`args` はプログラム名を除いた引数）
///
/// `--duration` は `--duration 1.5` と `--duration=1.5` のどちらでも書ける。
/// `--duration` は `--realtime` か `--commands` と一緒にだけ使える（オプションなしの出力を変えないため）。
/// `--commands` も `--commands <ファイル>` と `--commands=<ファイル>` のどちらでも書ける。
/// `--manual` は `--realtime` と一緒にだけ使え、`--commands` とは一緒に使えない。
/// `--control` も `--control vector` と `--control=vector` のどちらでも書ける。
///
/// # Errors
/// 不正なオプションのとき、理由を返す。
///
/// Trace: SPEC-SIM-005, SPEC-SIM-006, SPEC-SIM-007, SPEC-SIM-008, SPEC-VEC-015
pub fn parse<I, S>(args: I) -> Result<Parsed, String>
where
    I: IntoIterator<Item = S>,
    S: AsRef<str>,
{
    let mut opt = SimOptions::default();
    let mut has_duration = false;
    let mut it = args.into_iter();
    while let Some(arg) = it.next() {
        let a = arg.as_ref();
        let value = match a {
            "--help" | "-h" => return Ok(Parsed::Help),
            "--realtime" => {
                opt.realtime = true;
                continue;
            }
            "--manual" => {
                opt.manual = true;
                continue;
            }
            "--commands" => match it.next() {
                Some(v) if !v.as_ref().is_empty() => {
                    opt.commands_path = Some(v.as_ref().to_owned());
                    continue;
                }
                _ => return Err("--commands にファイルがありません".to_owned()),
            },
            "--control" => match it.next() {
                Some(v) => {
                    opt.control = parse_control(v.as_ref())?;
                    continue;
                }
                None => return Err("--control に制御方式（vf か vector）がありません".to_owned()),
            },
            "--duration" => match it.next() {
                Some(v) => v.as_ref().to_owned(),
                None => return Err("--duration に秒数がありません".to_owned()),
            },
            _ => {
                if let Some(path) = a.strip_prefix("--commands=") {
                    if path.is_empty() {
                        return Err("--commands にファイルがありません".to_owned());
                    }
                    opt.commands_path = Some(path.to_owned());
                    continue;
                }
                if let Some(name) = a.strip_prefix("--control=") {
                    opt.control = parse_control(name)?;
                    continue;
                }
                match a.strip_prefix("--duration=") {
                    Some(v) => v.to_owned(),
                    None => return Err(format!("不明なオプション: {a}")),
                }
            }
        };
        opt.duration_s = parse_duration(&value)
            .ok_or_else(|| format!("--duration は 0 以上の秒数で指定してください: {value}"))?;
        has_duration = true;
    }
    if has_duration && !opt.realtime && opt.commands_path.is_none() {
        return Err("--duration は --realtime か --commands と一緒に指定してください".to_owned());
    }
    if opt.manual && !opt.realtime {
        return Err("--manual は --realtime と一緒に指定してください".to_owned());
    }
    if opt.manual && opt.commands_path.is_some() {
        return Err("--manual と --commands は一緒に指定できません".to_owned());
    }
    Ok(Parsed::Run(opt))
}

/// 制御方式の名前を読む
///
/// # Errors
/// `vf`・`vector` 以外のとき、理由を返す。
fn parse_control(name: &str) -> Result<Control, String> {
    match name {
        "vf" => Ok(Control::Vf),
        "vector" => Ok(Control::Vector),
        _ => Err(format!("--control は vf か vector です: {name}")),
    }
}

#[cfg(test)]
mod tests {
    //! `sim_inv` の起動オプション解析のコンポーネントテスト（UT-OPT-01〜10、C 言語版 `tests/component/test_sim_options.cpp` と同じケース）

    use super::*;

    /// 解析して `SimOptions` を取り出す（`Help` やエラーなら失敗）
    fn run(args: &[&str]) -> SimOptions {
        match parse(args) {
            Ok(Parsed::Run(o)) => o,
            other => panic!("unexpected: {other:?}"),
        }
    }

    /// UT-OPT-01 オプションなしは今までどおりの一括出力（251 行）
    ///
    /// - **目的**: オプションを付けない起動の動作と出力が変わらない（C 版・Rust 版の CSV 一致を保つ）ことを確認する。
    /// - **技法**: 同値分割（オプションなし）
    /// - **手順**:
    ///   1. オプションなしで解析する
    ///   2. `last_step` を呼ぶ
    /// - **期待値**:
    ///   - realtime = false、duration_s = 2.5
    ///   - 最後の周期 = 250（0〜2.5 s の 251 行）
    /// - **Verifies**: SPEC-SIM-005, SPEC-SIM-006
    #[test]
    fn no_option_keeps_batch_mode() {
        let o = run(&[]);
        assert!(!o.realtime);
        assert!((o.duration_s - 2.5).abs() < f64::EPSILON);
        assert_eq!(o.last_step(), Some(250));
    }

    /// UT-OPT-02 `--realtime` だけなら標準シナリオの長さで実時間出力する
    ///
    /// - **目的**: 実時間モードの既定の実行時間が標準シナリオの長さ（2.5 s）であることを確認する。
    /// - **技法**: 同値分割（実時間・実行時間なし）
    /// - **手順**:
    ///   1. `--realtime` で解析する
    /// - **期待値**:
    ///   - realtime = true、最後の周期 = 250
    /// - **Verifies**: SPEC-SIM-005, SPEC-SIM-006
    #[test]
    fn realtime_defaults_to_standard_scenario_length() {
        let o = run(&["--realtime"]);
        assert!(o.realtime);
        assert_eq!(o.last_step(), Some(250));
    }

    /// UT-OPT-03 `--duration` は 2 つの書き方で指定でき、周期数に四捨五入される
    ///
    /// - **目的**: 実行時間を秒で指定でき、制御周期の数に正しく換算されることを確認する。
    /// - **技法**: 同値分割（`--duration 値` と `--duration=値`）
    /// - **手順**:
    ///   1. `--realtime --duration 0.5` で解析する
    ///   2. `--duration=10 --realtime` で解析する（順序を入れ替える）
    /// - **期待値**:
    ///   - 手順 1: 最後の周期 = 50
    ///   - 手順 2: 最後の周期 = 1000
    /// - **Verifies**: SPEC-SIM-006
    #[test]
    fn duration_accepts_both_forms() {
        assert_eq!(
            run(&["--realtime", "--duration", "0.5"]).last_step(),
            Some(50)
        );
        assert_eq!(
            run(&["--duration=10", "--realtime"]).last_step(),
            Some(1000)
        );
    }

    /// UT-OPT-04 実行時間 0 は止められるまで続ける
    ///
    /// - **目的**: 表示ツールから長時間つなぐために、終わりのない実行を指定できることを確認する。
    /// - **技法**: 境界値（実行時間 0）
    /// - **手順**:
    ///   1. `--realtime --duration 0` で解析する
    /// - **期待値**:
    ///   - 最後の周期 = `None`（終わりなし）
    /// - **Verifies**: SPEC-SIM-006
    #[test]
    fn zero_duration_runs_until_stopped() {
        assert_eq!(run(&["--realtime", "--duration", "0"]).last_step(), None);
    }

    /// UT-OPT-05 `--duration` は `--realtime`（または `--commands`）なしでは使えない
    ///
    /// - **目的**: オプションなしの一括出力の長さが変わらない（parity を壊さない）ように、組み合わせを制限していることを確認する。
    /// - **技法**: 同値分割（不正な組み合わせ）
    /// - **手順**:
    ///   1. `--duration 1` で解析する
    /// - **期待値**:
    ///   - エラーになり、理由に `--realtime` を含む
    /// - **Verifies**: SPEC-SIM-005
    #[test]
    fn duration_requires_realtime() {
        let e = parse(["--duration", "1"]).unwrap_err();
        assert!(e.contains("--realtime"));
    }

    /// UT-OPT-06 不正な実行時間・不明なオプションはエラーになる
    ///
    /// - **目的**: 誤った指定で意図しない長さの実行をしないことを確認する。
    /// - **技法**: 同値分割（不正な値）
    /// - **手順**:
    ///   1. `--duration` の値を、なし・"-1"・"abc"・"1s"・"" にして解析する
    ///   2. `--fast`（不明なオプション）で解析する
    /// - **期待値**:
    ///   - すべてエラー
    ///   - 不明なオプションの理由にオプション名を含む
    /// - **Verifies**: SPEC-SIM-006
    #[test]
    fn rejects_invalid_values_and_unknown_options() {
        assert!(parse(["--realtime", "--duration"]).is_err());
        assert!(parse(["--realtime", "--duration", "-1"]).is_err());
        assert!(parse(["--realtime", "--duration", "abc"]).is_err());
        assert!(parse(["--realtime", "--duration", "1s"]).is_err());
        assert!(parse(["--realtime", "--duration="]).is_err());
        assert!(parse(["--fast"]).unwrap_err().contains("--fast"));
    }

    /// UT-OPT-07 `--help` で使い方を出す
    ///
    /// - **目的**: 利用者がオプションを調べられることを確認する。
    /// - **技法**: 同値分割（ヘルプ）
    /// - **手順**:
    ///   1. `--help` と `-h` で解析する
    /// - **期待値**:
    ///   - どちらも `Parsed::Help`
    ///   - 使い方に `--realtime` と `--duration` を含む
    /// - **Verifies**: SPEC-SIM-005
    #[test]
    fn help_prints_usage() {
        assert_eq!(parse(["--help"]), Ok(Parsed::Help));
        assert_eq!(parse(["-h"]), Ok(Parsed::Help));
        assert!(USAGE.contains("--realtime") && USAGE.contains("--duration"));
    }

    /// UT-OPT-08 指令ファイルとシナリオなしを指定できる
    ///
    /// - **目的**: 時刻付きの指令ファイル（`--commands`）と、標準シナリオなし（`--manual`）を選べることを確認する。
    /// - **技法**: 同値分割（2 つの書き方 / 実時間モードとの組み合わせ）
    /// - **手順**:
    ///   1. オプションなしで解析する
    ///   2. `--commands cmds.txt` で解析する
    ///   3. `--realtime --commands=cmds.txt` で解析する
    ///   4. `--realtime --manual` で解析する
    ///   5. `--commands cmds.txt --duration 4`（実時間モードなし）で解析する
    /// - **期待値**:
    ///   - 手順 1: `commands_path` は `None`、`manual` は false
    ///   - 手順 2・3: `commands_path` は "cmds.txt"
    ///   - 手順 4: `manual` は true
    ///   - 手順 5: 最後の周期は 400 番（指令ファイルなら一気に計算する時間も変えられる）
    /// - **Verifies**: SPEC-SIM-007, SPEC-SIM-008
    #[test]
    fn accepts_commands_file_and_manual() {
        let o = run(&[]);
        assert_eq!(o.commands_path, None);
        assert!(!o.manual);
        assert_eq!(
            run(&["--commands", "cmds.txt"]).commands_path.as_deref(),
            Some("cmds.txt")
        );
        let o = run(&["--realtime", "--commands=cmds.txt"]);
        assert_eq!(o.commands_path.as_deref(), Some("cmds.txt"));
        assert!(o.realtime);
        assert!(run(&["--realtime", "--manual"]).manual);
        let o = run(&["--commands", "cmds.txt", "--duration", "4"]);
        assert!(!o.realtime);
        assert_eq!(o.last_step(), Some(400));
    }

    /// UT-OPT-09 指令ファイル・シナリオなしの誤った指定はエラーになる
    ///
    /// - **目的**: 意味のない組み合わせで起動したとき、理由を示して止まることを確認する。
    /// - **技法**: 同値分割（異常系）
    /// - **手順**:
    ///   1. `--commands`（ファイルなし）、`--commands=`（空）で解析する
    ///   2. `--manual`（`--realtime` なし）で解析する
    ///   3. `--realtime --manual --commands cmds.txt` で解析する
    /// - **期待値**:
    ///   - すべてエラー
    ///   - 手順 3 の理由に `--manual` を含む
    /// - **Verifies**: SPEC-SIM-007
    #[test]
    fn rejects_invalid_commands_and_manual() {
        assert!(parse(["--commands"]).is_err());
        assert!(parse(["--commands="]).is_err());
        assert!(parse(["--manual"]).is_err());
        let e = parse(["--realtime", "--manual", "--commands", "cmds.txt"]).unwrap_err();
        assert!(e.contains("--manual"));
    }

    /// UT-OPT-10 `--control` で制御方式を選び、既定は V/f 制御
    ///
    /// - **目的**: オプションを書かなければ今までどおり V/f 制御で動き、2 つの書き方でベクトル制御を選べることを確認する。
    /// - **技法**: 同値分割（なし / vf / vector / 不明な名前 / 値なし）
    /// - **手順**:
    ///   1. オプションなし、`--control vf`、`--control vector`、`--control=vector` で解析する
    ///   2. `--control vector` に `--realtime` を加えて解析する
    ///   3. `--control dq`、`--control`（値なし）で解析する
    /// - **期待値**:
    ///   - 手順 1: 制御方式は vf、vf、vector、vector
    ///   - 手順 2: vector で実時間モード
    ///   - 手順 3: エラー。理由に "--control" を含む
    /// - **Verifies**: SPEC-VEC-015
    #[test]
    fn selects_control_mode() {
        assert_eq!(run(&[]).control, Control::Vf);
        assert_eq!(run(&["--control", "vf"]).control, Control::Vf);
        assert_eq!(run(&["--control", "vector"]).control, Control::Vector);
        assert_eq!(run(&["--control=vector"]).control, Control::Vector);
        let o = run(&["--control", "vector", "--realtime"]);
        assert_eq!(o.control, Control::Vector);
        assert!(o.realtime);

        for bad in [&["--control", "dq"][..], &["--control"][..]] {
            let why = parse(bad).unwrap_err();
            assert!(why.contains("--control"), "{bad:?}: {why}");
        }
    }
}
