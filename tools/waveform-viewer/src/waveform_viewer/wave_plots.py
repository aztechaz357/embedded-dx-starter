"""拡大・縮小ができるグラフの並び（SPEC-TOOL-038）.

左ドラッグで四角を描く。右へ囲むと、その範囲が画面いっぱいに広がる。左へ囲むと、今の画面がその四角に収まるまで縮む。
"""

from __future__ import annotations

from collections.abc import Iterator
from contextlib import contextmanager
from dataclasses import dataclass

import pyqtgraph as pg
from pyqtgraph.Qt import QtCore

#: 四角の幅か高さがこれより小さければ、その向きは変えない [画素]
MIN_BOX_PX = 8
#: 四角の色（拡大 / 縮小）
ZOOM_IN_COLOR = (255, 220, 60)
ZOOM_OUT_COLOR = (80, 220, 240)
#: 縦軸の幅 [画素]（すべての段でそろえ、同じ時刻が縦に並ぶようにする）
AXIS_WIDTH = 64

Range = tuple[float, float]


# @trace SPEC-TOOL-038
def zoomed(view: Range, box: Range, inward: bool) -> Range:
    """四角で囲んだ後の、軸の範囲を返す.

    Args:
        view: 今の範囲
        box: 四角の範囲
        inward: 拡大なら True、縮小なら False

    Returns:
        拡大なら四角の範囲。縮小なら、今の範囲が四角の位置に収まる範囲

    """
    if inward:
        return box
    scale = (view[1] - view[0]) / (box[1] - box[0])
    lo = view[0] - (box[0] - view[0]) * scale
    return lo, lo + (view[1] - view[0]) * scale


@dataclass(frozen=True, slots=True)
class View:
    """1 つのグラフの表示範囲（拡大を戻すために覚えておく）."""

    plot: pg.PlotItem  #: グラフ
    x: Range  #: 時間の範囲
    y: Range  #: 縦軸の範囲
    auto_y: bool  #: 縦軸を自動で合わせていたか


class ZoomViewBox(pg.ViewBox):
    """左ドラッグで、四角を描いて拡大・縮小するグラフの中身."""

    def __init__(self, graphics: WaveGraphics) -> None:
        """知らせる先を決める.

        Args:
            graphics: グラフの並び

        """
        super().__init__()
        self._graphics = graphics

    def mouseDragEvent(self, ev: object, axis: int | None = None) -> None:  # noqa: N802  Qt の名前に合わせる
        """左ドラッグなら四角を描き、離したら拡大・縮小する. ほかは元の動き（移動など）のまま.

        Args:
            ev: ドラッグのイベント
            axis: 軸の上のドラッグなら、その軸

        """
        left = ev.button() == QtCore.Qt.MouseButton.LeftButton  # type: ignore[attr-defined]
        if axis is not None or not left or not self._graphics.box_zoom:
            super().mouseDragEvent(ev, axis)
            return
        ev.accept()  # type: ignore[attr-defined]
        if ev.isStart():  # type: ignore[attr-defined]
            self._graphics.box_started.emit()
        start, now = ev.buttonDownPos(), ev.pos()  # type: ignore[attr-defined]
        if ev.isFinish():  # type: ignore[attr-defined]
            self.rbScaleBox.hide()
            self.apply_box(start, now)
            return
        color = ZOOM_IN_COLOR if now.x() >= start.x() else ZOOM_OUT_COLOR
        self.rbScaleBox.setPen(pg.mkPen(color, width=1))
        self.rbScaleBox.setBrush(pg.mkBrush(*color, 50))
        self.updateScaleBox(start, now)

    def apply_box(self, start: QtCore.QPointF, end: QtCore.QPointF) -> None:
        """四角に合わせて範囲を変える. 細長い四角は、長い方の軸だけを変える.

        Args:
            start: 押した位置 [画素]
            end: 離した位置 [画素]

        """
        wide = abs(end.x() - start.x()) >= MIN_BOX_PX
        tall = abs(end.y() - start.y()) >= MIN_BOX_PX
        if not (wide or tall):
            return
        inward = end.x() >= start.x()
        self.updateMatrix()  # 範囲を変えた後、まだ描き直していなくても正しく換算する
        box = self.childGroup.mapRectFromParent(QtCore.QRectF(start, end).normalized())
        view_x, view_y = self.viewRange()
        self._graphics.remember()
        if wide:
            x = zoomed(tuple(view_x), tuple(sorted((box.left(), box.right()))), inward)
            self.setXRange(*x, padding=0)
        if tall:
            y = zoomed(tuple(view_y), tuple(sorted((box.top(), box.bottom()))), inward)
            self.setYRange(*y, padding=0)


# @trace SPEC-TOOL-038
class WaveGraphics(pg.GraphicsLayoutWidget):
    """グラフの並び. どのグラフでも四角で拡大・縮小でき、1 回ずつ元に戻せる."""

    #: 四角を描き始めた（流れる表示を止めるために使う）
    box_started = QtCore.Signal()

    def __init__(self) -> None:
        """グラフのない状態で作る."""
        super().__init__()
        self.box_zoom = True  #: 左ドラッグで四角を描くか（False なら移動）
        self._history: list[list[View]] = []

    def add_wave_plot(self, row: int) -> pg.PlotItem:
        """グラフを足す.

        Args:
            row: 置く行

        """
        plot = self.addPlot(row=row, col=0, viewBox=ZoomViewBox(self))
        plot.getAxis("left").setWidth(AXIS_WIDTH)
        plot.showGrid(x=True, y=True, alpha=0.3)
        return plot

    @property
    def plots(self) -> list[pg.PlotItem]:
        """今あるグラフ."""
        return [i for i in self.ci.items if isinstance(i, pg.PlotItem)]

    def remember(self) -> None:
        """今の表示範囲を、戻る先として覚える."""
        views = []
        for plot in self.plots:
            box = plot.getViewBox()
            x, y = box.viewRange()
            views.append(View(plot, tuple(x), tuple(y), box.autoRangeEnabled()[1] is not False))
        self._history.append(views)

    def undo(self) -> bool:
        """表示範囲を 1 つ前に戻す.

        Returns:
            戻したか（覚えている範囲がなければ False）

        """
        if not self._history:
            return False
        plots = self.plots
        for view in self._history.pop():
            if view.plot in plots:  # 選んだ変数を外すと、グラフがなくなっていることがある
                view.plot.setXRange(*view.x, padding=0)
                view.plot.setYRange(*view.y, padding=0)
                if view.auto_y:
                    view.plot.enableAutoRange(axis="y")
        return True

    def forget(self) -> None:
        """覚えている範囲を消す（流れる表示に戻したときなど）."""
        self._history.clear()

    @contextmanager
    def keeping_history(self) -> Iterator[list[View]]:
        """中で :meth:`forget` が呼ばれても、覚えている範囲を残す. 最後に覚えた範囲を渡す."""
        kept = list(self._history)
        yield kept[-1]
        self._history = kept

    @property
    def zoomed(self) -> bool:
        """戻せる範囲があるか."""
        return bool(self._history)
