"""TOPPERS/ASP3 の周期タスクの計測結果（UART の記録）を調べる Robot Framework のキーワード."""

from __future__ import annotations

import re
from pathlib import Path

CYCLES_PER_US = 170
TIMING = re.compile(
    r"# task=(?P<task>\w+) count=(?P<count>\d+) lost=(?P<lost>\d+) "
    r"interval_min=(?P<interval_min>\d+) interval_max=(?P<interval_max>\d+) "
    r"exec_max=(?P<exec_max>\d+) cycles"
)


class Asp3Log:
    """UART の記録ファイルを読む."""

    ROBOT_LIBRARY_SCOPE = "TEST"

    def __init__(self) -> None:
        """記録ファイルを決めずに作る."""
        self._path = Path()

    def open_asp3_log(self, path: str) -> None:
        """記録ファイルを決める（読むのは各キーワードの中）."""
        self._path = Path(path)

    def _last(self, task: str) -> dict[str, int]:
        text = self._path.read_text(encoding="utf-8")
        found = [m for m in TIMING.finditer(text) if m["task"] == task]
        if not found:
            raise AssertionError(f"no timing of {task}: {text[-300:]!r}")
        return {k: int(v) for k, v in found[-1].groupdict().items() if k != "task"}

    def period_should_be(
        self, task: str, period_us: str, tolerance_us: str, min_count: str
    ) -> None:
        """最後の計測結果で、起動の間隔の最小と最大が許容範囲にあり、抜けがない."""
        t = self._last(task)
        low = (int(period_us) - int(tolerance_us)) * CYCLES_PER_US
        high = (int(period_us) + int(tolerance_us)) * CYCLES_PER_US
        if not (low <= t["interval_min"] <= t["interval_max"] <= high):
            raise AssertionError(f"{task}: {t}, expected {low}..{high} cycles")
        if t["lost"] != 0 or t["count"] < int(min_count):
            raise AssertionError(f"{task}: {t}, expected no loss and count >= {min_count}")

    def execution_should_be_at_least(self, task: str, time_us: str) -> None:
        """最後の計測結果で、処理時間の最大が指定した時間以上である."""
        t = self._last(task)
        if t["exec_max"] < int(time_us) * CYCLES_PER_US:
            raise AssertionError(f"{task}: {t}, expected exec_max >= {time_us} us")

    def task_should_lose_activations(self, task: str) -> None:
        """最後の計測結果で、起動できなかった回数が 1 以上である."""
        t = self._last(task)
        if t["lost"] < 1:
            raise AssertionError(f"{task}: {t}, expected lost >= 1")

    def log_should_contain(self, text: str) -> None:
        """記録に、指定した文字列がある."""
        if text not in self._path.read_text(encoding="utf-8"):
            raise AssertionError(f"log does not contain {text!r}")

    def log_should_not_contain(self, text: str) -> None:
        """記録に、指定した文字列がない."""
        if text in self._path.read_text(encoding="utf-8"):
            raise AssertionError(f"log contains {text!r}")
