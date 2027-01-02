"""接続先の変数の一覧と、選んだ変数の波形（SPEC-TOOL-018〜020。形式は SPEC-PARAM-006・007）.

取得スレッドが :meth:`VariableStore.feed` で書き込み、GUI のスレッドが読み出す。どちらからも安全に使える。

| 行 | 意味 |
|---|---|
| ``# var <名前> <単位> <種類>`` | 変数 1 つ（種類を返さない接続先では、すべて「変数」とする） |
| ``# period <ms>`` | 選べる間隔 1 つ（返さない接続先では 10 ms だけ） |
| ``# max <数>`` | 同時に選べる数（返さない接続先では 8） |
| ``# end vars`` | 一覧の終わり |
| ``# ok watch <名前>,…`` | 選んだ変数（``off`` なら、なし） |
| ``# error watch <理由>`` | 選べなかった |
| ``# ok period <ms>`` | 変数を出す間隔 |
| ``# error period <理由>`` | 間隔を変えられなかった |
| ``@<時刻 s>,<値>,…`` | 選んだ変数の値（選んだ順） |
"""

from __future__ import annotations

import math
import threading
from collections.abc import Sequence
from dataclasses import dataclass
from enum import Enum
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
    "speed_hz": "回転速度",
    "id_a": "d 軸電流",
    "iq_a": "q 軸電流",
    "iq_ref_a": "q 軸電流の目標",
    "vd_v": "d 軸の電圧指令",
    "vq_v": "q 軸の電圧指令",
    "id_integral_v": "d 軸の電流制御の積分項",
    "iq_integral_v": "q 軸の電流制御の積分項",
    "speed_integral_a": "速度制御の積分項",
    "voltage_limited": "電圧を上限に収めたか",
    "load_nm": "負荷トルク",
    "state": "状態（0 停止・1 運転・2 異常）",
    "fault": "異常停止",
    "id_ref_a": "d 軸電流の目標",
    "iu_a": "U 相電流",
    "iv_a": "V 相電流",
    "iw_a": "W 相電流",
    "vu_v": "U 相電圧",
    "vv_v": "V 相電圧",
    "vw_v": "W 相電圧",
    "angle_rad": "モータ: 機械角",
    "motor_speed_rad_s": "モータ: 機械角速度",
    "torque_nm": "モータ: 発生トルク",
    "elec_angle_rad": "電気角",
    "duty_u": "U 相のデューティ比",
    "duty_v": "V 相のデューティ比",
    "duty_w": "W 相のデューティ比",
    "phase_rad": "出力の位相",
}
#: 同時に選べる変数の数の、ツールの上限（シミュレータの上限と同じ。ボードは、もっと少ない上限を返す）
MAX_SELECTED = 32
#: 接続先が数を返さないときの、同時に選べる変数の数
DEFAULT_LIMIT = 8
#: 変数を出す間隔の標準 [ms]
DEFAULT_PERIOD_MS = 10


class Kind(Enum):
    """変数の種類（値は、接続先が返す語）."""

    DIGITAL = "digital"  #: ディジタル信号（0 か 1）
    ANALOG = "analog"  #: アナログ信号（連続して変わる物理量）
    VARIABLE = "variable"  #: ソフトウェアが計算に使う値


# @trace SPEC-TOOL-018
@dataclass(frozen=True, slots=True)
class Variable:
    """変数 1 つ."""

    name: str  #: 名前（指令で使う）
    unit: str  #: 単位（なければ空）
    kind: Kind = Kind.VARIABLE  #: 種類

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


# @trace SPEC-TOOL-018 SPEC-TOOL-019 SPEC-TOOL-021 SPEC-TOOL-022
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
        self._pending_periods: list[int] = []
        self._periods: tuple[int, ...] = ()
        self._period_ms = DEFAULT_PERIOD_MS
        self._pending_limit = self._limit = DEFAULT_LIMIT
        # 時刻と値（列 0 が時刻、残りは選んだ変数）。1 ms の計測では行が多いので、輪の形に使い回す
        self._rows = np.full((capacity, 1), np.nan)
        self._count = 0  # 今までに書いた行の数（輪の中の位置は、行の最大数で割った余り）
        self._error = ""
        self._resets = 0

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
    def periods(self) -> tuple[int, ...]:
        """選べる間隔 [ms]（接続先が返さなければ空）."""
        with self._lock:
            return self._periods

    @property
    def period_ms(self) -> int:
        """接続先が受け付けた、変数を出す間隔 [ms]."""
        with self._lock:
            return self._period_ms

    @property
    def limit(self) -> int:
        """同時に選べる変数の数."""
        with self._lock:
            return self._limit

    @property
    def error(self) -> str:
        """最後の選択が断られた理由（受け付けられたら空）."""
        with self._lock:
            return self._error

    @property
    def resets(self) -> int:
        """:meth:`reset` した回数（画面が、選択を外すきっかけに使う）."""
        with self._lock:
            return self._resets

    # @trace SPEC-TOOL-042
    def reset(self) -> None:
        """一覧・選択・波形を捨てる（接続先が制御方式を切り替えたとき）."""
        with self._lock:
            self._variables = ()
            self._select(())
            self._periods = ()
            self._period_ms = DEFAULT_PERIOD_MS
            self._resets += 1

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
                case ["var", name, unit, kind] if kind in {k.value for k in Kind}:
                    self._pending.append(Variable(name, "" if unit == "-" else unit, Kind(kind)))
                case ["period", ms] if ms.isdecimal():
                    self._pending_periods.append(int(ms))
                case ["max", count] if count.isdecimal():
                    self._pending_limit = min(int(count), MAX_SELECTED)
                case ["end", "vars"]:
                    self._limit, self._pending_limit = self._pending_limit, DEFAULT_LIMIT
                    self._variables = tuple(self._pending)
                    self._periods = tuple(self._pending_periods)
                    self._pending, self._pending_periods = [], []
                case ["ok", "watch", names]:
                    self._select(() if names == "off" else tuple(names.split(",")))
                case ["ok", "period", ms] if ms.isdecimal():
                    self._error = ""
                    self._period_ms = int(ms)
                case ["error", "watch" | "period", *reason]:
                    self._error = " ".join(reason)
                case _:
                    return False
        return True

    def _select(self, names: tuple[str, ...]) -> None:
        """選択を入れ替える. 続けて選んでいる変数の、今までの波形は残す（ロックの中で呼ぶ）."""
        self._error = ""
        if names == self._selected:
            return
        old = self._rows
        kept = {n: i + 1 for i, n in enumerate(self._selected) if n in names}
        self._rows = np.full((len(old), len(names) + 1), np.nan)
        self._rows[:, 0] = old[:, 0]
        for i, n in enumerate(names):
            if n in kept:
                self._rows[:, i + 1] = old[:, kept[n]]
        if not kept:
            self._count = 0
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
            self._rows[self._count % len(self._rows), : len(row)] = row
            self._count += 1
        return True

    def traces(self, start_s: float, end_s: float) -> Traces:
        """時刻の範囲に入る波形を返す.

        Args:
            start_s: 始めの時刻 [s]（含む）
            end_s: 終わりの時刻 [s]（含む）

        Returns:
            選んだ変数の波形（選ぶ前の時刻の値は NaN）

        """
        with self._lock:
            names = self._selected
            size = len(self._rows)
            if self._count <= size:
                data = self._rows[: self._count]
            else:
                data = np.roll(self._rows, -(self._count % size), axis=0)
            time_s = data[:, 0]
            inside = (time_s >= start_s - 1e-9) & (time_s <= end_s + 1e-9)
            data = data[inside, : len(names) + 1]  # 条件で取り出すと写しになる
        return Traces(names, data[:, 0], data[:, 1:])


# @trace SPEC-TOOL-020
def save_traces(traces: Traces, path: str | Path) -> int:
    """選んだ変数の波形を CSV で保存する（1 行目は ``time_s`` と変数の名前。値のない所は空）.

    時刻は小数点以下 2 桁。1 ms ごとの行があれば、すべて 3 桁にする。

    Args:
        traces: 波形
        path: 保存先のファイル

    Returns:
        保存した行の数

    """

    def cells(values: Sequence[float]) -> str:
        return ",".join("" if math.isnan(v) else f"{v:.4f}" for v in values)

    centi = traces.time_s * 100
    digits = 2 if np.allclose(centi, np.round(centi), rtol=0, atol=0.01) else 3
    with Path(path).open("w", encoding="utf-8", newline="\n") as f:
        f.write(",".join(("time_s", *traces.names)) + "\n")
        for t, values in zip(traces.time_s, traces.values, strict=True):
            f.write(f"{t:.{digits}f},{cells(values)}\n")
    return len(traces.time_s)
