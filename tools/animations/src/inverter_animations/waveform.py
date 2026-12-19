"""sim_inv が出した CSV の読み込みと、時刻を指定した値の取り出し."""

from __future__ import annotations

import csv
from dataclasses import dataclass
from pathlib import Path

import numpy as np

#: tools/animations
TOOL_ROOT = Path(__file__).resolve().parents[2]
#: リポジトリのルート
REPO_ROOT = TOOL_ROOT.parents[1]
#: 記録した CSV の置き場所
DATA_DIR = TOOL_ROOT / "data"


@dataclass(frozen=True)
class Waveform:
    """1 回分のシミュレーション結果."""

    times: np.ndarray
    states: list[str]
    values: dict[str, np.ndarray]

    @property
    def end_s(self) -> float:
        """最後の行の時刻 [s]."""
        return float(self.times[-1])

    def column(self, name: str) -> np.ndarray:
        """列の値（全行）."""
        return self.values[name]

    def at(self, name: str, t: float) -> float:
        """時刻 t の値（行の間は直線でつなぐ。範囲の外は端の値）."""
        return float(np.interp(t, self.times, self.values[name]))

    def index_at(self, t: float) -> int:
        """時刻 t までに計算済みの、最後の行の番号."""
        # 10 ms 刻みの値は 2 進数で割り切れないので、わずかに余裕を持たせる
        i = int(np.searchsorted(self.times, t + 1e-9, side="right")) - 1
        return max(i, 0)

    def state_at(self, t: float) -> str:
        """時刻 t の状態（次の行まで前の状態が続く）."""
        return self.states[self.index_at(t)]

    def first_time(self, state: str) -> float:
        """その状態に初めてなった時刻 [s]."""
        if state not in self.states:
            raise ValueError(f"状態 {state} がない")
        return float(self.times[self.states.index(state)])


def load_csv(path: Path) -> Waveform:
    """sim_inv の CSV を読む.

    Raises:
        ValueError: データの行がない

    """
    with path.open(encoding="utf-8", newline="") as f:
        rows = list(csv.DictReader(f))
    if not rows:
        raise ValueError(f"データの行がない: {path}")
    numeric = [k for k in rows[0] if k != "state"]
    values = {k: np.array([float(r[k]) for r in rows]) for k in numeric}
    return Waveform(values["time_s"], [r["state"] for r in rows], values)


def load_recording(name: str) -> Waveform:
    """記録（data/*.csv）を名前で読む."""
    return load_csv(DATA_DIR / f"{name}.csv")
