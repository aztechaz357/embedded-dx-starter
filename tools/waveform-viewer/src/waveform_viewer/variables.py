"""接続先の変数の一覧と、選んだ変数の波形（SPEC-TOOL-018〜020。形式は SPEC-PARAM-006・007）.

取得スレッドが :meth:`VariableStore.feed` で書き込み、GUI のスレッドが読み出す。どちらからも安全に使える。

| 行 | 意味 |
|---|---|
| ``# var <名前> <単位>`` | 変数 1 つ |
| ``# end vars`` | 一覧の終わり |
| ``# ok watch <名前>,…`` | 選んだ変数（``off`` なら、なし） |
| ``# error watch <理由>`` | 選べなかった |
| ``@<時刻 s>,<値>,…`` | 選んだ変数の値（選んだ順） |
"""

from __future__ import annotations

import math
import threading
from collections import deque
from collections.abc import Sequence
from dataclasses import dataclass
from pathlib import Path

import numpy as np

from waveform_viewer.buffer import DEFAULT_CAPACITY

#: 変数の表示名（一覧にない名前は、そのまま出す）
LABELS = {
    "target_hz": "目標周波数",
    "run_cmd": "運転指令",
    "oc_count": "過電流の判定が続いた回数",
    "gate_on": "モータ: ゲート",
    "motor_r_ohm": "モータ: 抵抗（負荷）",
}
#: 同時に選べる変数の数（接続先の上限と同じ）
MAX_SELECTED = 8


# @trace SPEC-TOOL-018
@dataclass(frozen=True, slots=True)
class Variable:
    """変数 1 つ."""

    name: str  #: 名前（指令で使う）
    unit: str  #: 単位（なければ空）

    @property
    def label(self) -> str:
        """画面に出す名前."""
        return LABELS.get(self.name, self.name)


@dataclass(frozen=True, slots=True)
class Traces:
    """選んだ変数の波形."""

    names: tuple[str, ...]  #: 変数の名前（選んだ順）
    time_s: np.ndarray  #: 時刻 [s]
    values: np.ndarray  #: 値（行: 時刻、列: 変数）

    def column(self, name: str) -> np.ndarray:
        """変数 1 つの値を返す.

        Args:
            name: 変数の名前

        """
        return self.values[:, self.names.index(name)]


# @trace SPEC-TOOL-018 SPEC-TOOL-019
class VariableStore:
    """接続先の行から、変数の一覧と、選んだ変数の波形を作る."""

    def __init__(self, capacity: int = DEFAULT_CAPACITY) -> None:
        """何も受け取っていない状態で作る.

        Args:
            capacity: 保持する行の最大数（超えたら古い順に捨てる）

        """
        self._lock = threading.Lock()
        self._pending: list[Variable] = []
        self._variables: tuple[Variable, ...] = ()
        self._selected: tuple[str, ...] = ()
        self._rows: deque[tuple[float, ...]] = deque(maxlen=capacity)
        self._error = ""

    @property
    def variables(self) -> tuple[Variable, ...]:
        """変数の一覧（接続先が対応していなければ空）."""
        with self._lock:
            return self._variables

    @property
    def selected(self) -> tuple[str, ...]:
        """接続先が受け付けた選択."""
        with self._lock:
            return self._selected

    @property
    def error(self) -> str:
        """最後の選択が断られた理由（受け付けられたら空）."""
        with self._lock:
            return self._error

    def feed(self, line: str) -> bool:
        """受信した 1 行を読む.

        Args:
            line: 受信した行

        Returns:
            変数の行として読んだか（False なら、ほかの行か壊れた行）

        """
        if line.startswith("@"):
            return self._feed_row(line[1:])
        words = line.split()
        if len(words) < 3 or words[0] != "#":
            return False
        with self._lock:
            match words[1:]:
                case ["var", name, unit]:
                    self._pending.append(Variable(name, "" if unit == "-" else unit))
                case ["end", "vars"]:
                    self._variables = tuple(self._pending)
                    self._pending = []
                case ["ok", "watch", names]:
                    self._select(() if names == "off" else tuple(names.split(",")))
                case ["error", "watch", *reason]:
                    self._error = " ".join(reason)
                case _:
                    return False
        return True

    def _select(self, names: tuple[str, ...]) -> None:
        """選択を入れ替える. 続けて選んでいる変数の、今までの波形は残す（ロックの中で呼ぶ）."""
        self._error = ""
        if names == self._selected:
            return
        old = self._selected
        source = [old.index(n) + 1 if n in old else None for n in names]
        if any(i is not None for i in source):
            kept = [(r[0], *(math.nan if i is None else r[i] for i in source)) for r in self._rows]
        else:
            kept = []
        self._rows = deque(kept, maxlen=self._rows.maxlen)
        self._selected = names

    def _feed_row(self, text: str) -> bool:
        """値の行を読む（値の数が選択と違う行は、途中で切れた行として捨てる）."""
        try:
            row = tuple(float(v) for v in text.split(","))
        except ValueError:
            return False
        with self._lock:
            if len(row) != len(self._selected) + 1 or len(row) == 1:
                return False
            self._rows.append(row)
        return True

    def traces(self, start_s: float, end_s: float) -> Traces:
        """時刻の範囲に入る波形を返す.

        Args:
            start_s: 始めの時刻 [s]（含む）
            end_s: 終わりの時刻 [s]（含む）

        Returns:
            選んだ変数の波形（選ぶ前の時刻の値は NaN）

        """
        rows: list[tuple[float, ...]] = []
        with self._lock:
            names = self._selected
            for row in reversed(self._rows):  # 流れる表示で読むのは新しい側だけなので、後ろから探す
                if row[0] < start_s - 1e-9:
                    break
                if row[0] <= end_s + 1e-9:
                    rows.append(row)
        data = np.array(rows[::-1], dtype=float).reshape(len(rows), len(names) + 1)
        return Traces(names, data[:, 0], data[:, 1:])


# @trace SPEC-TOOL-020
def save_traces(traces: Traces, path: str | Path) -> int:
    """選んだ変数の波形を CSV で保存する（1 行目は ``time_s`` と変数の名前。値のない所は空）.

    Args:
        traces: 波形
        path: 保存先のファイル

    Returns:
        保存した行の数

    """

    def cells(values: Sequence[float]) -> str:
        return ",".join("" if math.isnan(v) else f"{v:.4f}" for v in values)

    with Path(path).open("w", encoding="utf-8", newline="\n") as f:
        f.write(",".join(("time_s", *traces.names)) + "\n")
        for t, values in zip(traces.time_s, traces.values, strict=True):
            f.write(f"{t:.2f},{cells(values)}\n")
    return len(traces.time_s)
