"""2 本のカーソルと、測った値の表（SPEC-TOOL-040）."""

from __future__ import annotations

import math
from collections.abc import Sequence
from dataclasses import dataclass

import numpy as np
import pyqtgraph as pg
from pyqtgraph.Qt import QtCore, QtWidgets

from waveform_viewer.measure import Measurement, measure

#: カーソル A・B の色
CURSOR_COLORS = ((255, 200, 0), (0, 210, 255))
#: カーソルを出したときの位置（画面の左端を 0、右端を 1 とする）
START_POSITIONS = (1 / 3, 2 / 3)
#: 表の列
COLUMNS = ("信号", "A", "B", "B − A", "最小", "最大", "最大 − 最小", "平均", "実効値")
#: 表の高さ [画素]
TABLE_HEIGHT = 140


@dataclass(frozen=True, slots=True)
class Channel:
    """測る信号 1 つ."""

    label: str  #: 名前と単位
    time_s: np.ndarray  #: 時刻 [s]
    values: np.ndarray  #: 値


def number(value: float) -> str:
    """値を表の文字にする（測れなければ「—」）."""
    return "—" if math.isnan(value) else f"{value:.4g}"


def cells(label: str, m: Measurement) -> tuple[str, ...]:
    """表の 1 行分の文字を返す.

    Args:
        label: 信号の名前
        m: 測った値

    """
    values = (m.at_a, m.at_b, m.difference, m.minimum, m.maximum, m.peak_to_peak, m.mean, m.rms)
    return (label, *(number(v) for v in values))


# @trace SPEC-TOOL-040
class CursorPanel(QtWidgets.QWidget):
    """カーソル A・B と、測った値の表.

    流れる表示では画面の上の位置を保ち、止めているときは時刻の位置を保つ。
    """

    def __init__(self) -> None:
        """隠れた状態で作る."""
        super().__init__()
        column = QtWidgets.QVBoxLayout(self)
        column.setContentsMargins(0, 0, 0, 0)
        self.times = QtWidgets.QLabel()  #: カーソルの時刻と間隔
        column.addWidget(self.times)
        self.table = QtWidgets.QTableWidget(0, len(COLUMNS))
        self.table.setHorizontalHeaderLabels(COLUMNS)
        self.table.verticalHeader().setVisible(False)
        self.table.setEditTriggers(QtWidgets.QAbstractItemView.EditTrigger.NoEditTriggers)
        header = self.table.horizontalHeader()
        header.setSectionResizeMode(QtWidgets.QHeaderView.ResizeMode.Stretch)
        self.table.setFixedHeight(TABLE_HEIGHT)
        column.addWidget(self.table)
        self.positions = [0.0, 0.0]  #: カーソル A・B の時刻 [s]
        self._fractions = list(START_POSITIONS)
        self._view = (0.0, 1.0)
        self._lines: dict[pg.PlotItem, list[pg.InfiniteLine]] = {}
        self.setVisible(False)

    def show_on(self, view: tuple[float, float]) -> None:
        """見えている範囲の中にカーソルを置いて、表と一緒に出す.

        Args:
            view: 見えている時間の範囲 [s]

        """
        self._fractions = list(START_POSITIONS)
        self.setVisible(True)
        self.follow(view)

    def follow(self, view: tuple[float, float]) -> None:
        """画面の上の位置を保つように、時刻を合わせる（流れる表示で使う）.

        Args:
            view: 見えている時間の範囲 [s]

        """
        self._view = view
        self.positions = [view[0] + f * (view[1] - view[0]) for f in self._fractions]

    def set_view(self, view: tuple[float, float]) -> None:
        """見えている範囲を伝える（カーソルの時刻は変えない）.

        Args:
            view: 見えている時間の範囲 [s]

        """
        self._view = view
        width = view[1] - view[0]
        if width > 0:
            self._fractions = [min(max((p - view[0]) / width, 0.0), 1.0) for p in self.positions]

    def move(self, index: int, time_s: float) -> None:
        """カーソルを動かす.

        Args:
            index: 0 が A、1 が B
            time_s: 時刻 [s]

        """
        self.positions[index] = time_s
        self.set_view(self._view)
        self._place()

    def _place(self) -> None:
        """線を、カーソルの時刻に合わせる."""
        for lines in self._lines.values():
            for line, position in zip(lines, self.positions, strict=True):
                with QtCore.QSignalBlocker(line):
                    line.setValue(position)

    def arrange(self, plots: Sequence[pg.PlotItem]) -> None:
        """今あるグラフすべてに線を引く（隠れているときは線を消す）.

        Args:
            plots: グラフ（上から順）

        """
        wanted = [] if self.isHidden() else list(plots)
        for plot in [p for p in self._lines if p not in wanted]:
            for line in self._lines.pop(plot):
                plot.removeItem(line)
        for plot in wanted:
            if plot not in self._lines:
                self._lines[plot] = [self._line(plot, i, plot is wanted[0]) for i in (0, 1)]
        self._place()

    def _line(self, plot: pg.PlotItem, index: int, first: bool) -> pg.InfiniteLine:
        """ドラッグできる線を 1 本引く（1 段目には名前を書く）."""
        color = CURSOR_COLORS[index]
        line = pg.InfiniteLine(
            angle=90,
            movable=True,
            pen=pg.mkPen(color, width=1),
            hoverPen=pg.mkPen(color, width=3),
            label="AB"[index] if first else None,
            labelOpts={"position": 0.06, "color": color, "fill": (0, 0, 0, 200)} if first else None,
        )
        line.setZValue(20)
        line.sigPositionChanged.connect(lambda item: self.move(index, item.value()))
        plot.addItem(line, ignoreBounds=True)
        return line

    def measure(self, channels: Sequence[Channel]) -> None:
        """測った値を表に出す.

        Args:
            channels: 測る信号

        """
        a, b = self.positions
        gap = b - a
        rate = f"{1 / abs(gap):.4g} Hz" if gap else "—"
        self.times.setText(f"A {a:.3f} s　B {b:.3f} s　B − A {gap:.3f} s　1 / |B − A| {rate}")
        self.table.setRowCount(len(channels))
        for row, channel in enumerate(channels):
            texts = cells(channel.label, measure(channel.time_s, channel.values, a, b))
            for col, text in enumerate(texts):
                item = self.table.item(row, col)
                if item is None:
                    item = QtWidgets.QTableWidgetItem()
                    self.table.setItem(row, col, item)
                item.setText(text)
