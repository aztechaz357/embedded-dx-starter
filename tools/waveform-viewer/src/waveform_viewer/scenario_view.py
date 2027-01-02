"""テストシナリオの操作と、状態遷移図の表示（SPEC-TOOL-033〜034、052）.

図は、シナリオの流れを上から下へ並べて自分で描く。「不合格」へ移る矢印は、多くの段階から出て見にくくなるので、
段階の右に赤い文字で書く。
"""

from __future__ import annotations

import time
from dataclasses import dataclass
from pathlib import Path

from pyqtgraph.Qt import QtCore, QtGui, QtWidgets

from waveform_viewer.acquisition import Acquisition
from waveform_viewer.scenario import FAILED, PASSED, Scenario, ScenarioError, Transition, load
from waveform_viewer.scenario_run import (
    Outcome,
    Progress,
    ScenarioRunner,
    Step,
    save_steps,
    target_of,
)
from waveform_viewer.templates import Template, templates

#: ファイルが変わったかを調べる間隔 [s]
WATCH_PERIOD_S = 1.0
#: 図の寸法 [画素]
BOX_WIDTH = 120
BOX_HEIGHT = 28
LINE_HEIGHT = 18
MARGIN = 14
LANE_WIDTH = 12
MIN_WIDTH = 380
#: 図の色
COLOR_NOW = QtGui.QColor(46, 125, 50)
COLOR_DONE = QtGui.QColor(30, 90, 140)
COLOR_FAILED = QtGui.QColor(229, 57, 53)
#: 結果の文字の色
RESULT_COLORS = {Outcome.PASSED: "#43a047", Outcome.FAILED: "#e53935", Outcome.ERROR: "#e53935"}


@dataclass(frozen=True, slots=True)
class Box:
    """図の中の段階 1 つ."""

    stage: str  #: 段階の名前
    top: int  #: 上の端 [画素]
    below: tuple[Transition, ...]  #: 次の段階へ下る矢印（文字を下に並べる）
    jumps: tuple[Transition, ...]  #: 離れた段階へ移る矢印（左を通す）
    fails: tuple[Transition, ...]  #: 不合格へ移る矢印（右に文字で書く）

    @property
    def height(self) -> int:
        """箱の高さ（不合格のきっかけが多ければ、その分高くする）."""
        return max(BOX_HEIGHT, LINE_HEIGHT * len(self.fails))


def arrange(scenario: Scenario) -> list[Box]:
    """段階を上から下へ並べ、矢印を描き方ごとに分ける.

    Args:
        scenario: 検査を通ったシナリオ

    Returns:
        箱の一覧（上から順。「合格」は最後、「不合格」は含まない）

    """
    order = [s for s in scenario.stages if s not in (PASSED, FAILED)]
    if PASSED in scenario.stages:
        order.append(PASSED)
    boxes = []
    top = MARGIN + LINE_HEIGHT * 2
    for i, stage in enumerate(order):
        exits = scenario.exits(stage)
        following = order[i + 1] if i + 1 < len(order) else None
        box = Box(
            stage,
            top,
            tuple(t for t in exits if t.target == following),
            tuple(t for t in exits if t.target not in (following, FAILED)),
            tuple(t for t in exits if t.target == FAILED),
        )
        boxes.append(box)
        top += box.height + LINE_HEIGHT * max(1, len(box.below) + len(box.jumps)) + MARGIN
    return boxes


# @trace SPEC-TOOL-033
class DiagramView(QtWidgets.QWidget):
    """状態遷移図. 今の段階と、通った段階に色を付ける."""

    def __init__(self) -> None:
        """何もない図を作る."""
        super().__init__()
        self.boxes: list[Box] = []
        self.current = ""  #: 今の段階
        self.visited: frozenset[str] = frozenset()  #: 通った段階
        self.failed_stage = ""  #: 不合格に移る直前の段階（なければ空）
        self._start = ""
        self.setMinimumWidth(MIN_WIDTH)

    def show_scenario(self, scenario: Scenario | None) -> None:
        """描くシナリオを替える.

        Args:
            scenario: シナリオ（None なら何も描かない）

        """
        self.boxes = [] if scenario is None else arrange(scenario)
        self._start = "" if scenario is None else scenario.start.label
        last = self.boxes[-1] if self.boxes else None
        self.setMinimumHeight(0 if last is None else last.top + last.height + MARGIN)
        self.show_steps(())

    def show_steps(self, steps: tuple[Step, ...]) -> None:
        """段階の進み具合を色で示す.

        Args:
            steps: 入った段階

        """
        self.current = steps[-1].stage if steps else ""
        self.visited = frozenset(s.stage for s in steps)
        self.update()

    def box_of(self, stage: str) -> Box | None:
        """段階の箱を返す（図になければ None）."""
        return next((b for b in self.boxes if b.stage == stage), None)

    def _left(self) -> int:
        """箱の左の端（離れた段階へ移る矢印の通り道を空ける）."""
        return MARGIN + LANE_WIDTH * sum(len(b.jumps) for b in self.boxes)

    def paintEvent(self, event: object) -> None:  # noqa: N802  Qt の名前に合わせる
        """図を描く.

        Args:
            event: Qt の描画イベント

        """
        if not self.boxes:
            return
        p = QtGui.QPainter(self)
        p.setRenderHint(QtGui.QPainter.RenderHint.Antialiasing)
        left, text = self._left(), self.palette().text().color()
        middle = left + BOX_WIDTH // 2
        first = self.boxes[0]
        p.setBrush(text)
        p.drawEllipse(QtCore.QPoint(middle, MARGIN), 5, 5)
        self._arrow(p, [(middle, MARGIN + 5), (middle, first.top)], text)
        self._text(p, middle + 10, MARGIN + LINE_HEIGHT // 2, self._start, text)
        lane = 0
        for box, following in zip(self.boxes, [*self.boxes[1:], None], strict=True):
            self._box(p, left, box, text)
            bottom = box.top + box.height
            if box.below and following is not None:
                self._arrow(p, [(middle, bottom), (middle, following.top)], text)
            for i, t in enumerate((*box.below, *box.jumps)):
                label = t.label if t in box.below else f"→ {t.target}: {t.label}"
                self._text(p, middle + 10, bottom + 4 + i * LINE_HEIGHT, label, text)
            for t in box.jumps:
                target = self.box_of(t.target)
                assert target is not None
                x, lane = MARGIN + LANE_WIDTH * lane, lane + 1
                y0, y1 = box.top + box.height // 2 + 4, target.top + target.height // 2 - 4
                self._arrow(p, [(left, y0), (x, y0), (x, y1), (left, y1)], text)
            for i, t in enumerate(box.fails):
                y = box.top + i * LINE_HEIGHT + (4 if len(box.fails) == 1 else 0)
                self._text(p, left + BOX_WIDTH + 8, y, f"✕ {FAILED}: {t.label}", COLOR_FAILED)
        p.end()

    def _box(self, p: QtGui.QPainter, left: int, box: Box, text: QtGui.QColor) -> None:
        """段階 1 つを描く."""
        fill = None
        if box.stage == self.current:
            fill = COLOR_NOW
        elif box.stage in self.visited:
            failed = self.current == FAILED and box.stage == self.failed_stage
            fill = COLOR_FAILED if failed else COLOR_DONE
        p.setPen(QtGui.QPen(text, 1))
        p.setBrush(QtGui.QBrush(fill) if fill else QtCore.Qt.BrushStyle.NoBrush)
        rect = QtCore.QRect(left, box.top, BOX_WIDTH, box.height)
        p.drawRoundedRect(rect, 8, 8)
        p.setPen(QtGui.QColor("white") if fill else text)
        name = p.fontMetrics().elidedText(
            box.stage, QtCore.Qt.TextElideMode.ElideRight, BOX_WIDTH - 8
        )
        p.drawText(rect, QtCore.Qt.AlignmentFlag.AlignCenter, name)

    def _text(self, p: QtGui.QPainter, x: int, y: int, label: str, color: QtGui.QColor) -> None:
        """矢印の文字を、幅に収めて書く."""
        p.setPen(color)
        width = self.width() - x - 4
        shown = p.fontMetrics().elidedText(label, QtCore.Qt.TextElideMode.ElideRight, width)
        p.drawText(
            QtCore.QRect(x, y, width, LINE_HEIGHT), QtCore.Qt.AlignmentFlag.AlignVCenter, shown
        )

    @staticmethod
    def _arrow(p: QtGui.QPainter, points: list[tuple[int, int]], color: QtGui.QColor) -> None:
        """折れ線と、先の三角を描く."""
        p.setPen(QtGui.QPen(color, 1))
        p.drawPolyline(QtGui.QPolygon([QtCore.QPoint(*q) for q in points]))
        (x0, y0), (x, y) = points[-2:]
        if x == x0:
            s = 1 if y > y0 else -1
            head = [(x, y), (x - 4, y - 7 * s), (x + 4, y - 7 * s)]
        else:
            s = 1 if x > x0 else -1
            head = [(x, y), (x - 7 * s, y - 4), (x - 7 * s, y + 4)]
        p.setBrush(color)
        p.drawPolygon(QtGui.QPolygon([QtCore.QPoint(*q) for q in head]))


# @trace SPEC-TOOL-033 SPEC-TOOL-034 SPEC-TOOL-052
class ScenarioPanel(QtWidgets.QWidget):
    """シナリオを開き、実行・中止・結果の保存をする. 実行できない接続先では隠れる."""

    #: 実行を始めた（波形を流れる表示に戻すために使う）
    started = QtCore.Signal()

    def __init__(self, acquisition: Acquisition | None) -> None:
        """ボタンと図を並べる.

        Args:
            acquisition: 実行する相手（None なら隠したままにする）

        """
        super().__init__()
        self.acquisition = acquisition
        self.path: Path | None = None
        self.scenario: Scenario | None = None
        self.runner: ScenarioRunner | None = None
        self._stamp: tuple[int, int] | None = None  # 読んだときの、ファイルの時刻と大きさ
        self._checked_at = 0.0
        self._shown_steps: tuple[Step, ...] = ()
        self._target: str | None = None  # 一覧に出しているテンプレートの、接続先の種類

        column = QtWidgets.QVBoxLayout(self)
        column.setContentsMargins(0, 8, 0, 0)
        row = QtWidgets.QHBoxLayout()
        column.addLayout(row)
        self.template_box = QtWidgets.QComboBox()
        self.template_box.addItem("テンプレートを選ぶ")
        self.template_box.activated.connect(self._open_template)
        row.addWidget(self.template_box, stretch=1)
        self.copy_button = QtWidgets.QPushButton("複製して編集")
        self.copy_button.setToolTip(
            "今のシナリオを別のファイルに写して開く（エディタで直すと、自動で読み直す）"
        )
        self.copy_button.clicked.connect(self._ask_copy)
        row.addWidget(self.copy_button)
        row = QtWidgets.QHBoxLayout()
        column.addLayout(row)
        self.open_button = QtWidgets.QPushButton("シナリオを開く")
        self.open_button.clicked.connect(self._ask_open)
        self.run_button = QtWidgets.QPushButton("実行")
        self.run_button.clicked.connect(self.start)
        self.abort_button = QtWidgets.QPushButton("中止")
        self.abort_button.setToolTip("モータを止め、条件を始める前の値に戻す")
        self.abort_button.clicked.connect(lambda: self.abort(0.0))
        self.save_button = QtWidgets.QPushButton("結果を保存")
        self.save_button.setToolTip("段階に入った時刻と結果を CSV で保存する")
        self.save_button.clicked.connect(self._ask_save)
        for button in (self.open_button, self.run_button, self.abort_button, self.save_button):
            row.addWidget(button)
        self.title = QtWidgets.QLabel()  #: ファイル名と結果
        column.addWidget(self.title)
        self.note = QtWidgets.QLabel()  #: シナリオの説明
        self.note.setWordWrap(True)
        column.addWidget(self.note)
        self.message = QtWidgets.QLabel()  #: 書き方の誤りか、実行できなかった理由
        self.message.setWordWrap(True)
        self.message.setStyleSheet("color: #e53935")
        column.addWidget(self.message)
        self.diagram = DiagramView()
        self.scroll = QtWidgets.QScrollArea()
        self.scroll.setWidgetResizable(True)
        self.scroll.setWidget(self.diagram)
        column.addWidget(self.scroll, stretch=1)
        self.update_state()

    @property
    def running(self) -> bool:
        """実行中か（後始末を含む）."""
        return self.runner is not None and self.runner.running

    @property
    def progress(self) -> Progress | None:
        """最後の実行の進み具合（まだ実行していなければ None）."""
        return None if self.runner is None else self.runner.progress

    @property
    def steps(self) -> tuple[Step, ...]:
        """最後の実行で入った段階."""
        progress = self.progress
        return () if progress is None else progress.steps

    def set_acquisition(self, acquisition: Acquisition) -> None:
        """接続先を替え、実行の結果を消す（実行中なら、先に :meth:`abort` を呼んでおく）.

        Args:
            acquisition: 新しい取得スレッド

        """
        self.acquisition = acquisition
        self.runner = None
        self.update_state()

    def open(self, path: str | Path) -> None:
        """シナリオを読む. 誤りがあれば、理由を出して実行できないようにする.

        Args:
            path: シナリオのファイル

        """
        self.path = Path(path)
        self._read()
        self._select_template()
        self.update_state()

    def copy_to(self, path: str | Path) -> None:
        """今のシナリオを別のファイルに写して開く. 写せなければ、理由を出す.

        Args:
            path: 写す先

        """
        if self.path is None:
            return
        try:
            Path(path).write_bytes(self.path.read_bytes())
        except OSError as e:
            self.message.setText(f"複製できません: {e}")
            self.update_state()
            return
        self.open(path)

    def _list_templates(self) -> None:
        """今の接続先で実行できるテンプレートを、一覧に並べる."""
        assert self.acquisition is not None
        target = target_of(self.acquisition)
        if target == self._target:
            return
        self._target = target
        while self.template_box.count() > 1:
            self.template_box.removeItem(1)
        for t in templates():
            if target in t.targets:
                self.template_box.addItem(t.title, t)
                self.template_box.setItemData(
                    self.template_box.count() - 1, t.note, QtCore.Qt.ItemDataRole.ToolTipRole
                )
        self._select_template()

    def _select_template(self) -> None:
        """開いているファイルに、一覧の表示を合わせる（テンプレートでなければ、始めの行）."""
        paths = [self.template_box.itemData(i) for i in range(1, self.template_box.count())]
        found = [i for i, t in enumerate(paths, start=1) if t.path == self.path]
        self.template_box.setCurrentIndex(found[0] if found else 0)

    def _open_template(self, index: int) -> None:
        """一覧で選んだテンプレートを開く."""
        template: Template | None = self.template_box.itemData(index)
        if template is None:
            self._select_template()
        else:
            self.open(template.path)

    def _read(self) -> None:
        """ファイルを読み直す."""
        assert self.path is not None
        self._stamp = self._file_stamp()
        self.runner = None
        self.message.setText("")
        try:
            self.scenario = load(self.path)
        except ScenarioError as e:
            self.scenario = None
            self.message.setText(str(e))
        self.diagram.show_scenario(self.scenario)
        self._shown_steps = ()

    def _file_stamp(self) -> tuple[int, int] | None:
        """ファイルの時刻と大きさ（読めなければ None）."""
        assert self.path is not None
        try:
            stat = self.path.stat()
        except OSError:
            return None
        return stat.st_mtime_ns, stat.st_size

    def start(self) -> None:
        """実行を始める."""
        if self.scenario is None or self.acquisition is None or self.running:
            return
        self.message.setText("")
        self.acquisition.observing = True  # 観測を止めたままでは、きっかけを調べられない
        self.runner = ScenarioRunner(self.scenario, self.acquisition)
        self.runner.start()
        self.started.emit()
        self.update_state()

    def abort(self, timeout: float = 5.0) -> None:
        """実行中なら中止する.

        Args:
            timeout: 後始末を待つ時間の上限 [s]

        """
        if self.runner is not None and self.running:
            self.runner.abort(timeout)

    def save(self, path: str | Path) -> int:
        """段階に入った時刻と結果を保存する.

        Args:
            path: 保存先

        Returns:
            段階の数（実行していなければ 0 で、ファイルは作らない）

        """
        progress = self.progress
        return 0 if progress is None else save_steps(progress, path)

    def update_state(self) -> None:
        """操作できるか・今の段階・結果を最新にする（再描画のたびに呼ぶ）."""
        usable = self.acquisition is not None and (
            self.acquisition.motor is not None or self.acquisition.source.simulation
        )
        self.setVisible(usable)
        if not usable:
            return
        self._list_templates()
        running = self.running
        now = time.monotonic()
        if self.path is not None and not running and now - self._checked_at >= WATCH_PERIOD_S:
            self._checked_at = now
            if self._file_stamp() != self._stamp:
                self._read()
        self.template_box.setEnabled(not running)
        self.copy_button.setEnabled(self.path is not None and not running)
        self.open_button.setEnabled(not running)
        self.run_button.setEnabled(self.scenario is not None and not running)
        self.abort_button.setEnabled(running)
        self.save_button.setEnabled(self.runner is not None and not running)
        self.scroll.setVisible(self.scenario is not None)
        self.note.setText("" if self.scenario is None else self.scenario.note)
        self.note.setVisible(bool(self.note.text()))
        self._show_progress()
        self.message.setVisible(bool(self.message.text()))

    def _show_progress(self) -> None:
        """図の色と、結果の文字を合わせる."""
        name = "テストシナリオ" if self.path is None else self.path.name
        if self.scenario is not None and self.scenario.title:
            name = self.scenario.title
        progress = self.progress
        if progress is None:
            self.title.setText(f"<b>{name}</b>")
        else:
            color = RESULT_COLORS.get(progress.outcome, "")
            style = f' style="color: {color}"' if color else ""
            self.title.setText(f"<b>{name}</b>　<b{style}>{progress.outcome.value}</b>")
            self.message.setText(progress.message)
        if self.steps == self._shown_steps:
            return
        self._shown_steps = self.steps
        before = self.steps[-2].stage if len(self.steps) > 1 else ""
        self.diagram.failed_stage = before
        self.diagram.show_steps(self.steps)
        stage = before if self.diagram.current == FAILED else self.diagram.current
        box = self.diagram.box_of(stage)
        if box is not None:
            self.scroll.ensureVisible(0, box.top + box.height // 2, 0, 80)

    def _ask_open(self) -> None:
        """ファイルを選ばせて読む."""
        folder = "" if self.path is None else str(self.path.parent)
        path, _ = QtWidgets.QFileDialog.getOpenFileName(
            self, "テストシナリオを開く", folder, "Mermaid (*.mmd);;すべてのファイル (*)"
        )
        if path:
            self.open(path)

    def _ask_copy(self) -> None:
        """写す先を選ばせて、今のシナリオを複製する."""
        assert self.path is not None
        path, _ = QtWidgets.QFileDialog.getSaveFileName(
            self, "シナリオを複製", f"my_{self.path.name}", "Mermaid (*.mmd)"
        )
        if path:
            self.copy_to(path)

    def _ask_save(self) -> None:
        """保存先を選ばせて、結果を保存する."""
        path, _ = QtWidgets.QFileDialog.getSaveFileName(
            self, "シナリオの結果を CSV で保存", "scenario.csv", "CSV (*.csv)"
        )
        if path:
            self.save(path)
