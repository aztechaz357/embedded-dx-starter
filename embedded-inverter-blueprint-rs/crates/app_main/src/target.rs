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

/// 選んだ制御方式のソフトとモータ
pub enum Target {
    /// V/f 制御と RL 一次遅れの模擬モータ
    Vf(VfTarget),
    /// ベクトル制御と仮想 PMSM
    Vector(VecTarget),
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
    /// 制御方式に合わせて組み立てる
    pub const fn new(control: Control) -> Self {
        match control {
            Control::Vf => Self::Vf(new_vf()),
            Control::Vector => Self::Vector(new_vector()),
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
        match (self, input) {
            (Self::Vf(app), Input::Command(cmd)) => {
                if let (false, Command::Load(ohm)) = (command::apply(*cmd, app), cmd) {
                    eprintln!("sim_inv: 指令を無視しました（load の抵抗が大きすぎて、模擬モータの計算が発散します: {ohm}）");
                }
            }
            (Self::Vector(app), Input::Command(cmd)) => command::apply_vec(*cmd, app),
            (Self::Vf(app), Input::Debug(text)) => {
                if !watch::execute::<VfTarget>(text, watch, out)? {
                    debug::execute(text, app, time_s, out)?;
                }
            }
            (Self::Vector(app), Input::Debug(text)) => {
                if !watch::execute::<VecTarget>(text, watch, out)? {
                    debug::execute(text, app, time_s, out)?;
                }
            }
        }
        Ok(())
    }

    /// CSV のヘッダ
    pub const fn header(&self) -> &'static str {
        match self {
            Self::Vf(_) => "time_s,state,freq_hz,voltage_v,current_a",
            Self::Vector(_) => "time_s,state,freq_hz,voltage_v,current_a,speed_hz,id_a,iq_a",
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
        match self {
            Self::Vf(app) => {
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
            Self::Vector(app) => {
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
