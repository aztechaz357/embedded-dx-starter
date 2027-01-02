"""波形の計算（GUI に依存しない部分）: 途切れの扱い・縦軸の合わせ方・カーソルの間の値（SPEC-TOOL-036、039、040）."""

from __future__ import annotations

from collections.abc import Iterable
from dataclasses import dataclass
from enum import Enum

import numpy as np

#: これより長く間が空いたら、途切れとみなす（サンプルの周期の倍数）
GAP_PERIODS = 10.0
#: 間隔の広い記録を途切れとみなさないための、間隔の中央値の倍数
GAP_MEDIANS = 5.0
#: 縦軸の端と波形の間に空ける割合
FIT_MARGIN = 0.05


# @trace SPEC-TOOL-036
def gap_indexes(time_s: np.ndarray, period_s: float) -> np.ndarray:
    """観測を止めていた途切れの位置を返す.

    Args:
        time_s: 時刻 [s]（古い順）
        period_s: サンプルの周期 [s]

    Returns:
        途切れの後の、最初のサンプルの番号

    """
    if len(time_s) < 2:
        return np.empty(0, dtype=int)
    steps = np.diff(time_s)
    limit = max(GAP_PERIODS * period_s, GAP_MEDIANS * float(np.median(steps)))
    return np.flatnonzero(steps > limit) + 1


# @trace SPEC-TOOL-036
def break_gaps(
    time_s: np.ndarray, values: np.ndarray, period_s: float
) -> tuple[np.ndarray, np.ndarray]:
    """途切れに NaN の行を入れ、前後を線で結ばないようにする.

    Args:
        time_s: 時刻 [s]
        values: 値（行: 時刻、列: 信号）
        period_s: サンプルの周期 [s]

    Returns:
        時刻と値（途切れがなければ、渡したもののまま）

    """
    at = gap_indexes(time_s, period_s)
    if not len(at):
        return time_s, values
    middle = (time_s[at - 1] + time_s[at]) / 2
    return np.insert(time_s, at, middle), np.insert(values, at, np.nan, axis=0)


class VerticalFit(Enum):
    """縦軸の合わせ方."""

    DATA = "data"  #: 波形の最小から最大まで
    SYMMETRIC = "symmetric"  #: 0 を中心に、上下を同じ幅にする
    THRESHOLD = "threshold"  #: 波形に加えて、過電流しきい値も入れる


# @trace SPEC-TOOL-039
def fit_range(
    curves: Iterable[tuple[np.ndarray, np.ndarray]],
    x_range: tuple[float, float],
    fit: VerticalFit,
    threshold: float | None = None,
) -> tuple[float, float] | None:
    """見えている波形がちょうど収まる縦軸の範囲を返す.

    Args:
        curves: 線ごとの時刻と値
        x_range: 見えている時間の範囲 [s]
        fit: 合わせ方
        threshold: しきい値（正と負の両方を入れる。電流でないグラフでは None）

    Returns:
        縦軸の範囲。見えている値がなければ None

    """
    lo, hi = np.inf, -np.inf
    for time_s, values in curves:
        seen = values[(time_s >= x_range[0]) & (time_s <= x_range[1])]
        seen = seen[np.isfinite(seen)]
        if len(seen):
            lo, hi = min(lo, float(seen.min())), max(hi, float(seen.max()))
    if lo > hi:
        return None
    if fit is VerticalFit.THRESHOLD and threshold is not None:
        lo, hi = min(lo, -threshold), max(hi, threshold)
    if fit is VerticalFit.SYMMETRIC:
        hi = max(abs(lo), abs(hi))
        lo = -hi
    span = hi - lo
    margin = span * FIT_MARGIN if span > 0 else max(abs(hi) * FIT_MARGIN, 0.5)
    return lo - margin, hi + margin


@dataclass(frozen=True, slots=True)
class Measurement:
    """2 本のカーソルで測った、1 つの信号の値（測れない値は NaN）."""

    at_a: float  #: カーソル A の値
    at_b: float  #: カーソル B の値
    minimum: float  #: 間の最小
    maximum: float  #: 間の最大
    mean: float  #: 間の平均
    rms: float  #: 間の実効値

    @property
    def difference(self) -> float:
        """B の値 − A の値."""
        return self.at_b - self.at_a

    @property
    def peak_to_peak(self) -> float:
        """最大 − 最小."""
        return self.maximum - self.minimum


# @trace SPEC-TOOL-040
def measure(time_s: np.ndarray, values: np.ndarray, a: float, b: float) -> Measurement:
    """カーソルの位置の値と、2 本の間の計算値を返す.

    Args:
        time_s: 時刻 [s]（古い順）
        values: 値
        a: カーソル A の時刻 [s]
        b: カーソル B の時刻 [s]（A より前でもよい）

    Returns:
        測った値。カーソルの位置の値は、最も近いサンプルの値。波形の外では NaN

    """
    nan = float("nan")
    valid = np.isfinite(values)
    time_s, values = time_s[valid], values[valid]

    def value_at(t: float) -> float:
        if not len(time_s) or t < time_s[0] - 1e-9 or t > time_s[-1] + 1e-9:
            return nan
        return float(values[int(np.argmin(np.abs(time_s - t)))])

    lo, hi = min(a, b), max(a, b)
    inside = values[(time_s >= lo - 1e-9) & (time_s <= hi + 1e-9)]
    if not len(inside):
        return Measurement(value_at(a), value_at(b), nan, nan, nan, nan)
    return Measurement(
        value_at(a),
        value_at(b),
        float(inside.min()),
        float(inside.max()),
        float(inside.mean()),
        float(np.sqrt(np.mean(inside**2))),
    )
