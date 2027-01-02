"""トリガの条件と検出（SPEC-TOOL-005、SPEC-TOOL-037）. GUI に依存しない.

オシロスコープと同じように、信号・向き・値で波形を止めるきっかけを決める。
"""

from __future__ import annotations

from collections.abc import Sequence
from dataclasses import dataclass
from enum import Enum

from waveform_viewer.samples import Sample


class TriggerSource(Enum):
    """トリガをかける信号（値は :class:`~waveform_viewer.samples.Sample` の属性の名前。FAULT は状態の変化）."""

    FAULT = "fault"  #: 状態が FAULT に変わったとき
    FREQ = "freq_hz"  #: 出力周波数
    VOLTAGE = "voltage_v"  #: 出力電圧
    CURRENT = "current_a"  #: 出力電流


class Slope(Enum):
    """値を横切る向き."""

    RISING = "rising"  #: 下から上へ
    FALLING = "falling"  #: 上から下へ


@dataclass(frozen=True, slots=True)
class TriggerCondition:
    """トリガの条件（標準は、FAULT への遷移）."""

    source: TriggerSource = TriggerSource.FAULT  #: 信号
    slope: Slope = Slope.RISING  #: 向き（FAULT では使わない）
    level: float = 0.0  #: 値（FAULT では使わない）

    def met(self, before: Sample, now: Sample) -> bool:
        """続いた 2 つのサンプルの間で、条件を満たしたかを返す.

        Args:
            before: 前のサンプル
            now: 今のサンプル

        """
        if self.source is TriggerSource.FAULT:
            return now.state == "FAULT" and before.state != "FAULT"
        a, b = getattr(before, self.source.value), getattr(now, self.source.value)
        if self.slope is Slope.RISING:
            return bool(a < self.level <= b)
        return bool(a > self.level >= b)


# @trace SPEC-TOOL-005 SPEC-TOOL-037
class TriggerDetector:
    """条件を満たした瞬間を見つける."""

    def __init__(self, condition: TriggerCondition | None = None) -> None:
        """前のサンプルを持たずに始める.

        Args:
            condition: 条件（None なら FAULT への遷移）

        """
        self.condition = condition or TriggerCondition()  #: 条件（途中で変えてよい）
        self._before: Sample | None = None

    def feed(self, samples: Sequence[Sample]) -> float | None:
        """新しく届いたサンプルを順に調べる.

        Args:
            samples: 前回の呼び出しの後に届いたサンプル（古い順）

        Returns:
            条件を満たした最初のサンプルの時刻。なければ None

        """
        hit = None
        for s in samples:
            if hit is None and self._before is not None and self.condition.met(self._before, s):
                hit = s.time_s
            self._before = s
        return hit
