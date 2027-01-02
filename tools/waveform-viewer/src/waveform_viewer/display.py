"""表示の判断（GUI に依存しない部分）: 表示範囲・状態の帯・一時停止・トリガ（SPEC-TOOL-001〜005、036〜037）.

GUI（:mod:`waveform_viewer.gui`）は再描画のたびに :meth:`DisplayController.update` を呼び、
返された :class:`Frame` をそのまま描くだけにする。こうしておくと、表示の振る舞いを画面なしでテストできる。
"""

from __future__ import annotations

import math
from collections.abc import Sequence
from dataclasses import dataclass, replace
from enum import Enum

import numpy as np

from waveform_viewer.buffer import SampleBuffer
from waveform_viewer.measure import break_gaps, gap_indexes
from waveform_viewer.samples import Sample
from waveform_viewer.trigger import TriggerCondition, TriggerDetector

#: 受信するサンプルの周期 [s]（tool_sample_period_s、制御周期と同じ）
SAMPLE_PERIOD_S = 0.01
#: 再描画の周期 [s]（tool_redraw_period_s: 0.05 以下 = 20 fps 以上）
REDRAW_PERIOD_S = 0.05
#: 表示する時間幅の既定値と範囲 [s]（tool_display_window_s）
DEFAULT_WINDOW_S = 5.0
MIN_WINDOW_S = 1.0
MAX_WINDOW_S = 60.0
#: トリガの前後に表示する時間 [s]（tool_pre_trigger_s / tool_post_trigger_s）
PRE_TRIGGER_S = 1.0
POST_TRIGGER_S = 1.0
#: トリガの前後に表示する時間を変えられる範囲 [s]
MIN_TRIGGER_SPAN_S = 0.1
MAX_TRIGGER_SPAN_S = 30.0
#: 時間軸の目盛りの数（表示幅をこの数で割ったものが、1 目盛りの時間）
DIVISIONS = 10
#: 1 目盛りの時間の選択肢 [s]（オシロスコープと同じ 1-2-5 の並び。最後は表示幅の上限）
TIME_PER_DIV_S = (0.1, 0.2, 0.5, 1.0, 2.0, 5.0, 6.0)


class Mode(Enum):
    """表示のモード."""

    LIVE = "live"  #: 最新の時刻に合わせて流れる
    PAUSED = "paused"  #: 一時停止中（受信は続け、表示だけ止める。拡大・移動できる。全体の表示もこのモード）
    TRIGGERED = "triggered"  #: トリガで止めた（FAULT の前後を表示している）


@dataclass(frozen=True, slots=True)
class Series:
    """描画する 4 信号の配列（同じ長さ）."""

    time_s: np.ndarray  #: 時刻 [s]
    freq_hz: np.ndarray  #: 出力周波数 [Hz]
    voltage_v: np.ndarray  #: 出力電圧 [V]
    current_a: np.ndarray  #: 出力電流 [A]

    def __len__(self) -> int:
        """サンプルの数."""
        return len(self.time_s)


@dataclass(frozen=True, slots=True)
class Segment:
    """同じ状態が続いた区間（背景の帯 1 つ）."""

    start_s: float  #: 始まりの時刻 [s]
    end_s: float  #: 終わりの時刻 [s]（次の状態が始まる時刻）
    state: str  #: 状態（STOP / RUN / FAULT）


@dataclass(frozen=True, slots=True)
class Frame:
    """1 回の再描画で描く内容."""

    series: Series  #: 波形
    segments: list[Segment]  #: 状態の帯
    x_range: tuple[float, float] | None  #: 時間軸の範囲。None は利用者の拡大・移動をそのまま保つ
    mode: Mode  #: 表示のモード
    trigger_s: float | None  #: トリガの時刻（トリガで止めたとき）
    samples: tuple[Sample, ...] = ()  #: 描いたサンプル（CSV の保存用。SPEC-TOOL-011）


# @trace SPEC-TOOL-001
def to_series(samples: Sequence[Sample]) -> Series:
    """サンプルの列を、描画用の 4 つの配列にする.

    Args:
        samples: 古い順のサンプル

    Returns:
        4 信号の配列

    """
    n = len(samples)
    t = np.fromiter((s.time_s for s in samples), dtype=float, count=n)
    f = np.fromiter((s.freq_hz for s in samples), dtype=float, count=n)
    v = np.fromiter((s.voltage_v for s in samples), dtype=float, count=n)
    i = np.fromiter((s.current_a for s in samples), dtype=float, count=n)
    return Series(t, f, v, i)


# @trace SPEC-TOOL-001
def state_segments(
    samples: Sequence[Sample],
    period_s: float = SAMPLE_PERIOD_S,
    gaps: Sequence[int] | np.ndarray = (),
) -> list[Segment]:
    """同じ状態が続く区間に分ける（背景の帯にする）.

    各区間は、その状態の最初のサンプルの時刻から、次の状態の最初のサンプルの時刻まで。
    最後の区間と、観測を止める直前の区間は、最後のサンプルの時刻 + 1 周期まで。

    Args:
        samples: 古い順のサンプル
        period_s: サンプルの周期 [s]
        gaps: 観測を止めていた途切れの後の、最初のサンプルの番号

    Returns:
        区間のリスト（時刻の順）

    """
    segments: list[Segment] = []
    if not samples:
        return segments
    cuts = {int(i) for i in gaps}
    start = samples[0]
    for i, s in enumerate(samples[1:], start=1):
        if i in cuts:
            segments.append(Segment(start.time_s, samples[i - 1].time_s + period_s, start.state))
            start = s
        elif s.state != start.state:
            segments.append(Segment(start.time_s, s.time_s, start.state))
            start = s
    segments.append(Segment(start.time_s, samples[-1].time_s + period_s, start.state))
    return segments


# @trace SPEC-TOOL-036
def _drawn(samples: Sequence[Sample], period_s: float) -> tuple[Series, list[Segment]]:
    """描画用の配列と状態の帯を作る. 観測を止めていた間は、線も帯も切る."""
    s = to_series(samples)
    gaps = gap_indexes(s.time_s, period_s)
    segments = state_segments(samples, period_s, gaps)
    if len(gaps):
        rows = np.column_stack((s.freq_hz, s.voltage_v, s.current_a))
        t, rows = break_gaps(s.time_s, rows, period_s)
        s = Series(t, rows[:, 0], rows[:, 1], rows[:, 2])
    return s, segments


# @trace SPEC-TOOL-003 SPEC-TOOL-004 SPEC-TOOL-005 SPEC-TOOL-037
class DisplayController:
    """バッファから表示する内容を決める（モード・時間幅・トリガ）."""

    def __init__(
        self,
        buffer: SampleBuffer,
        window_s: float = DEFAULT_WINDOW_S,
        pre_trigger_s: float = PRE_TRIGGER_S,
        post_trigger_s: float = POST_TRIGGER_S,
        period_s: float = SAMPLE_PERIOD_S,
    ) -> None:
        """表示の初期状態（流れる表示・トリガ有効）を作る.

        Args:
            buffer: 取得スレッドが書き込むバッファ
            window_s: 表示する時間幅 [s]（1〜60 に丸める）
            pre_trigger_s: トリガより前に表示する時間 [s]
            post_trigger_s: トリガより後に表示する時間 [s]
            period_s: サンプルの周期 [s]

        """
        self.buffer = buffer
        self.pre_trigger_s = pre_trigger_s
        self.post_trigger_s = post_trigger_s
        self.period_s = period_s
        self.trigger_enabled = True  #: トリガの有効・無効（画面で切り替える）
        self.trigger_repeat = False  #: 止めた後も次のトリガを待ち、表示を新しくするか（繰り返し）
        self._window_s = DEFAULT_WINDOW_S
        self.window_s = window_s
        self._mode = Mode.LIVE
        self._seen_total = 0
        self._detector = TriggerDetector()
        self._pending_trigger: float | None = None
        self._frozen: Frame | None = None
        self._range_sent = False

    @property
    def mode(self) -> Mode:
        """今の表示のモード."""
        return self._mode

    @property
    def window_s(self) -> float:
        """表示する時間幅 [s]."""
        return self._window_s

    @window_s.setter
    def window_s(self, value: float) -> None:
        """表示する時間幅を変える（1〜60 s に丸める）."""
        self._window_s = min(max(float(value), MIN_WINDOW_S), MAX_WINDOW_S)

    @property
    def trigger_pending(self) -> bool:
        """トリガがかかり、後ろの時間分のサンプルを待っているか."""
        return self._pending_trigger is not None

    @property
    def trigger_condition(self) -> TriggerCondition:
        """トリガの条件."""
        return self._detector.condition

    @trigger_condition.setter
    def trigger_condition(self, value: TriggerCondition) -> None:
        """トリガの条件を変える（前の条件で待っていたトリガは取り消す）."""
        if value != self._detector.condition:
            self._detector.condition = value
            self._pending_trigger = None

    def pause(self) -> None:
        """表示を止める（受信は続ける）. 止めた時点の時間幅の波形を保持し、拡大・移動できるようにする."""
        if self._mode is Mode.LIVE:
            self._frozen = self._live_frame(Mode.PAUSED)
            self._mode = Mode.PAUSED
            self._range_sent = False

    def resume(self) -> None:
        """流れる表示に戻る（トリガで止めていた場合は、次のトリガを待つ）."""
        self._mode = Mode.LIVE
        self._frozen = None
        self._pending_trigger = None

    # @trace SPEC-TOOL-036 SPEC-TOOL-038
    def hold(self) -> None:
        """今の時間幅のまま止め、ためてあるデータ全体を持つ. 縮小や移動で、前の波形までさかのぼれる.

        流れる表示のときだけ働く（止めてある波形は変えない）。
        """
        if self._mode is Mode.LIVE:
            x_range = self._live_frame(Mode.PAUSED).x_range
            self.show_all()
            assert self._frozen is not None
            self._frozen = replace(self._frozen, x_range=x_range)

    def restart(self) -> None:
        """観測を始め直したときに、流れる表示に戻す. 止めていた間をまたいだトリガはかけない."""
        self._detector = TriggerDetector(self._detector.condition)
        self._seen_total = self.buffer.total
        self.resume()

    # @trace SPEC-TOOL-011
    def show_all(self) -> None:
        """バッファにあるサンプル全体を止めて表示する（読み込んだ記録の見直しや、全体の保存に使う）.

        モードは一時停止と同じ（受信は続け、拡大・移動できる）。``resume()`` で流れる表示に戻る。
        """
        samples = self.buffer.snapshot()
        lo = samples[0].time_s if samples else 0.0
        hi = samples[-1].time_s + self.period_s if samples else self.period_s
        self._frozen = Frame(
            *_drawn(samples, self.period_s),
            (lo, hi),
            Mode.PAUSED,
            None,
            tuple(samples),
        )
        self._mode = Mode.PAUSED
        self._pending_trigger = None
        self._range_sent = False

    # @trace SPEC-TOOL-011
    def reset(self) -> None:
        """バッファを入れ替えた（記録の読み込みなど）ときに、最初の状態（流れる表示・トリガ待ち）に戻す."""
        self._mode = Mode.LIVE
        self._seen_total = 0
        self._detector = TriggerDetector(self._detector.condition)
        self._pending_trigger = None
        self._frozen = None
        self._range_sent = False

    def finish(self) -> None:
        """取得元が終わったことを伝える. トリガの後ろの時間が足りなくても、届いた分で止める."""
        if self._pending_trigger is not None and self._armed:
            self._freeze_trigger(self._pending_trigger)

    def update(self) -> Frame:
        """新しく届いたサンプルを調べ、今描く内容を返す（再描画のたびに呼ぶ）.

        Returns:
            描く内容。止めているときは止めた時点の内容（時間軸の範囲は最初の 1 回だけ返す）

        """
        self._scan_new_samples()
        if self._armed and self._pending_trigger is not None:
            latest = self.buffer.snapshot(1)
            if latest and latest[0].time_s >= self._pending_trigger + self.post_trigger_s:
                self._freeze_trigger(self._pending_trigger)
        if self._mode is Mode.LIVE:
            return self._live_frame(Mode.LIVE)
        assert self._frozen is not None
        if self._range_sent:
            return replace(self._frozen, x_range=None)
        self._range_sent = True
        return self._frozen

    # ---- 内部 ----

    @property
    def _armed(self) -> bool:
        """トリガを受け付けるか（流れている間と、繰り返しでトリガで止めた後）."""
        return self._mode is Mode.LIVE or (self._mode is Mode.TRIGGERED and self.trigger_repeat)

    def _scan_new_samples(self) -> None:
        """前回から増えたサンプルをトリガの検出器に渡す."""
        total = self.buffer.total
        new = total - self._seen_total
        self._seen_total = total
        if new <= 0:
            return
        hit = self._detector.feed(self.buffer.snapshot(new))
        if (
            hit is not None
            and self.trigger_enabled
            and self._armed
            and self._pending_trigger is None
        ):
            self._pending_trigger = hit

    def _window_count(self, seconds: float) -> int:
        """Seconds 分のサンプル数（両端を含めるため +1）."""
        return int(math.ceil(seconds / self.period_s)) + 1

    def _live_frame(self, mode: Mode) -> Frame:
        """最新の時刻から時間幅分をさかのぼった内容."""
        samples = self.buffer.snapshot(self._window_count(self._window_s))
        latest = samples[-1].time_s if samples else 0.0
        start = latest - self._window_s
        samples = [s for s in samples if s.time_s >= start - 1e-9]
        return Frame(
            *_drawn(samples, self.period_s),
            (start, latest),
            mode,
            None,
            tuple(samples),
        )

    def _freeze_trigger(self, t_trig: float) -> None:
        """トリガの前後のサンプルで止める."""
        lo, hi = t_trig - self.pre_trigger_s, t_trig + self.post_trigger_s
        latest = self.buffer.snapshot(1)
        span = (latest[0].time_s - lo) if latest else self.pre_trigger_s + self.post_trigger_s
        count = self._window_count(max(span, 0.0)) + 1
        samples = [s for s in self.buffer.snapshot(count) if lo - 1e-9 <= s.time_s <= hi + 1e-9]
        self._frozen = Frame(
            *_drawn(samples, self.period_s),
            (lo, hi),
            Mode.TRIGGERED,
            t_trig,
            tuple(samples),
        )
        self._mode = Mode.TRIGGERED
        self._pending_trigger = None
        self._range_sent = False
