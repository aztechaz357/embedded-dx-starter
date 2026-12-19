//! 動作中に変える設定値の検査（範囲・整数・`Stop` のときだけ。C 言語版 `control_param.c` と同じ判断）
//!
//! 変えてよい範囲は設定値ごとに決め（例: [`ControlConfig::param_range`](crate::ControlConfig::param_range)）、
//! 受け付けるかは [`ParamRange::check`] で同じように判断する。

/// 設定値を変えてよい範囲と条件
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct ParamRange {
    /// 最小（この値も受け付ける）
    pub min: f64,
    /// 最大（この値も受け付ける）
    pub max: f64,
    /// `true`: 整数だけ
    pub integer: bool,
    /// `true`: `Stop` のときだけ変えられる
    pub stop_only: bool,
}

/// 設定値の変更を断った理由
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum ParamError {
    /// `Stop` のときだけ変えられる値を、ほかの状態で変えようとした
    NotStopped,
    /// 範囲の外、または数でない（NaN）
    OutOfRange,
    /// 整数だけの値に、整数でない値を指定した
    NotInteger,
}

impl ParamRange {
    /// いつでも変えられる範囲
    pub const fn any_time(min: f64, max: f64) -> Self {
        Self {
            min,
            max,
            integer: false,
            stop_only: false,
        }
    }

    /// `Stop` のときだけ変えられる範囲
    pub const fn stop_only(min: f64, max: f64) -> Self {
        Self {
            min,
            max,
            integer: false,
            stop_only: true,
        }
    }

    /// 値を受け付けてよいかを判断する
    ///
    /// # Errors
    /// 受け付けないとき、理由を返す。
    ///
    /// Trace: SPEC-PARAM-002, SPEC-PARAM-003
    pub fn check(&self, value: f64, stopped: bool) -> Result<(), ParamError> {
        if self.stop_only && !stopped {
            return Err(ParamError::NotStopped);
        }
        // NaN はどの範囲にも入らない
        if !(self.min..=self.max).contains(&value) {
            return Err(ParamError::OutOfRange);
        }
        if self.integer && value > f64::from(to_count(value)) {
            return Err(ParamError::NotInteger);
        }
        Ok(())
    }
}

/// 0 以上の値を、小数点以下を切り捨てて回数にする
#[allow(clippy::cast_possible_truncation, clippy::cast_sign_loss)]
pub(crate) const fn to_count(value: f64) -> u32 {
    value as u32
}
