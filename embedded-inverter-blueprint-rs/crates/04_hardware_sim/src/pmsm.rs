//! PC 用の仮想 PMSM（表面磁石形の永久磁石同期モータ）
//!
//! dq 軸の電圧方程式と運動方程式を、前進オイラー法で積分する。
//!
//! - 電圧: `vd = R id + L did/dt − ωe L iq`、`vq = R iq + L diq/dt + ωe (L id + ψ)`
//! - トルク: `Te = 1.5 p ψ iq`
//! - 運動: `J dωm/dt = Te − B ωm − TL`、`dθm/dt = ωm`
//!
//! ここで `ωe = p ωm`（p は極対数）。d 軸と q 軸のインダクタンスは同じ L とする。
//! C 言語版（`sim_pmsm.c`）と同じ順序で単精度の計算をし、結果をビット単位で一致させる。

use core::f32::consts::TAU;

// Hardware 層は Library を使わない（コンポーネント図）ので、定数を自分で持つ

/// 1/√3
const INV_SQRT3: f32 = 0.577_350_26;
/// √3/2
const SQRT3_HALF: f32 = 0.866_025_4;

/// 仮想 PMSM のパラメータ
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct PmsmConfig {
    /// 巻線抵抗（1 相）\[Ω\]
    pub r_ohm: f32,
    /// d 軸・q 軸のインダクタンス \[H\]
    pub l_h: f32,
    /// 磁石による鎖交磁束 \[Wb\]
    pub flux_wb: f32,
    /// 回転子と負荷の慣性モーメント \[kg·m²\]
    pub inertia_kgm2: f32,
    /// 粘性摩擦の係数 \[N·m·s/rad\]
    pub friction_nms: f32,
    /// 極対数
    pub pole_pairs: f32,
}

/// 仮想 PMSM
#[derive(Debug, Clone, PartialEq)]
pub struct SimPmsm {
    /// パラメータ
    cfg: PmsmConfig,
    /// d 軸電流 \[A\]
    id_a: f32,
    /// q 軸電流 \[A\]
    iq_a: f32,
    /// 機械角速度 \[rad/s\]
    speed_rad_s: f32,
    /// 機械角 \[rad\]（0〜2π）
    angle_rad: f32,
    /// 三相の電圧指令 \[V\]（U・V・W）
    voltages_v: [f32; 3],
    /// 負荷トルク \[N·m\]（正の向きに回っている間だけ働く）
    load_nm: f32,
    /// ゲートが有効か
    gate_on: bool,
}

impl SimPmsm {
    /// 仮想 PMSM を生成する（停止・電流 0 A・機械角 0 rad・負荷 0 N·m・ゲート遮断）
    ///
    /// Trace: SPEC-VEC-018
    pub const fn new(cfg: PmsmConfig) -> Self {
        Self {
            cfg,
            id_a: 0.0,
            iq_a: 0.0,
            speed_rad_s: 0.0,
            angle_rad: 0.0,
            voltages_v: [0.0; 3],
            load_nm: 0.0,
            gate_on: false,
        }
    }

    /// 動作中にモータの定数を変える（変えた瞬間の電流・速度・角度は変えない）
    ///
    /// 極対数は使わず、始めの値のままにする（途中で変えると電気角が飛ぶため）。
    ///
    /// Trace: SPEC-PARAM-010
    pub fn set_config(&mut self, cfg: PmsmConfig) {
        self.cfg = PmsmConfig {
            pole_pairs: self.cfg.pole_pairs,
            ..cfg
        };
    }

    /// 今の定数
    ///
    /// Trace: SPEC-PARAM-010
    pub const fn config(&self) -> &PmsmConfig {
        &self.cfg
    }

    /// 負荷トルク \[N·m\] を変える
    ///
    /// 正の向き（機械角速度 > 0）に回っている間だけ、回転を妨げる向きに働く。
    ///
    /// Trace: SPEC-VEC-020
    pub fn set_load_torque(&mut self, load_nm: f32) {
        self.load_nm = load_nm;
    }

    /// 負荷トルク \[N·m\]
    pub const fn load_nm(&self) -> f32 {
        self.load_nm
    }

    /// 発生トルク `1.5 p ψ iq` \[N·m\]
    ///
    /// Trace: SPEC-VEC-018
    pub fn torque_nm(&self) -> f32 {
        1.5 * self.cfg.pole_pairs * self.cfg.flux_wb * self.iq_a
    }

    /// d 軸電流 \[A\]
    pub const fn id_a(&self) -> f32 {
        self.id_a
    }

    /// q 軸電流 \[A\]
    pub const fn iq_a(&self) -> f32 {
        self.iq_a
    }

    /// 機械角速度 \[rad/s\]
    pub const fn speed_rad_s(&self) -> f32 {
        self.speed_rad_s
    }

    /// 三相の電圧 \[V\]（U・V・W。ゲート遮断中は 0）
    pub const fn voltages_v(&self) -> [f32; 3] {
        self.voltages_v
    }

    /// ゲートが有効か
    pub const fn gate_on(&self) -> bool {
        self.gate_on
    }

    /// モータを 1 ステップ積分する
    ///
    /// 三相の電圧指令を機械角から dq 軸に変換し、電流・速度・角度を前進オイラー法で進める。
    /// ゲート遮断中は電流を 0 A とし、摩擦と負荷だけで減速させる。
    ///
    /// Trace: SPEC-VEC-018, SPEC-VEC-019, SPEC-VEC-020
    pub fn step(&mut self, dt_s: f32) {
        let pole_pairs = self.cfg.pole_pairs;
        let l_h = self.cfg.l_h;
        let omega_e = pole_pairs * self.speed_rad_s;

        if !self.gate_on {
            // 還流ダイオードを通る電流は扱わず、ゲート遮断中は 0 A とする
            self.id_a = 0.0;
            self.iq_a = 0.0;
        }
        let torque = self.torque_nm();
        let load = if self.speed_rad_s > 0.0 {
            self.load_nm
        } else {
            0.0
        };

        if self.gate_on {
            let theta_e = pole_pairs * self.angle_rad;
            let s = theta_e.sin();
            let c = theta_e.cos();
            let [vu, vv, vw] = self.voltages_v;
            let alpha = ((2.0 * vu) - vv - vw) / 3.0;
            let beta = (vv - vw) * INV_SQRT3;
            let vd = (alpha * c) + (beta * s);
            let vq = (beta * c) - (alpha * s);
            let did_dt = ((vd - (self.cfg.r_ohm * self.id_a)) + (omega_e * l_h * self.iq_a)) / l_h;
            let diq_dt = ((vq - (self.cfg.r_ohm * self.iq_a))
                - (omega_e * ((l_h * self.id_a) + self.cfg.flux_wb)))
                / l_h;
            self.id_a += did_dt * dt_s;
            self.iq_a += diq_dt * dt_s;
        }

        self.angle_rad += self.speed_rad_s * dt_s;
        if self.angle_rad >= TAU {
            self.angle_rad -= TAU;
        } else if self.angle_rad < 0.0 {
            self.angle_rad += TAU;
        }
        self.speed_rad_s += ((torque - (self.cfg.friction_nms * self.speed_rad_s)) - load)
            / self.cfg.inertia_kgm2
            * dt_s;
    }

    /// 三相の電圧 \[V\] を掛け、ゲートを有効にする
    ///
    /// Trace: SPEC-VEC-018
    pub fn apply_voltages(&mut self, vu_v: f32, vv_v: f32, vw_v: f32) {
        self.voltages_v = [vu_v, vv_v, vw_v];
        self.gate_on = true;
    }

    /// ゲートを遮断し、電圧を 0 V にする
    ///
    /// Trace: SPEC-VEC-019
    pub fn open_gate(&mut self) {
        self.gate_on = false;
        self.voltages_v = [0.0; 3];
    }

    /// dq 軸の電流を、機械角から三相の電流 \[A\] に戻して `[U, V, W]` の順に返す
    ///
    /// Trace: SPEC-VEC-018
    pub fn currents(&self) -> [f32; 3] {
        let theta_e = self.cfg.pole_pairs * self.angle_rad;
        let s = theta_e.sin();
        let c = theta_e.cos();
        let alpha = (self.id_a * c) - (self.iq_a * s);
        let beta = (self.id_a * s) + (self.iq_a * c);
        let half_alpha = 0.5 * alpha;
        let beta_part = SQRT3_HALF * beta;
        [alpha, -half_alpha + beta_part, -half_alpha - beta_part]
    }

    /// 機械角 \[rad\]（0〜2π）
    ///
    /// Trace: SPEC-VEC-018
    pub const fn angle_rad(&self) -> f32 {
        self.angle_rad
    }
}

#[cfg(test)]
mod tests {
    //! 仮想 PMSM のコンポーネントテスト（UT-PMSM-01〜07。C 版の `test_hardware_sim_pmsm.cpp` と同じケース）
    //!
    //! - パラメータは [`pmsm_cfg`]（製品と同じ値。`spec/usdm/25_vector_control.yaml`）、積分刻みは制御周期と同じ 100 µs。
    //! - 制御器は使わず、テストが三相の電圧を直接与える。期待値はモータの式を倍精度で計算する。

    use super::*;
    use core::f64::consts::PI;

    /// 積分刻み \[s\]（制御周期と同じ）
    const DT: f32 = 1e-4;

    /// 製品と同じパラメータ
    fn pmsm_cfg() -> PmsmConfig {
        PmsmConfig {
            r_ohm: 0.5,
            l_h: 0.005,
            flux_wb: 0.2,
            inertia_kgm2: 0.005,
            friction_nms: 0.001,
            pole_pairs: 2.0,
        }
    }

    /// 倍精度の値を単精度に丸める（テストの入力用）
    #[allow(clippy::cast_possible_truncation)]
    fn f32_of(x: f64) -> f32 {
        x as f32
    }

    /// `actual` と `expected` の差が `tol` 以下か確かめる
    fn assert_near(actual: f32, expected: f64, tol: f64) {
        let diff = (f64::from(actual) - expected).abs();
        assert!(
            diff <= tol,
            "actual {actual}, expected {expected}, diff {diff} > {tol}"
        );
    }

    /// 回転子に対する向き（dq 軸）で決めた電圧を、今の機械角で三相に直して与える
    fn apply_dq_voltage(m: &mut SimPmsm, vd: f64, vq: f64) {
        let theta_e = f64::from(m.cfg.pole_pairs) * f64::from(m.angle_rad);
        let alpha = (vd * theta_e.cos()) - (vq * theta_e.sin());
        let beta = (vd * theta_e.sin()) + (vq * theta_e.cos());
        let vv = (-0.5 * alpha) + (3.0_f64.sqrt() / 2.0 * beta);
        let vw = (-0.5 * alpha) - (3.0_f64.sqrt() / 2.0 * beta);
        m.apply_voltages(f32_of(alpha), f32_of(vv), f32_of(vw));
    }

    /// UT-PMSM-01 初期化すると停止・電流 0 A・機械角 0 rad・ゲート遮断になる
    ///
    /// - **目的**: シミュレーションの開始時に、モータが止まっていて、電流も流れていないことを確認する。
    /// - **技法**: 初期状態の確認
    /// - **手順**:
    ///   1. `SimPmsm::new` の直後に、三相の電流と機械角を読む
    /// - **期待値**:
    ///   - 三相の電流 0 A、機械角 0 rad、発生トルク 0 N·m、ゲート遮断
    /// - **Verifies**: SPEC-VEC-018
    #[test]
    #[allow(clippy::float_cmp)]
    fn init_starts_at_rest() {
        let m = SimPmsm::new(pmsm_cfg());
        assert_eq!(m.currents(), [0.0; 3]);
        assert_eq!(m.angle_rad(), 0.0);
        assert_eq!(m.torque_nm(), 0.0);
        assert_eq!(m.speed_rad_s(), 0.0);
        assert!(!m.gate_on());
    }

    /// UT-PMSM-02 三相の電圧を、回転子の角度に合わせて dq 軸の電圧として受け取る
    ///
    /// - **目的**: 電圧の座標変換の向き（電気角 = 極対数 × 機械角、d 軸 = 磁石の N 極の向き）が正しいことを確認する。
    /// - **技法**: 代表値（機械角 π/4 = 電気角 π/2。d 軸が β 軸と重なる）
    /// - **前提**: 停止中（ω = 0）、電流 0 A、機械角 π/4 rad
    /// - **手順**:
    ///   1. U 相 0 V・V 相 5√3 V・W 相 −5√3 V（d 軸 10 V・q 軸 0 V に当たる）を与え、1 ステップ進める
    /// - **期待値**:
    ///   - d 軸電流 = 10 V × 100 µs ÷ 5 mH = 0.2 A、q 軸電流 = 0 A（誤差 1e-5 A 以内）
    /// - **Verifies**: SPEC-VEC-018
    #[test]
    fn voltage_input_uses_rotor_frame() {
        let mut m = SimPmsm::new(pmsm_cfg());
        m.angle_rad = f32_of(PI / 4.0);
        let v = f32_of(5.0 * 3.0_f64.sqrt());
        m.apply_voltages(0.0, v, -v);
        assert!(m.gate_on());
        m.step(DT);
        assert_near(m.id_a(), 0.2, 1e-5);
        assert_near(m.iq_a(), 0.0, 1e-5);
    }

    /// UT-PMSM-03 dq 軸の電流を、回転子の角度に合わせて三相の電流として返す
    ///
    /// - **目的**: 電流の座標変換の向きが、電圧の変換（UT-PMSM-02）と同じ向きであることを確認する。
    /// - **技法**: 代表値（機械角 π/4 = 電気角 π/2）
    /// - **前提**: d 軸電流 0 A、q 軸電流 2 A、機械角 π/4 rad
    /// - **手順**:
    ///   1. 三相の電流と機械角を読む
    /// - **期待値**:
    ///   - U 相 −2 A、V 相 1 A、W 相 1 A（誤差 1e-5 A 以内。q 軸は d 軸より電気角で π/2 進む）
    ///   - 機械角 π/4 rad
    /// - **Verifies**: SPEC-VEC-018
    #[test]
    #[allow(clippy::float_cmp)]
    fn phase_currents_follow_rotor_angle() {
        let mut m = SimPmsm::new(pmsm_cfg());
        m.iq_a = 2.0;
        m.angle_rad = f32_of(PI / 4.0);
        let [iu, iv, iw] = m.currents();
        assert_near(iu, -2.0, 1e-5);
        assert_near(iv, 1.0, 1e-5);
        assert_near(iw, 1.0, 1e-5);
        assert_eq!(m.angle_rad(), f32_of(PI / 4.0));
    }

    /// UT-PMSM-04 機械角は速度で進み、0〜2π に収まる
    ///
    /// - **目的**: 位置センサの代わりに返す機械角が、正転・逆転のどちらでも 0〜2π の範囲で連続して進むことを確認する。
    /// - **技法**: 境界値分析（2π をまたぐ・0 をまたぐ）
    /// - **前提**: ゲート遮断（電流 0 A）、負荷 0 N·m
    /// - **手順**:
    ///   1. 機械角 6.275 rad・速度 100 rad/s で 1 ステップ進める
    ///   2. 機械角 0.005 rad・速度 −100 rad/s で 1 ステップ進める
    /// - **期待値**:
    ///   - 手順 1: 機械角 = 6.275 + 0.01 − 2π ≒ 0.0018 rad。速度は摩擦の分だけ小さくなる（100 − 100 µs × 0.1 ÷ 0.005 = 99.998 rad/s）
    ///   - 手順 2: 機械角 = 0.005 − 0.01 + 2π ≒ 6.2782 rad
    /// - **Verifies**: SPEC-VEC-018
    #[test]
    fn angle_wraps_and_tracks_speed() {
        let mut m = SimPmsm::new(pmsm_cfg());
        m.angle_rad = 6.275;
        m.speed_rad_s = 100.0;
        m.step(DT);
        assert_near(m.angle_rad(), 6.285 - (2.0 * PI), 1e-5);
        assert_near(m.speed_rad_s(), 99.998, 1e-4);

        m.angle_rad = 0.005;
        m.speed_rad_s = -100.0;
        m.step(DT);
        assert_near(m.angle_rad(), -0.005 + (2.0 * PI), 1e-5);
    }

    /// UT-PMSM-05 定常状態の電流・トルク・速度が、モータの式から計算した値と一致する
    ///
    /// - **目的**: 仮想 PMSM の電圧方程式・トルク・運動方程式の組み合わせが正しく、制御器の確認の土台にできることを確認する。
    /// - **技法**: モータの式から求めた定常状態との比較。目標の速度を電気角 50 Hz（機械角速度 ω = 50π rad/s）、負荷 1 N·m とし、定常で d 軸電流 0 A になる dq 軸の電圧を式から求めて与え続ける
    ///   - q 軸電流 iq = (負荷 + B ω) ÷ (1.5 × 極対数 × 鎖交磁束) ≒ 1.9285 A
    ///   - d 軸の電圧 = −ω_e L iq、q 軸の電圧 = R iq + ω_e × 鎖交磁束（ω_e = 極対数 × ω）
    /// - **前提**: 停止中から始める
    /// - **手順**:
    ///   1. 負荷を 1 N·m にし、毎ステップ、今の機械角で上の dq 軸の電圧を三相に直して与え、2 s 進める
    /// - **期待値**:
    ///   - 速度 = 50π rad/s（誤差 0.1% 以内）
    ///   - q 軸電流 = 1.9285 A（誤差 2e-3 A 以内）、d 軸電流 = 0 A（誤差 5e-3 A 以内）
    ///   - 発生トルク = 負荷 ＋ 摩擦 = 1 + B ω（誤差 1e-3 N·m 以内）
    ///   - 三相の電流から求めた振幅 √(2/3 × (iu² + iv² + iw²)) = q 軸電流（誤差 2e-3 A 以内）
    ///
    /// 単精度の速度（約 157 rad/s）は、1 ステップの増分が 1.5e-5 rad/s（最小の刻みの半分）より小さいと変わらなくなる。
    /// このため速度は理論値の 0.01% 手前で止まり、q 軸の電圧方程式を通して d 軸電流に約 0.002 A の差が残る。
    /// - **Verifies**: SPEC-VEC-021
    #[test]
    fn steady_state_matches_theory() {
        let (p, r, l, flux, b, load) = (2.0, 0.5, 0.005, 0.2, 0.001, 1.0);
        let omega_m = 50.0 * PI;
        let omega_e = p * omega_m;
        let iq = (load + (b * omega_m)) / (1.5 * p * flux);
        let vd = -omega_e * l * iq;
        let vq = (r * iq) + (omega_e * flux);

        let mut m = SimPmsm::new(pmsm_cfg());
        m.set_load_torque(f32_of(load));
        for _ in 0..20000 {
            apply_dq_voltage(&mut m, vd, vq);
            m.step(DT);
        }

        assert_near(m.speed_rad_s(), omega_m, omega_m * 1e-3);
        assert_near(m.id_a(), 0.0, 5e-3);
        assert_near(m.iq_a(), iq, 2e-3);
        assert_near(m.torque_nm(), load + (b * omega_m), 1e-3);
        let amp = (2.0 / 3.0
            * m.currents()
                .iter()
                .map(|&i| f64::from(i) * f64::from(i))
                .sum::<f64>())
        .sqrt();
        assert!((amp - iq).abs() <= 2e-3, "amp {amp}");
    }

    /// UT-PMSM-06 ゲートを遮断すると電流は 0 A になり、摩擦と負荷で減速して止まる
    ///
    /// - **目的**: 異常停止の後に、モータがトルクを出さずに惰性で止まることと、負荷で逆向きに回り出さないことを確認する。
    /// - **技法**: 状態の変化（通電中 → ゲート遮断）
    /// - **前提**: 速度 100 rad/s、d 軸電流 1 A、q 軸電流 2 A、負荷 1 N·m、ゲート有効
    /// - **手順**:
    ///   1. `open_gate` を呼び、1 ステップ進める
    ///   2. 続けて 1 s 進める
    /// - **期待値**:
    ///   - 手順 1: d 軸・q 軸電流 0 A、三相の電流 0 A、発生トルク 0 N·m、ゲート遮断
    ///   - 手順 1: 速度 = 100 − 100 µs × (B × 100 + 1) ÷ J = 99.978 rad/s（誤差 1e-4 以内）
    ///   - 手順 2: 途中の速度は −0.022 rad/s（負荷が 1 ステップだけ逆向きに効いた分）を下回らず、最後は 0.022 rad/s 以下
    /// - **Verifies**: SPEC-VEC-019, SPEC-VEC-020
    #[test]
    #[allow(clippy::float_cmp)]
    fn gate_off_zero_current_and_coasts() {
        let mut m = SimPmsm::new(pmsm_cfg());
        m.set_load_torque(1.0);
        m.apply_voltages(10.0, 0.0, -10.0);
        m.speed_rad_s = 100.0;
        m.id_a = 1.0;
        m.iq_a = 2.0;

        m.open_gate();
        m.step(DT);
        assert!(!m.gate_on());
        assert_eq!(m.id_a(), 0.0);
        assert_eq!(m.iq_a(), 0.0);
        assert_eq!(m.torque_nm(), 0.0);
        assert_eq!(m.currents(), [0.0; 3]);
        assert_near(m.speed_rad_s(), 99.978, 1e-4);

        let mut lowest = m.speed_rad_s();
        for _ in 0..10000 {
            m.step(DT);
            lowest = lowest.min(m.speed_rad_s());
        }
        assert!(lowest >= -0.0221, "lowest {lowest}");
        assert!(m.speed_rad_s().abs() <= 0.0221);
    }

    /// UT-PMSM-07 負荷トルクは正の向きに回っている間だけ働く
    ///
    /// - **目的**: 指令 torque で変えた負荷が回転を妨げる向きに働き、止まっているモータを逆向きに回さないことを確認する。
    /// - **技法**: 同値分割（停止中 / 正転中）
    /// - **前提**: ゲート遮断（電流 0 A）
    /// - **手順**:
    ///   1. 停止中に負荷を 1 N·m にして、1000 ステップ進める
    ///   2. 速度 10 rad/s で負荷 0 N·m と 2 N·m のときに 1 ステップずつ進め、速度の減り方を比べる
    /// - **期待値**:
    ///   - 手順 1: 速度 0 rad/s、機械角 0 rad のまま
    ///   - 手順 2: 負荷 2 N·m のほうが 100 µs × 2 ÷ J = 0.04 rad/s だけ多く減る（誤差 1e-5 以内）
    /// - **Verifies**: SPEC-VEC-020
    #[test]
    #[allow(clippy::float_cmp)]
    fn load_acts_only_while_forward() {
        let mut m = SimPmsm::new(pmsm_cfg());
        m.set_load_torque(1.0);
        for _ in 0..1000 {
            m.step(DT);
        }
        assert_eq!(m.speed_rad_s(), 0.0);
        assert_eq!(m.angle_rad(), 0.0);

        m.set_load_torque(0.0);
        m.speed_rad_s = 10.0;
        m.step(DT);
        let no_load = m.speed_rad_s();

        m.set_load_torque(2.0);
        m.speed_rad_s = 10.0;
        m.step(DT);
        assert_near(no_load - m.speed_rad_s(), 0.04, 1e-5);
    }
    /// UT-PMSM-08 定数を変えても、その瞬間の電流・速度・角度と、極対数は変わらない
    ///
    /// - **目的**: 動作中にモータの定数を変えたときに、実際にはない電流や角度の飛びが波形に出ないことを確認する。
    /// - **技法**: 状態の変化の前後の比較
    /// - **手順**:
    ///   1. q 軸に 5 V を 100 周期かけて回す
    ///   2. 巻線抵抗を 2 Ω、極対数を 3 にした定数を渡す
    /// - **期待値**:
    ///   - 三相の電流・速度・機械角は、変える前と同じ。巻線抵抗は 2 Ω、極対数は 2 のまま
    /// - **Verifies**: SPEC-PARAM-010
    #[test]
    #[allow(clippy::float_cmp)]
    fn config_change_keeps_state_and_pole_pairs() {
        let mut m = SimPmsm::new(pmsm_cfg());
        for _ in 0..100 {
            apply_dq_voltage(&mut m, 0.0, 5.0);
            m.step(DT);
        }
        let before = (m.currents(), m.speed_rad_s(), m.angle_rad());
        assert_ne!(m.angle_rad(), 0.0);
        m.set_config(PmsmConfig {
            r_ohm: 2.0,
            pole_pairs: 3.0,
            ..pmsm_cfg()
        });
        assert_eq!((m.currents(), m.speed_rad_s(), m.angle_rad()), before);
        assert_eq!(m.config().r_ohm, 2.0);
        assert_eq!(m.config().pole_pairs, 2.0);
    }
}
