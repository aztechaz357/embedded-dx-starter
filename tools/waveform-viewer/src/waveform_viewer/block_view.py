"""制御ブロック図の表示（SPEC-TOOL-041）. 札を押すと、その信号の波形をグラフに出す・外す."""

from __future__ import annotations

import math
from dataclasses import dataclass

from pyqtgraph.Qt import QtCore, QtGui, QtWidgets

from waveform_viewer.blocks import CHIP_HEIGHT, CHIP_WIDTH, Chip, Diagram, Wire

#: 図の色
COLOR_BACK = QtGui.QColor(24, 26, 30)
COLOR_BLOCK = QtGui.QColor(52, 60, 72)
COLOR_LINE = QtGui.QColor(150, 158, 170)
COLOR_TEXT = QtGui.QColor(235, 238, 242)
COLOR_MISSING = QtGui.QColor(95, 100, 108)
#: 矢印の先の大きさ（図の座標）
ARROW = 6
#: 文字の大きさ（図の座標）
TEXT_SIZE = 12
VALUE_SIZE = 11


@dataclass(frozen=True, slots=True)
class ChipState:
    """札 1 つの様子."""

    color: tuple[int, int, int] | None = None  #: 波形の線の色（波形に出していなければ None）
    value: float | None = None  #: 最後の値（届いていなければ None）
    unit: str = ""  #: 単位
    fixed: bool = False  #: いつも波形に出ていて、外せないか

    @property
    def text(self) -> str:
        """札の 2 行目の文字."""
        if self.value is None or math.isnan(self.value):
            return "波形に出す" if self.color is None else "—"
        return f"{self.value:.4g} {self.unit}".strip()


# @trace SPEC-TOOL-041
class BlockView(QtWidgets.QWidget):
    """ブロック図. 大きさに合わせて、縦横の比を保って描く."""

    #: 札が押された（信号の名前）
    clicked = QtCore.Signal(str)

    def __init__(self) -> None:
        """図のない状態で作る."""
        super().__init__()
        self.diagram: Diagram | None = None
        self.states: dict[str, ChipState] = {}  #: 接続先にある信号の様子
        self.setMouseTracking(True)
        self.setMinimumHeight(120)

    def sizeHint(self) -> QtCore.QSize:  # noqa: N802  Qt の名前に合わせる
        """図の元の大きさを返す."""
        if self.diagram is None:
            return QtCore.QSize(400, 120)
        return QtCore.QSize(self.diagram.width, self.diagram.height)

    def show_diagram(self, diagram: Diagram | None, states: dict[str, ChipState]) -> None:
        """描く内容を替える（変わっていなければ何もしない）.

        Args:
            diagram: ブロック図（None なら何も描かない）
            states: 接続先にある信号の様子（ない信号の札は、灰色にして押せなくする）

        """
        if diagram is self.diagram and states == self.states:
            return
        if diagram is not self.diagram:
            self.diagram = diagram
            self.updateGeometry()
        self.states = states
        self.update()

    def _transform(self) -> QtGui.QTransform:
        """図の座標から、画面の座標への変換（中央に置く）."""
        assert self.diagram is not None
        d = self.diagram
        scale = min(self.width() / d.width, self.height() / d.height)
        dx, dy = (self.width() - d.width * scale) / 2, (self.height() - d.height * scale) / 2
        return QtGui.QTransform(scale, 0, 0, scale, dx, dy)

    def chip_center(self, name: str) -> QtCore.QPoint:
        """札の中央の、画面の座標を返す.

        Args:
            name: 信号の名前

        """
        assert self.diagram is not None
        chip = next(c for c in self.diagram.chips if c.name == name)
        center = QtCore.QPointF(chip.x + CHIP_WIDTH / 2, chip.y + CHIP_HEIGHT / 2)
        return self._transform().map(center).toPoint()

    def _chip_at(self, position: QtCore.QPointF) -> Chip | None:
        """画面の座標にある札を返す."""
        if self.diagram is None:
            return None
        inverse, _ = self._transform().inverted()
        p = inverse.map(position)
        return self.diagram.chip_at(p.x(), p.y())

    def mouseReleaseEvent(self, event: QtGui.QMouseEvent) -> None:  # noqa: N802  Qt の名前に合わせる
        """札の上で左ボタンを離したら知らせる.

        Args:
            event: マウスのイベント

        """
        chip = self._chip_at(event.position())
        if event.button() != QtCore.Qt.MouseButton.LeftButton or chip is None:
            return
        state = self.states.get(chip.name)
        if state is not None and not state.fixed:
            self.clicked.emit(chip.name)

    def mouseMoveEvent(self, event: QtGui.QMouseEvent) -> None:  # noqa: N802  Qt の名前に合わせる
        """押せる札の上では、指の形にして説明を出す.

        Args:
            event: マウスのイベント

        """
        chip = self._chip_at(event.position())
        state = None if chip is None else self.states.get(chip.name)
        if chip is None:
            tip = ""
        elif state is None:
            tip = f"{chip.label}: この接続先では観測できません"
        elif state.fixed:
            tip = f"{chip.label}: いつも波形に出ています"
        else:
            tip = f"{chip.label}: 押すと波形に{'出します' if state.color is None else '出すのをやめます'}"
        self.setToolTip(tip)
        usable = state is not None and not state.fixed
        shape = QtCore.Qt.CursorShape
        self.setCursor(shape.PointingHandCursor if usable else shape.ArrowCursor)

    def paintEvent(self, event: object) -> None:  # noqa: N802  Qt の名前に合わせる
        """図を描く.

        Args:
            event: Qt の描画イベント

        """
        p = QtGui.QPainter(self)
        p.fillRect(self.rect(), COLOR_BACK)
        if self.diagram is not None:
            p.setRenderHint(QtGui.QPainter.RenderHint.Antialiasing)
            p.setTransform(self._transform())
            for wire in self.diagram.wires:
                self._wire(p, wire)
            for b in self.diagram.blocks:
                p.setPen(QtGui.QPen(COLOR_LINE, 1))
                p.setBrush(COLOR_BLOCK)
                rect = QtCore.QRectF(b.x, b.y, b.width, b.height)
                p.drawRoundedRect(rect, 4, 4)
                self._text(p, rect, b.title, COLOR_TEXT, TEXT_SIZE)
            for chip in self.diagram.chips:
                self._chip(p, chip)
        p.end()

    def _chip(self, p: QtGui.QPainter, chip: Chip) -> None:
        """札 1 つを描く（波形に出していれば、線と同じ色で縁取る）."""
        state = self.states.get(chip.name)
        rect = QtCore.QRectF(chip.x, chip.y, CHIP_WIDTH, CHIP_HEIGHT)
        color = QtGui.QColor(*state.color) if state is not None and state.color else None
        if color is not None:
            p.setPen(QtGui.QPen(color, 2))
        else:
            p.setPen(QtGui.QPen(COLOR_MISSING if state is None else COLOR_LINE, 1))
        p.setBrush(COLOR_BACK)
        p.drawRoundedRect(rect, 8, 8)
        half = CHIP_HEIGHT / 2
        text = COLOR_MISSING if state is None else COLOR_TEXT
        self._text(p, rect.adjusted(3, 1, -3, -half), chip.label, text, TEXT_SIZE)
        below = "観測できない" if state is None else state.text
        self._text(p, rect.adjusted(3, half, -3, -1), below, color or COLOR_MISSING, VALUE_SIZE)

    @staticmethod
    def _text(
        p: QtGui.QPainter, rect: QtCore.QRectF, text: str, color: QtGui.QColor, size: int
    ) -> None:
        """四角の中央に文字を書く（はみ出すときは小さくする）."""
        font = p.font()
        font.setPixelSize(size)
        widest = max(QtGui.QFontMetricsF(font).horizontalAdvance(t) for t in text.split("\n"))
        if widest > rect.width():
            font.setPixelSize(max(1, int(size * rect.width() / widest)))
        p.setFont(font)
        p.setPen(color)
        p.drawText(rect, QtCore.Qt.AlignmentFlag.AlignCenter, text)

    @staticmethod
    def _wire(p: QtGui.QPainter, wire: Wire) -> None:
        """信号の流れを 1 本描く."""
        p.setPen(QtGui.QPen(COLOR_LINE, 1.2))
        p.drawPolyline(QtGui.QPolygonF([QtCore.QPointF(*q) for q in wire.points]))
        if not wire.arrow:
            return
        (x0, y0), (x, y) = wire.points[-2:]
        length = math.hypot(x - x0, y - y0)
        ux, uy = (x - x0) / length, (y - y0) / length
        half = ARROW / 2
        head = [
            (x, y),
            (x - ARROW * ux - half * uy, y - ARROW * uy + half * ux),
            (x - ARROW * ux + half * uy, y - ARROW * uy - half * ux),
        ]
        p.setBrush(COLOR_LINE)
        p.drawPolygon(QtGui.QPolygonF([QtCore.QPointF(*q) for q in head]))
