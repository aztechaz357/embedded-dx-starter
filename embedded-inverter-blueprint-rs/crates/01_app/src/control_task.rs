//! タイマ割り込みによる制御周期と、メイン処理との共有データの保護
//!
//! [`ControlTask`] は [`InverterApp`] を `critical_section::Mutex<RefCell<…>>` に入れて持つ。
//! 割り込みとメイン処理のどちらからも `&self` で使えるので `static` に置ける。中のデータには
//! 割り込み禁止区間の中でしか触れず、排他を忘れたコードはコンパイルできない。
//!
//! ## 使い方
//!
//! 1. `static TASK: ControlTask<…> = ControlTask::new(制御周期 [s], 制御周期 [カウント]);`
//! 2. 起動時に周辺回路を組み立て、[`ControlTask::install`] で登録する
//! 3. 制御周期のタイマ割り込みで [`ControlTask::on_timer`] を呼ぶ
//! 4. メイン処理とほかの割り込み（PWM の更新割り込みなど）からは [`ControlTask::with`] で触る
//!
//! 割り込み禁止の実装（`critical_section` の `acquire` / `release`）は実行ファイル側が用意する。
//! Cortex-M では `cortex-m` クレートの feature `critical-section-single-core` を有効にする。
//!
//! ```mermaid
//! sequenceDiagram
//!     participant TIM as タイマ割り込み
//!     participant Task as ControlTask::on_timer
//!     participant App as InverterApp
//!     TIM->>Task: 制御周期ごと
//!     Task->>Task: now() で入った時刻を記録
//!     Note over Task,App: 割り込み禁止区間の始まり
//!     Task->>Task: 前回からの間隔とジッタを更新
//!     Task->>App: tick(dt_s)
//!     Task->>App: after_tick（周波数の受け渡しなど）
//!     Task->>Task: now() で処理時間を更新
//!     Note over Task,App: 割り込み禁止区間の終わり（元の状態に戻す）
//! ```

use core::cell::RefCell;

use critical_section::Mutex;
use inv_middleware::inverter_io::InverterPort;

use crate::InverterApp;

/// 制御周期の計測結果 \[カウント\]（`on_timer` に渡すカウンタの単位）
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct ControlTiming {
    /// 割り込みの間隔の最小
    pub interval_min: u32,
    /// 割り込みの間隔の最大
    pub interval_max: u32,
    /// 設定した周期と間隔の差（絶対値）の最大 = ジッタ
    pub deviation_max: u32,
    /// 割り込みの処理時間の最大
    pub exec_max: u32,
}

/// 割り込みの間隔と処理時間の計測
#[derive(Debug)]
struct TimingMeter {
    /// 前回の割り込みの時刻 \[カウント\]
    last: Option<u32>,
    /// 間隔の計測結果（1 回も計測していなければ `None`。`exec_max` は使わない）
    interval: Option<ControlTiming>,
    /// 処理時間の最大 \[カウント\]
    exec_max: u32,
}

impl TimingMeter {
    /// まだ計測していない状態で作る
    const fn new() -> Self {
        Self {
            last: None,
            interval: None,
            exec_max: 0,
        }
    }

    /// 割り込みに入った時刻から、間隔と `period_count` とのずれを更新する
    ///
    /// Trace: SPEC-TASK-002
    fn enter(&mut self, now: u32, period_count: u32) {
        if let Some(last) = self.last {
            // カウンタが一周しても正しい
            let interval = now.wrapping_sub(last);
            let deviation = interval.abs_diff(period_count);
            let t = self.interval.get_or_insert(ControlTiming {
                interval_min: interval,
                interval_max: interval,
                deviation_max: deviation,
                exec_max: 0,
            });
            t.interval_min = t.interval_min.min(interval);
            t.interval_max = t.interval_max.max(interval);
            t.deviation_max = t.deviation_max.max(deviation);
        }
        self.last = Some(now);
    }

    /// 計測結果
    ///
    /// Trace: SPEC-TASK-002
    fn result(&self) -> Option<ControlTiming> {
        self.interval.map(|t| ControlTiming {
            exec_max: self.exec_max,
            ..t
        })
    }
}

/// 割り込みとメイン処理で共有するデータ
#[derive(Debug)]
struct Shared<P: InverterPort> {
    /// アプリケーション（登録するまでは `None`）
    app: Option<InverterApp<P>>,
    /// 計測
    meter: TimingMeter,
}

/// 制御周期の処理と、割り込みとメイン処理で共有するアプリケーション
#[derive(Debug)]
pub struct ControlTask<P: InverterPort> {
    /// 共有データ
    shared: Mutex<RefCell<Shared<P>>>,
    /// 制御周期 \[s\]
    dt_s: f64,
    /// 制御周期 \[カウント\]
    period_count: u32,
}

impl<P: InverterPort> ControlTask<P> {
    /// アプリケーションを登録していない状態で作る（`static` の初期値にできる）
    ///
    /// `period_count` は、`on_timer` に渡すカウンタの単位で表した制御周期で、ジッタの基準にする。
    pub const fn new(dt_s: f64, period_count: u32) -> Self {
        Self {
            shared: Mutex::new(RefCell::new(Shared {
                app: None,
                meter: TimingMeter::new(),
            })),
            dt_s,
            period_count,
        }
    }

    /// 共有データを、割り込み禁止区間の中で使う
    ///
    /// Trace: SPEC-TASK-003, SPEC-TASK-004
    fn lock<R>(&self, f: impl FnOnce(&mut Shared<P>) -> R) -> R {
        critical_section::with(|cs| f(&mut self.shared.borrow_ref_mut(cs)))
    }

    /// アプリケーションを登録する（登録済みなら置き換え、前のものを返す）
    ///
    /// Trace: SPEC-TASK-005
    pub fn install(&self, app: InverterApp<P>) -> Option<InverterApp<P>> {
        self.lock(|s| s.app.replace(app))
    }

    /// タイマ割り込みの処理（間隔を計測し、制御周期の処理を 1 回行う）
    ///
    /// * `now` — 増え続ける 32 ビットのカウンタを読む関数
    /// * `after_tick` — `tick` の直後に、同じ割り込み禁止区間の中で行う処理。実機の HAL への周波数の受け渡しに使う
    ///
    /// アプリケーションを登録するまでは何もしない。
    ///
    /// # Panics
    ///
    /// `after_tick` の中から、同じ `ControlTask` の関数を呼んだとき。
    ///
    /// Trace: SPEC-TASK-001, SPEC-TASK-002, SPEC-TASK-003, SPEC-TASK-005
    pub fn on_timer(&self, now: impl Fn() -> u32, after_tick: impl FnOnce(&mut InverterApp<P>)) {
        let entered = now();
        self.lock(|s| {
            if let Some(app) = s.app.as_mut() {
                s.meter.enter(entered, self.period_count);
                app.tick(self.dt_s);
                after_tick(app);
                let exec = now().wrapping_sub(entered);
                s.meter.exec_max = s.meter.exec_max.max(exec);
            }
        });
    }

    /// アプリケーションを割り込み禁止区間の中で使う（登録するまでは `None`）
    ///
    /// 指令（`start` など）と状態の読み出しに使う。複数の値を 1 回の呼び出しで読めば、同じ制御周期の値になる。
    /// 割り込みを待たせるので、`f` の中で時間の掛かる処理をしないこと。
    ///
    /// # Panics
    ///
    /// `f` の中から、同じ `ControlTask` の関数を呼んだとき。
    ///
    /// Trace: SPEC-TASK-003, SPEC-TASK-005
    pub fn with<R>(&self, f: impl FnOnce(&mut InverterApp<P>) -> R) -> Option<R> {
        self.lock(|s| s.app.as_mut().map(f))
    }

    /// 制御周期の計測結果（割り込みの間隔を 1 回も計測していなければ `None`）
    ///
    /// Trace: SPEC-TASK-002, SPEC-TASK-003
    pub fn timing(&self) -> Option<ControlTiming> {
        self.lock(|s| s.meter.result())
    }

    /// 制御周期の計測をやり直す（次の割り込みから数え始める）
    ///
    /// Trace: SPEC-TASK-002, SPEC-TASK-003
    pub fn reset_timing(&self) {
        self.lock(|s| s.meter = TimingMeter::new());
    }
}

#[cfg(test)]
mod tests {
    //! 制御周期の割り込み処理と共有データの保護のコンポーネントテスト（UT-TASK-01〜07）
    //!
    //! - UT-TASK-01〜06: カウンタを `Cell` に差し替え、時刻をテストから決める
    //! - UT-TASK-07: タイマ割り込み・PWM の更新割り込み・メイン処理をスレッドで代用する
    //! - 割り込み禁止は、`critical-section` の `std` 実装（全スレッド共通の再入できるロック）で代用する。
    //!   本物の割り込みは起きない。実機での割り込みとジッタは #43 で確認する
    //! - 共通の前提: 4.0 V/Hz、200 V、50 Hz/s、15 A、制御周期 0.01 s = 1000 カウント

    use super::*;
    use crate::{ControlConfig, InverterState};
    use core::cell::Cell;
    use inv_hal::HalInverter;
    use inv_middleware::inverter_io::InverterIo;
    use std::sync::atomic::{AtomicBool, Ordering};

    /// 制御周期 [カウント]
    const PERIOD: u32 = 1000;

    /// 実機の HALと同じく、電圧と周波数を別々に受け取る HAL の Fake
    #[derive(Debug, Default)]
    struct FakeHal {
        /// `read_current_a()` が返す電流 [A]
        current_a: f64,
        /// 電圧の指令 [V]
        voltage_v: f64,
        /// 周波数の指令 [Hz]（`after_tick` で渡す）
        freq_hz: f64,
        /// `set_pwm_voltage` の呼び出し回数
        pwm_calls: usize,
    }

    impl HalInverter for FakeHal {
        fn set_pwm_voltage(&mut self, voltage_v: f64) {
            self.voltage_v = voltage_v;
            self.pwm_calls += 1;
        }
        fn read_current_a(&self) -> f64 {
            self.current_a
        }
        fn gate_shutdown(&mut self) {
            self.voltage_v = 0.0;
        }
        fn poll_hw_trip(&mut self) -> bool {
            false
        }
    }

    /// 標準パラメータのアプリケーション
    fn app() -> InverterApp<InverterIo<FakeHal>> {
        InverterApp::new(
            InverterIo::new(FakeHal::default()),
            ControlConfig {
                v_per_hz: 4.0,
                max_voltage_v: 200.0,
                accel_rate_hz_s: 50.0,
                oc_threshold_a: 15.0,
            },
        )
    }

    /// アプリケーションを登録した制御タスク
    fn task() -> ControlTask<InverterIo<FakeHal>> {
        let t = ControlTask::new(0.01, PERIOD);
        assert!(t.install(app()).is_none());
        t
    }

    /// `at` に割り込みを起こし、処理に `exec` カウント掛かったことにする
    fn interrupt(t: &ControlTask<InverterIo<FakeHal>>, at: u32, exec: u32) {
        let count = Cell::new(at);
        t.on_timer(
            || count.get(),
            |app| {
                let freq_hz = app.freq_hz();
                app.io_mut().hal_mut().freq_hz = freq_hz;
                count.set(at.wrapping_add(exec));
            },
        );
    }

    /// 電圧が V/f の式（4 V/Hz、上限 200 V）に合うか
    fn is_consistent(voltage_v: f64, freq_hz: f64) -> bool {
        (voltage_v - (freq_hz * 4.0).min(200.0)).abs() < 1e-9
    }

    /// UT-TASK-01 割り込み 1 回で制御周期の処理を 1 回行う
    ///
    /// - **目的**: 割り込みの回数と制御周期の回数が一致し、周波数が同じ周期のうちに HAL の実装へ渡ることを確認する。
    /// - **技法**: 正常系
    /// - **手順**:
    ///   1. 50 Hz の運転指令を出す
    ///   2. 割り込みを 3 回起こす
    ///   3. 電流を 20 A にして割り込みを `OC_TRIP_COUNT`（3）回起こす
    /// - **期待値**:
    ///   - 手順 1: `Stop` のまま、PWM の指令 0 回
    ///   - 手順 2: `Run`、1.5 Hz・6 V、PWM の指令 3 回、HAL の実装の周波数 1.5 Hz
    ///   - 手順 3: `Fault`、HAL の実装の電圧 0 V
    /// - **Verifies**: SPEC-TASK-001
    #[test]
    fn one_interrupt_runs_one_tick() {
        let t = task();
        t.with(|a| a.start(50.0));
        t.with(|a| {
            assert_eq!(a.state(), InverterState::Stop);
            assert_eq!(a.io().hal().pwm_calls, 0);
        });
        for i in 0..3 {
            interrupt(&t, i * PERIOD, 0);
        }
        let checked = t.with(|a| {
            assert_eq!(a.state(), InverterState::Run);
            assert!((a.freq_hz() - 1.5).abs() < 1e-9);
            assert!((a.voltage_v() - 6.0).abs() < 1e-9);
            assert!((a.io().hal().freq_hz - 1.5).abs() < 1e-9);
            assert_eq!(a.io().hal().pwm_calls, 3);
        });
        assert!(checked.is_some());

        t.with(|a| a.io_mut().hal_mut().current_a = 20.0);
        for i in 3..3 + crate::OC_TRIP_COUNT {
            interrupt(&t, i * PERIOD, 0);
        }
        let fault = t.with(|a| (a.state(), a.io().hal().voltage_v));
        assert_eq!(fault, Some((InverterState::Fault, 0.0)));
    }

    /// UT-TASK-02 アプリケーションを登録するまでは何もしない
    ///
    /// - **目的**: 周辺回路の準備より先に割り込みが起きても、安全であることを確認する。
    /// - **技法**: 異常系（順序の逆転）
    /// - **手順**:
    ///   1. 登録する前に割り込みを 2 回起こし、`with` を呼ぶ
    ///   2. 登録してから割り込みを 1 回起こす
    ///   3. もう一度登録する
    /// - **期待値**:
    ///   - 手順 1: `with` は `None` を返し、計測結果もない
    ///   - 手順 2: 登録する前の割り込みからの間隔は数えない
    ///   - 手順 3: 前のアプリケーションが返る
    /// - **Verifies**: SPEC-TASK-005
    #[test]
    fn does_nothing_until_installed() {
        let t: ControlTask<InverterIo<FakeHal>> = ControlTask::new(0.01, PERIOD);
        interrupt(&t, 0, 0);
        interrupt(&t, PERIOD, 0);
        assert_eq!(t.with(InverterApp::stop), None);
        assert_eq!(t.timing(), None);

        assert!(t.install(app()).is_none());
        interrupt(&t, 9000, 0);
        assert_eq!(t.timing(), None);
        assert_eq!(t.with(|a| a.state()), Some(InverterState::Stop));
        assert!(t.install(app()).is_some());
    }

    /// UT-TASK-03 割り込みの間隔のずれと処理時間を計測する
    ///
    /// - **目的**: 早い側・遅い側のどちらのずれも、最大のジッタとして残ることを確認する。
    /// - **技法**: 同値分割（周期どおり・遅い・早い）
    /// - **手順**:
    ///   1. 1 回目の割り込みを起こす（処理時間 40）
    ///   2. 間隔 1000・1030・950・1000 カウントで割り込みを起こす（処理時間 40）
    ///   3. 間隔 1000 で割り込みを起こす（処理時間 25）
    /// - **期待値**:
    ///   - 手順 1: 計測結果はまだない
    ///   - 手順 3: 間隔は最小 950・最大 1030、ジッタ 50、処理時間の最大 40
    /// - **Verifies**: SPEC-TASK-002
    #[test]
    fn measures_jitter_and_execution_time() {
        let t = task();
        let mut at = 500;
        interrupt(&t, at, 40);
        assert_eq!(t.timing(), None);
        for (interval, exec) in [(1000, 40), (1030, 40), (950, 40), (1000, 40), (1000, 25)] {
            at += interval;
            interrupt(&t, at, exec);
        }
        assert_eq!(
            t.timing(),
            Some(ControlTiming {
                interval_min: 950,
                interval_max: 1030,
                deviation_max: 50,
                exec_max: 40,
            })
        );
    }

    /// UT-TASK-04 カウンタが一周しても正しく計測する
    ///
    /// - **目的**: 170 MHz の 32 ビットカウンタは約 25 秒で一周するので、その瞬間に大きなジッタと誤らないことを確認する。
    /// - **技法**: 境界値分析
    /// - **手順**:
    ///   1. カウンタが一周する 400 カウント前と、その 1000 カウント後に割り込みを起こす（1 回目は処理中に一周する）
    /// - **期待値**:
    ///   - 間隔は最小・最大とも 1000、ジッタ 0、処理時間 500
    /// - **Verifies**: SPEC-TASK-002
    #[test]
    fn counter_wraps_around() {
        let t = task();
        interrupt(&t, 0_u32.wrapping_sub(400), 500);
        interrupt(&t, 600, 500);
        assert_eq!(
            t.timing(),
            Some(ControlTiming {
                interval_min: 1000,
                interval_max: 1000,
                deviation_max: 0,
                exec_max: 500,
            })
        );
    }

    /// UT-TASK-05 計測をやり直せる
    ///
    /// - **目的**: 起動直後の乱れを除いて計測でき、やり直す前の割り込みとの間隔を数えないことを確認する。
    /// - **技法**: 正常系
    /// - **手順**:
    ///   1. 間隔 5000 で割り込みを起こしてから、計測をやり直す
    ///   2. さらに 7000 カウント後と、その 1010 カウント後に割り込みを起こす
    /// - **期待値**:
    ///   - 手順 1: 計測結果はまだない
    ///   - 手順 2: 間隔は最小・最大とも 1010、ジッタ 10、処理時間 3
    /// - **Verifies**: SPEC-TASK-002
    #[test]
    fn timing_can_be_reset() {
        let t = task();
        interrupt(&t, 0, 90);
        interrupt(&t, 5000, 90);
        t.reset_timing();
        assert_eq!(t.timing(), None);
        interrupt(&t, 12000, 3);
        assert_eq!(t.timing(), None);
        interrupt(&t, 13010, 3);
        assert_eq!(
            t.timing(),
            Some(ControlTiming {
                interval_min: 1010,
                interval_max: 1010,
                deviation_max: 10,
                exec_max: 3,
            })
        );
    }

    /// UT-TASK-06 割り込み禁止区間の中から呼んでも、禁止区間は続く
    ///
    /// - **目的**: 呼ぶ前から割り込みが禁止されていた場合に、途中で許可してしまわないことを確認する。
    /// - **技法**: 並行実行（禁止区間の中から呼び、別のスレッドが入り込めないことを見る）
    /// - **手順**:
    ///   1. 割り込み禁止区間の中で別のスレッドを起動し、そのスレッドも禁止区間に入ろうとする
    ///   2. 最初の禁止区間の中から `with`・`timing`・`on_timer` を呼び、20 ms 待つ
    /// - **期待値**:
    ///   - 手順 2 の間、別のスレッドは禁止区間に入れない
    /// - **Verifies**: SPEC-TASK-004
    #[test]
    fn keeps_outer_critical_section() {
        let t = task();
        let entered = AtomicBool::new(false);
        std::thread::scope(|scope| {
            critical_section::with(|_| {
                scope.spawn(|| critical_section::with(|_| entered.store(true, Ordering::SeqCst)));
                t.with(|a| a.start(50.0));
                assert_eq!(t.timing(), None);
                interrupt(&t, 0, 0);
                std::thread::sleep(std::time::Duration::from_millis(20));
                assert!(!entered.load(Ordering::SeqCst));
            });
        });
        assert!(entered.load(Ordering::SeqCst));
    }

    /// UT-TASK-07 割り込みとメイン処理が同時に動いても、途中の状態を読まない
    ///
    /// - **目的**: 電圧と周波数の組が、いつも同じ制御周期のものであることを確認する。
    ///   排他されていない読み書きがないことは、`unsafe` を使わずに `static` に置けることから、コンパイラが保証する。
    /// - **技法**: 並行実行
    /// - **前提**: 割り込みはスレッドで代用する
    /// - **手順**:
    ///   1. 制御周期の処理を 20000 回、別のスレッドで続けて行う
    ///   2. その間、PWM の更新割り込みの代わりのスレッドで、HAL の実装に渡った電圧と周波数を読む
    ///   3. その間、メイン処理から運転・停止・状態と計測結果の読み出し・計測のやり直しを繰り返す
    /// - **期待値**:
    ///   - 読んだ値は、いつも 電圧 = 周波数 × 4 V/Hz（上限 200 V）を満たす
    /// - **Verifies**: SPEC-TASK-003
    #[test]
    fn concurrent_access_is_consistent() {
        static TASK: ControlTask<InverterIo<FakeHal>> = ControlTask::new(0.01, PERIOD);
        TASK.install(app());
        let done = AtomicBool::new(false);
        std::thread::scope(|scope| {
            scope.spawn(|| {
                for i in 0..20_000_u32 {
                    interrupt(&TASK, i * PERIOD, 1);
                }
                done.store(true, Ordering::SeqCst);
            });
            scope.spawn(|| {
                while !done.load(Ordering::SeqCst) {
                    let cmd = TASK.with(|a| (a.io().hal().voltage_v, a.io().hal().freq_hz));
                    assert!(cmd.is_some_and(|(v, f)| is_consistent(v, f)), "{cmd:?}");
                }
            });
            while !done.load(Ordering::SeqCst) {
                TASK.with(|a| a.start(60.0));
                let status = TASK.with(|a| (a.voltage_v(), a.freq_hz()));
                assert!(
                    status.is_some_and(|(v, f)| is_consistent(v, f)),
                    "{status:?}"
                );
                TASK.timing();
                TASK.with(InverterApp::stop);
                TASK.reset_timing();
            }
        });
    }
}
