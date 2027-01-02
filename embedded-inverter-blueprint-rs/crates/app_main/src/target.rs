//! `sim_inv` が動かす制御ソフトとモータの組（制御方式ごとに組み立て、指令を渡し、1 行分ずつ進める）

use std::io::{self, Write};

use inv_app::vector::{VecConfig, VectorApp};
use inv_app::{ControlConfig, InverterApp};
use inv_hal_sim::{SimInverter, SimVecInverter, SimVecInverterConfig};
use inv_middleware::inverter_io::{InverterIo, VecInverterIo};

use crate::command::{self, Command, Input};
use crate::debug;
use crate::options::{Control, SIM_DT_S, SIM_VEC_DT_S, SIM_VEC_SUBSTEPS};
use crate::watch::{self, Watch};

/// 制御周期の処理と負荷の変更（ランプ・過電流保護は共通）
const CONTROL: ControlConfig = ControlConfig {
    v_per_hz: 4.0,
    max_voltage_v: 200.0,
    accel_rate_hz_s: 50.0,
    oc_threshold_a: 15.0,
};

/// ベクトル制御のパラメータ
const VECTOR: VecConfig = VecConfig {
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

/// 仮想 PMSM の定数（起動したときの値。変えてよい範囲は、この値から決める）
pub const PMSM: SimVecInverterConfig = SimVecInverterConfig {
    r_ohm: 0.5,
    l_h: 0.005,
    flux_wb: 0.2,
    inertia_kgm2: 0.005,
    friction_nms: 0.001,
    pole_pairs: 2.0,
};

/// 1 ms ごとに変数を出すときの、ベクトル制御の周期の数（1 ms ÷ 100 µs）
const FAST_SUBSTEPS: u32 = 10;

/// V/f 制御のソフトと、RL 一次遅れの模擬モータ
pub type VfTarget = InverterApp<InverterIo<SimInverter>>;

/// ベクトル制御のソフトと、仮想 PMSM
pub type VecTarget = VectorApp<VecInverterIo<SimVecInverter>>;

/// 制御方式ごとのソフトとモータ（使うのは、選んだ制御方式の組だけ。もう一方は、止めたときの値のまま待つ）
pub struct Target {
    /// 選んだ制御方式
    control: Control,
    /// V/f 制御と RL 一次遅れの模擬モータ
    vf: VfTarget,
    /// ベクトル制御と仮想 PMSM
    vector: VecTarget,
}

/// V/f 制御を組み立てる（DI: HAL の実装（模擬インバータ）→ Middleware 層の入出力 → App の順につなぐ）
pub const fn new_vf() -> VfTarget {
    InverterApp::new(InverterIo::new(SimInverter::new(20.0, 0.5)), CONTROL)
}

/// ベクトル制御を組み立てる（つなぐ順は [`new_vf`] と同じ）
pub const fn new_vector() -> VecTarget {
    VectorApp::new(
        VecInverterIo::new(SimVecInverter::new(PMSM)),
        CONTROL,
        VECTOR,
    )
}

impl Target {
    /// 両方の制御方式を組み立て、`control` を選ぶ
    pub const fn new(control: Control) -> Self {
        Self {
            control,
            vf: new_vf(),
            vector: new_vector(),
        }
    }

    /// 指令 1 つを、選んだ制御方式のソフトとモータに反映する。設定値と変数の指令への返事は `out` に書く
    ///
    /// Trace: SPEC-SIM-007, SPEC-VEC-023, SPEC-PARAM-001, SPEC-PARAM-005, SPEC-PARAM-006
    pub fn apply(
        &mut self,
        input: &Input,
        time_s: f64,
        watch: &mut Watch,
        out: &mut impl Write,
    ) -> io::Result<()> {
        match (self.control, input) {
            (_, Input::Debug(text)) => self.apply_debug(text, time_s, watch, out)?,
            (Control::Vf, Input::Command(cmd)) => {
                if let (false, Command::Load(ohm)) = (command::apply(*cmd, &mut self.vf), cmd) {
                    eprintln!("sim_inv: 指令を無視しました（load の抵抗が大きすぎて、模擬モータの計算が発散します: {ohm}）");
                }
            }
            (Control::Vector, Input::Command(cmd)) => command::apply_vec(*cmd, &mut self.vector),
        }
        Ok(())
    }

    /// 設定値と変数の指令 1 つを実行する。制御方式はここで、ほかは選んだ制御方式の組で扱う
    fn apply_debug(
        &mut self,
        text: &str,
        time_s: f64,
        watch: &mut Watch,
        out: &mut impl Write,
    ) -> io::Result<()> {
        let words: Vec<&str> = text.split_whitespace().collect();
        match words[..] {
            ["params"] => debug::list_control(self.control, out)?,
            ["set", debug::CONTROL_MODE, value] => {
                return self.set_control(value, time_s, watch, out)
            }
            _ => {}
        }
        match self.control {
            Control::Vf => {
                if !watch::execute::<VfTarget>(text, watch, out)? {
                    debug::execute(text, &mut self.vf, time_s, out)?;
                }
            }
            Control::Vector => {
                if !watch::execute::<VecTarget>(text, watch, out)? {
                    debug::execute(text, &mut self.vector, time_s, out)?;
                }
            }
        }
        Ok(())
    }

    /// 制御方式を切り替え、返事を書く。変わったら、信号の選択を始めに戻し、新しい CSV のヘッダを書く
    ///
    /// 切り替えた先のソフトとモータは、前に止めたときの設定値と状態から続ける。
    ///
    /// Trace: SPEC-PARAM-013
    fn set_control(
        &mut self,
        value: &str,
        time_s: f64,
        watch: &mut Watch,
        out: &mut impl Write,
    ) -> io::Result<()> {
        let name = debug::CONTROL_MODE;
        let state = match self.control {
            Control::Vf => self.vf.state(),
            Control::Vector => self.vector.state(),
        };
        let control = match debug::parse_control(value, state.as_str()) {
            Ok(control) => control,
            Err(why) => return writeln!(out, "# error set {name} {why}"),
        };
        let number = u8::from(control == Control::Vector);
        writeln!(out, "# ok set {name} {number} {time_s:.2}")?;
        if control != self.control {
            self.control = control;
            *watch = Watch::default();
            writeln!(out, "{}", self.header())?;
        }
        Ok(())
    }

    /// CSV のヘッダ
    pub const fn header(&self) -> &'static str {
        match self.control {
            Control::Vf => "time_s,state,freq_hz,voltage_v,current_a",
            Control::Vector => "time_s,state,freq_hz,voltage_v,current_a,speed_hz,id_a,iq_a",
        }
    }

    /// 1 行分（10 ms）を計算し、CSV の 1 行と、選んだ変数の行を書く
    ///
    /// ベクトル制御では 100 µs の制御周期を [`SIM_VEC_SUBSTEPS`] 回くり返し、最初の制御周期の後に行を書く。
    /// 1 ms ごとの計測を選んでいれば、行の間にも変数の行を書く。
    /// 単精度の値は、C 言語版の `printf` と同じく倍精度にしてから書式化する。
    ///
    /// Trace: SPEC-SIM-003, SPEC-VEC-010, SPEC-VEC-017, SPEC-VEC-018, SPEC-PARAM-007, SPEC-PARAM-011
    pub fn run_row(&mut self, t: f64, watch: &Watch, out: &mut impl Write) -> io::Result<()> {
        match self.control {
            Control::Vf => {
                let app = &mut self.vf;
                app.tick(SIM_DT_S);
                writeln!(
                    out,
                    "{:.2},{},{:.2},{:.2},{:.3}",
                    t,
                    app.state().as_str(),
                    app.freq_hz(),
                    app.voltage_v(),
                    app.current_a()
                )?;
                watch.print(app, t, out)?;
                app.io_mut().hal_mut().step(SIM_DT_S);
            }
            Control::Vector => {
                let app = &mut self.vector;
                for j in 0..SIM_VEC_SUBSTEPS {
                    app.tick(SIM_VEC_DT_S);
                    if j == 0 {
                        let i = app.current_dq();
                        writeln!(
                            out,
                            "{:.2},{},{:.2},{:.2},{:.3},{:.2},{:.3},{:.3}",
                            t,
                            app.state().as_str(),
                            f64::from(app.freq_hz()),
                            f64::from(app.voltage_v()),
                            f64::from(app.current_a()),
                            f64::from(app.speed_hz()),
                            f64::from(i.d),
                            f64::from(i.q)
                        )?;
                    }
                    if j == 0 || (watch.fast() && j % FAST_SUBSTEPS == 0) {
                        let part = f64::from(j) / f64::from(SIM_VEC_SUBSTEPS);
                        watch.print(app, t + (part * SIM_DT_S), out)?;
                    }
                    app.io_mut().hal_mut().step(SIM_VEC_DT_S);
                }
            }
        }
        Ok(())
    }
}

#[cfg(test)]
mod integration_tests {
    //! 制御方式の切り替えのコンポーネント統合テスト
    //! （IT-SDBG-06、C 言語版 `tests/integration/test_sim_debug.cpp` と同じケース）

    use super::*;

    /// 指令を 1 つ反映し、返事を受け取る（時刻は 1.23 s とする）
    fn run(target: &mut Target, line: &str) -> String {
        let input = command::parse_line(line).expect("valid").expect("command");
        let mut out = Vec::new();
        target
            .apply(&input, 1.23, &mut Watch::default(), &mut out)
            .expect("write");
        String::from_utf8(out).expect("utf-8")
    }

    /// 出力を捨てて、`rows` 行分（1 行 10 ms）進める
    fn advance(target: &mut Target, rows: u32) {
        for _ in 0..rows {
            target
                .run_row(0.0, &Watch::default(), &mut io::sink())
                .expect("write");
        }
    }

    /// IT-SDBG-06 制御方式は STOP のときだけ切り替わり、それぞれの設定値は残る
    ///
    /// - **目的**: 運転中や FAULT 中に制御方式が変わらないことと、切り替えても変えた設定値が消えないことを確認する。
    /// - **技法**: 状態遷移（STOP・RUN・FAULT）、同値分割（0・1・範囲の外・整数でない値・NaN）
    /// - **手順**:
    ///   1. `v_per_hz` を 5 にし、`control_mode` に 2・0.5・nan を指定する
    ///   2. `control_mode` を 1 にし、`current_kp` を 8 にする
    ///   3. ベクトル制御で運転を始め、`control_mode` に 0 を指定する
    ///   4. 止めてから `control_mode` を 0 にし、もう一度 1 にする
    ///   5. V/f 制御を FAULT にし、`control_mode` に 1 を指定する
    /// - **期待値**:
    ///   - 手順 1・3・5: 理由を返して断り、制御方式は変わらない
    ///   - 手順 2・4: 新しい CSV のヘッダが出て切り替わり、`v_per_hz` は 5、`current_kp` は 8 のまま
    /// - **Verifies**: SPEC-PARAM-013
    #[test]
    fn switches_control_only_when_stopped() {
        const TO_VECTOR: &str = "# ok set control_mode 1 1.23\n\
            time_s,state,freq_hz,voltage_v,current_a,speed_hz,id_a,iq_a\n";
        const TO_VF: &str =
            "# ok set control_mode 0 1.23\ntime_s,state,freq_hz,voltage_v,current_a\n";
        let mut t = Target::new(Control::Vf);
        run(&mut t, "set v_per_hz 5");
        for (value, why) in [
            ("2", "範囲は 0〜1 - です: 2"),
            ("0.5", "整数で指定してください: 0.5"),
            ("nan", "範囲は 0〜1 - です: nan"),
        ] {
            let reply = run(&mut t, &format!("set control_mode {value}"));
            assert_eq!(reply, format!("# error set control_mode {why}\n"));
        }
        assert!(run(&mut t, "params").starts_with("# param control_mode 0 0 1 - stop\n"));

        assert_eq!(run(&mut t, "set control_mode 1"), TO_VECTOR);
        assert_eq!(
            run(&mut t, "set control_mode 1"),
            "# ok set control_mode 1 1.23\n"
        );
        run(&mut t, "set current_kp 8");
        run(&mut t, "run 10");
        advance(&mut t, 1);
        assert_eq!(
            run(&mut t, "set control_mode 0"),
            "# error set control_mode STOP のときだけ変えられます（今は RUN）\n"
        );

        run(&mut t, "stop");
        advance(&mut t, 50);
        assert_eq!(run(&mut t, "set control_mode 0"), TO_VF);
        assert!(run(&mut t, "params").contains("# param v_per_hz 5 "));
        assert_eq!(run(&mut t, "set control_mode 1"), TO_VECTOR);
        assert!(run(&mut t, "params").contains("# param current_kp 8 "));

        run(&mut t, "set control_mode 0");
        run(&mut t, "load 0.1");
        run(&mut t, "run 50");
        advance(&mut t, 200);
        assert_eq!(
            run(&mut t, "set control_mode 1"),
            "# error set control_mode STOP のときだけ変えられます（今は FAULT）\n"
        );
    }
}
