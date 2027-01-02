//! Monitor: 観測できる信号の一覧から、名前で選んだ信号を読む（C 言語版 `app_main/monitor.c` と同じ動き）
//!
//! 信号（ディジタル信号・アナログ信号・変数）の一覧は、値を読む先の型が [`Monitored::SIGNALS`] として持つ。
//! 値をどこへ送るかは、使う側（[`crate::watch`]）が決める。ここでは文字を出さない。

/// 同時に選べる信号の数
pub const MONITOR_MAX: usize = 32;

/// 信号の種類
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Kind {
    /// ディジタル信号（0 か 1）
    Digital,
    /// アナログ信号（連続して変わる物理量）
    Analog,
    /// 変数（ソフトウェアが計算に使う値）
    Variable,
}

impl Kind {
    /// 指令の返事に書く名前
    ///
    /// Trace: SPEC-PARAM-006
    pub const fn as_str(self) -> &'static str {
        match self {
            Self::Digital => "digital",
            Self::Analog => "analog",
            Self::Variable => "variable",
        }
    }
}

/// 観測できる信号 1 つ
pub struct Signal<T> {
    /// 名前（選ぶときに使う）
    pub name: &'static str,
    /// 単位（なければ "-"）
    pub unit: &'static str,
    /// 種類
    pub kind: Kind,
    /// 今の値を読む関数
    read: fn(&T) -> f64,
}

impl<T> Signal<T> {
    /// ディジタル信号を作る（単位はない）
    pub const fn digital(name: &'static str, read: fn(&T) -> f64) -> Self {
        Self {
            name,
            unit: "-",
            kind: Kind::Digital,
            read,
        }
    }

    /// アナログ信号を作る
    pub const fn analog(name: &'static str, unit: &'static str, read: fn(&T) -> f64) -> Self {
        Self {
            name,
            unit,
            kind: Kind::Analog,
            read,
        }
    }

    /// 変数を作る
    pub const fn variable(name: &'static str, unit: &'static str, read: fn(&T) -> f64) -> Self {
        Self {
            name,
            unit,
            kind: Kind::Variable,
            read,
        }
    }
}

/// 信号を観測できるもの
pub trait Monitored: Sized + 'static {
    /// 信号の一覧（足すときは、ここに 1 行足す）
    const SIGNALS: &'static [Signal<Self>];
}

/// 信号を選べない理由
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum SelectError<'a> {
    /// 知らない名前
    Unknown(&'a str),
    /// 同じ名前が 2 回ある
    Duplicate(&'a str),
    /// 同時に選べる数を超えた
    TooMany,
}

/// 選んだ信号（始めは何も選んでいない）
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Monitor {
    /// 同時に選べる数
    limit: usize,
    /// 選んだ信号の、一覧の中の位置（選んだ順）
    index: Vec<usize>,
}

impl Default for Monitor {
    fn default() -> Self {
        Self::new(MONITOR_MAX)
    }
}

impl Monitor {
    /// 同時に選べる数を決めて作る（[`MONITOR_MAX`] を超えたら [`MONITOR_MAX`] にする）
    pub fn new(limit: usize) -> Self {
        Self {
            limit: limit.min(MONITOR_MAX),
            index: Vec::new(),
        }
    }

    /// 同時に選べる数
    pub const fn limit(&self) -> usize {
        self.limit
    }

    /// 何も選んでいないか
    pub const fn is_empty(&self) -> bool {
        self.index.is_empty()
    }

    /// 名前の一覧（コンマ区切り、空白なし）で信号を選ぶ
    ///
    /// # Errors
    /// 選べないとき、理由を返す。前の選択は変えない。
    ///
    /// Trace: SPEC-PARAM-007
    pub fn select<'a, T: Monitored>(&mut self, names: &'a str) -> Result<(), SelectError<'a>> {
        let mut index = Vec::new();
        for name in names.split(',') {
            let i = T::SIGNALS
                .iter()
                .position(|s| s.name == name)
                .ok_or(SelectError::Unknown(name))?;
            if index.contains(&i) {
                return Err(SelectError::Duplicate(name));
            }
            if index.len() == self.limit {
                return Err(SelectError::TooMany);
            }
            index.push(i);
        }
        self.index = index;
        Ok(())
    }

    /// 選択をやめる
    ///
    /// Trace: SPEC-PARAM-007
    pub fn clear(&mut self) {
        self.index.clear();
    }

    /// 選んだ信号の今の値を、選んだ順に読む
    ///
    /// Trace: SPEC-PARAM-007
    pub fn values<'a, T: Monitored>(&'a self, source: &'a T) -> impl Iterator<Item = f64> + 'a {
        self.index
            .iter()
            .filter_map(|&i| T::SIGNALS.get(i))
            .map(move |s| (s.read)(source))
    }
}

#[cfg(test)]
mod tests {
    //! Monitor のコンポーネントテスト（UT-MON-01〜03、C 言語版 `tests/component/test_monitor.cpp` と同じケース）

    use super::*;

    /// 値を読む先
    struct Source {
        /// ディジタル信号
        gate: bool,
        /// アナログ信号
        volt: f64,
        /// 変数
        count: u32,
    }

    impl Monitored for Source {
        const SIGNALS: &'static [Signal<Self>] = &[
            Signal::digital("gate", |s| f64::from(u8::from(s.gate))),
            Signal::analog("volt", "V", |s| s.volt),
            Signal::variable("count", "回", |s| f64::from(s.count)),
        ];
    }

    /// テスト用の値
    const SOURCE: Source = Source {
        gate: true,
        volt: 1.5,
        count: 7,
    };

    /// 選んだ信号の値
    fn read(m: &Monitor, source: &Source) -> Vec<f64> {
        m.values(source).collect()
    }

    /// UT-MON-01 選んだ信号の、そのときの値を、選んだ順に読む
    ///
    /// - **目的**: 種類の違う信号を同じ方法で選べ、読むたびに新しい値になることを確認する。
    /// - **技法**: 同値分割（信号の種類）、状態遷移テスト（なし → 選ぶ → 選び直す → やめる）
    /// - **手順**:
    ///   1. 作った直後の、選んだ数を調べる
    ///   2. count,gate を選んで読み、元の値を変えてもう一度読む
    ///   3. volt に選び直して読む
    ///   4. 選択をやめる
    /// - **期待値**:
    ///   - 手順 1・4: 0 個
    ///   - 手順 2: 7・1、続けて 8・0
    ///   - 手順 3: 1 個で、1.5
    /// - **Verifies**: SPEC-PARAM-006, SPEC-PARAM-007
    #[test]
    fn reads_selected_signals_in_order() {
        let mut source = SOURCE;
        let mut m = Monitor::new(2);
        assert!(m.is_empty() && read(&m, &source).is_empty());
        assert_eq!(m.select::<Source>("count,gate"), Ok(()));
        assert_eq!(read(&m, &source), [7.0, 1.0]);
        source.count = 8;
        source.gate = false;
        assert_eq!(read(&m, &source), [8.0, 0.0]);

        assert_eq!(m.select::<Source>("volt"), Ok(()));
        assert_eq!(read(&m, &source), [1.5]);
        m.clear();
        assert!(m.is_empty());
    }

    /// UT-MON-02 選べない指定は、理由と名前を返し、前の選択を変えない
    ///
    /// - **目的**: 誤った指定や多すぎる指定で、見ている信号が途切れないことを確認する。
    /// - **技法**: 同値分割（断る理由ごと）、境界値分析（上限の 2 個と、次の 3 個。登録できる上限を超えた指定）
    /// - **手順**:
    ///   1. volt を選ぶ
    ///   2. 知らない名前・名前の一部・空の名前・重複・3 個を指定する
    ///   3. 上限を `MONITOR_MAX` + 1 にして作る
    /// - **期待値**:
    ///   - 手順 2: 断った理由と名前が返り、volt を選んだまま
    ///   - 手順 3: 上限は `MONITOR_MAX` になる
    /// - **Verifies**: SPEC-PARAM-007
    #[test]
    fn rejects_and_keeps_selection() {
        let mut m = Monitor::new(2);
        assert_eq!(m.select::<Source>("volt"), Ok(()));
        for (names, why) in [
            ("gate,speed", SelectError::Unknown("speed")),
            ("gat", SelectError::Unknown("gat")),
            ("gate,", SelectError::Unknown("")),
            ("", SelectError::Unknown("")),
            ("gate,gate", SelectError::Duplicate("gate")),
            ("gate,volt,count", SelectError::TooMany),
        ] {
            assert_eq!(m.select::<Source>(names), Err(why), "{names}");
            assert_eq!(read(&m, &SOURCE), [1.5], "{names}");
        }
        assert_eq!(Monitor::new(MONITOR_MAX + 1).limit(), MONITOR_MAX);
    }

    /// UT-MON-03 信号の種類の名前
    ///
    /// - **目的**: 波形表示ツールが種類を見分ける名前が、種類ごとに決まっていることを確認する。
    /// - **技法**: 同値分割（3 つの種類）
    /// - **手順**:
    ///   1. 3 つの種類の名前を調べる
    /// - **期待値**:
    ///   - digital・analog・variable
    /// - **Verifies**: SPEC-PARAM-006
    #[test]
    fn kinds_have_names() {
        let names: Vec<&str> = Source::SIGNALS.iter().map(|s| s.kind.as_str()).collect();
        assert_eq!(names, ["digital", "analog", "variable"]);
    }
}
