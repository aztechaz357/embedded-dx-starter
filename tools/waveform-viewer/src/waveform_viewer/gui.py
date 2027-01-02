"""波形表示の画面（pyqtgraph + Qt）: 周波数・電圧・電流の 3 段グラフと状態の帯（SPEC-TOOL-001〜005）、操作パネル（SPEC-TOOL-009〜010）、記録と再生（SPEC-TOOL-011〜012）、設定値の表（SPEC-TOOL-015〜017）、変数の選択（SPEC-TOOL-018〜021）、1 ms ごとの記録（SPEC-TOOL-023〜024）、テストシナリオ（SPEC-TOOL-033〜034）、オシロスコープの操作（SPEC-TOOL-036〜040）、制御ブロック図（SPEC-TOOL-041）.

表示の判断はすべて :class:`waveform_viewer.display.DisplayController` が行い、この画面はその結果を描くだけにする。
"""

from __future__ import annotations

import time
from enum import Enum
from pathlib import Path

import numpy as np
import pyqtgraph as pg
from pyqtgraph.Qt import QtCore, QtWidgets

from waveform_viewer import commands, measure
from waveform_viewer.acquisition import Acquisition
from waveform_viewer.block_view import BlockView, ChipState
from waveform_viewer.blocks import diagram_for
from waveform_viewer.buffer import SampleBuffer
from waveform_viewer.captures import Capture, save_capture
from waveform_viewer.cursor_view import Channel, CursorPanel
from waveform_viewer.display import (
    DIVISIONS,
    MAX_TRIGGER_SPAN_S,
    MAX_WINDOW_S,
    MIN_TRIGGER_SPAN_S,
    MIN_WINDOW_S,
    REDRAW_PERIOD_S,
    SAMPLE_PERIOD_S,
    TIME_PER_DIV_S,
    DisplayController,
    Frame,
    Mode,
    Segment,
)
from waveform_viewer.parameters import CONTROL_MODE, CONTROL_MODES, Change, Parameter
from waveform_viewer.recording import DEFAULT_REPLAY_SPEED, FileSource, save_csv
from waveform_viewer.scenario_run import Step
from waveform_viewer.scenario_view import ScenarioPanel
from waveform_viewer.trigger import Slope, TriggerCondition, TriggerSource
from waveform_viewer.variables import Kind, Traces, Variable, save_traces
from waveform_viewer.wave_plots import WaveGraphics

#: 状態の帯の色（RGBA）
STATE_COLORS = {
    "STOP": (150, 150, 150, 40),
    "RUN": (60, 180, 75, 40),
    "FAULT": (230, 50, 50, 70),
}
#: 3 段のグラフ: (属性名, 縦軸の名前, 単位, 線の色)
PLOTS = (
    ("freq_hz", "出力周波数", "Hz", (31, 119, 180)),
    ("voltage_v", "出力電圧", "V", (255, 127, 14)),
    ("current_a", "出力電流", "A", (214, 39, 40)),
)
#: 過電流しきい値 [A]（SPEC-PROT-002。電流のグラフに破線で示す。設定値の一覧が届けば、その値に合わせる）
OC_THRESHOLD_A = 15.0
#: 再生の速さの選択肢: (表示, 実時間の倍率。0 は一度に読み込む)
REPLAY_SPEEDS = (("一括", 0.0), ("×1", 1.0), ("×2", 2.0), ("×5", 5.0), ("×10", 10.0))
#: 設定値の一覧を頼み直す間隔 [s]（シナリオなど、画面の外で変わった値も表に出すため）
PARAM_POLL_S = 1.0
#: 仮想モータの条件を変える時間の上限 [s]（MotorConsole.cs と同じ）
MAX_DURATION_S = 60.0
#: 設定値を変えた時刻の縦線の色
CHANGE_COLOR = (30, 130, 200)
#: 縦線に添える文字の色（波形と重なっても読めるように、黒い背景を付ける）
CHANGE_TEXT_COLOR = (150, 210, 255)
#: テストシナリオの段階が変わった時刻の縦線と、文字の色
STAGE_COLOR = (200, 160, 40)
STAGE_TEXT_COLOR = (255, 225, 120)
#: トリガの信号の選択肢: (表示, 信号)
TRIGGER_SOURCES = (
    ("FAULT", TriggerSource.FAULT),
    ("出力周波数", TriggerSource.FREQ),
    ("出力電圧", TriggerSource.VOLTAGE),
    ("出力電流", TriggerSource.CURRENT),
)
#: トリガの値の範囲
MAX_TRIGGER_LEVEL = 1000.0
#: ブロック図の高さの初期値 [画素]（図の元の高さに対する割合と、上限）
DIAGRAM_SCALE = 0.85
MAX_DIAGRAM_HEIGHT = 400
#: ウィンドウの大きさの初期値 [画素]（画面に入らなければ小さくする）
WINDOW_SIZE = (1360, 940)
#: 選んだ変数の線の色（選んだ順に使う。3 段のグラフの線と重ならない色にする）
TRACE_COLORS = (
    (44, 200, 120),
    (200, 120, 255),
    (255, 220, 60),
    (80, 220, 240),
    (255, 130, 190),
    (180, 180, 180),
    (170, 220, 90),
    (255, 170, 120),
)
#: 変数の線の書き方（色を使い切ったら、次の書き方にする）
TRACE_STYLES = (
    QtCore.Qt.PenStyle.SolidLine,
    QtCore.Qt.PenStyle.DashLine,
    QtCore.Qt.PenStyle.DotLine,
    QtCore.Qt.PenStyle.DashDotLine,
)
#: 変数の一覧の見出し（この順に並べる）
KIND_TITLES = {
    Kind.DIGITAL: "ディジタル信号",
    Kind.ANALOG: "アナログ信号",
    Kind.VARIABLE: "変数",
}
#: ディジタル信号のグラフを表す名前（ほかのグラフは単位で表す）
DIGITAL_PLOT = "digital"
#: ディジタル信号の 1 段の高さを 1 としたときの、波形の高さ（上に名前を書く余白を残す）
DIGITAL_HEIGHT = 0.6
#: 1 ms ごとの記録の線の色
CAPTURE_COLOR = (255, 255, 255)
#: 1 ms ごとの記録の線の書き方（拡大すると 1 ms ごとの点が見えるように、印を付ける）
CAPTURE_STYLE = {
    "pen": CAPTURE_COLOR,
    "symbol": "o",
    "symbolSize": 4,
    "symbolPen": None,
    "symbolBrush": CAPTURE_COLOR,
}
#: 1 ms ごとの記録の、判定の回数のグラフを置く行（選んだ変数のグラフより下にする）
CAPTURE_ROW = 20
#: ファイルの選択画面で使う絞り込み
CSV_FILTER = "CSV (*.csv);;すべてのファイル (*)"
PNG_FILTER = "PNG (*.png)"


class Optimize(Enum):
    """表示の最適化の種類（値は、画面に出す名前）."""

    BOTH = "縦軸と時間軸"
    VERTICAL = "縦軸だけ"
    TIME = "時間軸だけ（データ全体）"
    SYMMETRIC = "縦軸（0 を中心に上下対称）"
    THRESHOLD = "縦軸（過電流しきい値も入れる）"


#: 縦軸の合わせ方（時間軸だけの最適化では変えない）
VERTICAL_FITS = {
    Optimize.BOTH: measure.VerticalFit.DATA,
    Optimize.VERTICAL: measure.VerticalFit.DATA,
    Optimize.SYMMETRIC: measure.VerticalFit.SYMMETRIC,
    Optimize.THRESHOLD: measure.VerticalFit.THRESHOLD,
}


class StateBands:
    """1 つのグラフの背景に、状態の区間を色の帯として描く（帯の部品は使い回す）."""

    def __init__(self, plot: pg.PlotItem) -> None:
        """帯を描くグラフを決める.

        Args:
            plot: 帯を描くグラフ

        """
        self._plot = plot
        self._items: list[pg.LinearRegionItem] = []

    def show(self, segments: list[Segment]) -> None:
        """区間に合わせて帯を描き直す.

        Args:
            segments: 状態の区間（時刻の順）

        """
        while len(self._items) < len(segments):
            item = pg.LinearRegionItem(movable=False)
            item.setZValue(-10)
            for line in item.lines:
                line.setPen(pg.mkPen(None))
            self._plot.addItem(item, ignoreBounds=True)
            self._items.append(item)
        for item, seg in zip(self._items, segments, strict=False):
            item.setRegion((seg.start_s, seg.end_s))
            item.setBrush(pg.mkBrush(*STATE_COLORS.get(seg.state, (0, 0, 0, 0))))
            item.setVisible(True)
        for item in self._items[len(segments) :]:
            item.setVisible(False)

    @property
    def visible_count(self) -> int:
        """表示中の帯の数（テスト用）."""
        return sum(1 for i in self._items if i.isVisible())


# @trace SPEC-TOOL-009 SPEC-TOOL-010
class ControlPanel(QtWidgets.QWidget):
    """操作パネル: 運転（目標周波数）・停止・異常リセットと、負荷抵抗の変更を接続先に送る.

    負荷抵抗はシミュレーションの条件なので、シミュレータにつないでいるときだけ操作できる。
    ベクトル制御の仮想モータには負荷抵抗がないので、操作できない（負荷トルクは設定値の表で変える）。
    """

    def __init__(self, acquisition: Acquisition | None) -> None:
        """ボタンと入力欄を並べる.

        Args:
            acquisition: 指令を送る取得スレッド（None なら操作をすべて無効にする）

        """
        super().__init__()
        self.acquisition = acquisition
        row = QtWidgets.QHBoxLayout(self)
        row.setContentsMargins(0, 0, 0, 0)

        self.mode_combo = QtWidgets.QComboBox()  #: 制御方式（切り替えられる接続先だけに出す）
        for value, title in CONTROL_MODES.items():
            self.mode_combo.addItem(title, value)
        self.mode_combo.activated.connect(self._switch_mode)
        row.addWidget(self.mode_combo)
        row.addWidget(QtWidgets.QLabel("目標周波数 [Hz]"))
        self.freq_spin = QtWidgets.QDoubleSpinBox()
        self.freq_spin.setRange(0.1, commands.MAX_FREQ_HZ)
        self.freq_spin.setDecimals(1)
        self.freq_spin.setValue(50.0)
        row.addWidget(self.freq_spin)
        self.run_button = QtWidgets.QPushButton("運転")
        self.run_button.clicked.connect(lambda: self._send(commands.run(self.freq_spin.value())))
        row.addWidget(self.run_button)
        self.stop_button = QtWidgets.QPushButton("運転停止")
        self.stop_button.setToolTip("停止の指令を送り、モータを減速して止める（観測は続ける）")
        self.stop_button.setStyleSheet("QPushButton:enabled { color: #e53935; font-weight: bold }")
        self.stop_button.clicked.connect(lambda: self._send(commands.stop()))
        row.addWidget(self.stop_button)
        self.reset_button = QtWidgets.QPushButton("異常リセット")
        self.reset_button.clicked.connect(lambda: self._send(commands.reset()))
        row.addWidget(self.reset_button)

        row.addSpacing(24)
        self.load_label = QtWidgets.QLabel("負荷抵抗 [Ω]")
        row.addWidget(self.load_label)
        self.load_spin = QtWidgets.QDoubleSpinBox()
        self.load_spin.setRange(commands.MIN_LOAD_OHM, commands.MAX_LOAD_OHM)
        self.load_spin.setDecimals(1)
        self.load_spin.setValue(20.0)
        row.addWidget(self.load_spin)
        self.load_button = QtWidgets.QPushButton("変更")
        self.load_button.clicked.connect(lambda: self._send(commands.load(self.load_spin.value())))
        row.addWidget(self.load_button)

        self.message = QtWidgets.QLabel()  #: 最後に送った指令、または送れなかった理由
        row.addWidget(self.message)
        row.addStretch(1)
        self.update_enabled()

    @property
    def simulation(self) -> bool:
        """シミュレータにつないでいるか（負荷抵抗を変えられるか）."""
        return self.acquisition is not None and self.acquisition.source.simulation

    def update_enabled(self) -> None:
        """接続先に合わせてボタンの有効・無効を切り替える（再描画のたびに呼ぶ）."""
        can = self.acquisition is not None and self.acquisition.source.can_send
        for w in (self.freq_spin, self.run_button, self.stop_button, self.reset_button):
            w.setEnabled(can)
        self._update_mode(can)
        vector = (
            self.acquisition is not None and self.acquisition.parameters.get("load_nm") is not None
        )
        sim = can and self.simulation and not vector
        board = self.acquisition is not None and self.acquisition.motor is not None
        for w in (self.load_label, self.load_spin, self.load_button):
            w.setEnabled(sim)
            w.setVisible(not board)  # 仮想評価ボードの負荷は、設定値の表の負荷トルクで変える
        if self.acquisition is not None and not self.acquisition.source.simulation:
            self.load_button.setToolTip(
                "実機につないでいるときは、シミュレーションの条件は変えられません"
            )
        elif vector:
            self.load_button.setToolTip("ベクトル制御では、設定値の表の「負荷トルク」を使います")

    # @trace SPEC-TOOL-042
    def _update_mode(self, can: bool) -> None:
        """今の制御方式と、切り替えられるかを出す（切り替えられない接続先では隠す）."""
        store = None if self.acquisition is None else self.acquisition.parameters
        mode = None if store is None else store.control_mode
        self.mode_combo.setVisible(mode is not None)
        if self.acquisition is None or store is None or mode is None:
            return
        latest = self.acquisition.latest
        stopped = latest is not None and latest.state == "STOP"
        self.mode_combo.setEnabled(can and stopped)
        self.mode_combo.setToolTip(
            "制御方式を切り替える" if stopped else "制御方式は、STOP のときだけ切り替えられます"
        )
        if not self.mode_combo.view().isVisible():  # 選んでいる途中では動かさない
            self.mode_combo.setCurrentIndex(self.mode_combo.findData(mode))
        result = store.result(CONTROL_MODE)
        if result is not None and not result.ok:
            self.message.setText(result.text)

    # @trace SPEC-TOOL-042
    def _switch_mode(self) -> None:
        """選んだ制御方式を接続先に伝える."""
        self._send(commands.set_param(CONTROL_MODE, self.mode_combo.currentData()))

    def _send(self, line: str) -> None:
        """指令を送り、結果を表示する.

        Args:
            line: 指令（改行なし）

        """
        if self.acquisition is None:
            return
        try:
            self.acquisition.send(line)
        except ConnectionError as e:
            self.message.setText(f"送信できません: {e}")
            return
        self.message.setText(f"送信: {line}")


class ParameterRow:
    """設定値の表の 1 行分の部品."""

    def __init__(
        self, panel: ParameterPanel, row: int, param: Parameter, owner: Acquisition
    ) -> None:
        """部品を作り、表の row 行目に置く.

        Args:
            panel: 置く先
            row: 行の番号
            param: 設定値
            owner: 設定値を持つ接続先（ファームウェアか仮想モータ）

        """
        self.name = param.name
        self.owner = owner
        self.value = QtWidgets.QLabel()
        self.edit = QtWidgets.QLineEdit(f"{param.value:g}")
        self.edit.setFixedWidth(72)
        self.edit.returnPressed.connect(lambda: panel.apply(self.name))
        self.button = QtWidgets.QPushButton("変更")
        self.button.clicked.connect(lambda: panel.apply(self.name))
        self.restore = QtWidgets.QPushButton("標準")
        self.restore.setToolTip("つないだときの値に戻す")
        self.restore.clicked.connect(lambda: panel.restore(self.name))
        for button in (self.button, self.restore):
            button.setMaximumWidth(56)
        self.range = QtWidgets.QLabel()
        self.result = QtWidgets.QLabel()
        self.result.setWordWrap(True)
        name = QtWidgets.QLabel(param.label)
        name.setToolTip(param.name)
        cells = (name, self.value, self.edit, self.button, self.restore)
        for col, w in enumerate(cells):
            panel.grid.addWidget(w, 2 * row, col)
        panel.grid.addWidget(self.range, 2 * row + 1, 0, 1, 2)
        panel.grid.addWidget(self.result, 2 * row + 1, 2, 1, 3)


# @trace SPEC-TOOL-015 SPEC-TOOL-017
class ParameterPanel(QtWidgets.QScrollArea):
    """設定値の表: 今の値と範囲を出し、新しい値を接続先に送る. 対応していない接続先では隠れる.

    仮想評価ボードにつないだときは、仮想モータの条件（負荷トルク・ノイズ・故障など）を、区切りの下に並べる。
    """

    def __init__(self, acquisition: Acquisition | None) -> None:
        """空の表を作る（行は、一覧が届いてから作る）.

        Args:
            acquisition: 指令を送る取得スレッド（None なら隠したままにする）

        """
        super().__init__()
        self.acquisition = acquisition
        self.rows: dict[str, ParameterRow] = {}
        #: 仮想モータの条件を変える時間（仮想評価ボードにつないだときだけ）
        self.duration: QtWidgets.QDoubleSpinBox | None = None
        self._polled_at: dict[
            str, float
        ] = {}  # 一覧を最後に頼んだ時刻（ファームウェア・仮想モータ）
        self.setWidgetResizable(True)
        self.setMinimumWidth(400)
        body = QtWidgets.QWidget()
        outer = QtWidgets.QVBoxLayout(body)
        outer.addWidget(QtWidgets.QLabel("<b>設定値</b>（変えた値は保存されません）"))
        self.grid = QtWidgets.QGridLayout()
        outer.addLayout(self.grid)
        self.motor_message = QtWidgets.QLabel()  #: 仮想モータとつながっていない理由
        self.motor_message.setWordWrap(True)
        self.motor_message.setStyleSheet("color: #e53935")
        outer.addWidget(self.motor_message)
        outer.addStretch(1)
        self.setWidget(body)
        self.setVisible(False)

    def set_acquisition(self, acquisition: Acquisition) -> None:
        """接続先を替え、表を空に戻す.

        Args:
            acquisition: 新しい取得スレッド

        """
        self.acquisition = acquisition
        self._polled_at = {}
        self._clear()

    def _clear(self) -> None:
        """行をすべて消す."""
        while (item := self.grid.takeAt(0)) is not None:
            item.widget().hide()  # 消えるまでの間、新しい欄に重ねない
            item.widget().deleteLater()
        self.rows = {}
        self.duration = None

    def apply(self, name: str) -> None:
        """入力欄の値を送る. 範囲の外なら、送らずに理由を出す.

        Args:
            name: 設定値の名前

        """
        timed = self.duration is not None and self.rows[name].owner is not self.acquisition
        duration = self.duration.value() if timed and self.duration is not None else 0.0
        self._send(name, self.rows[name].edit.text().strip(), duration)

    def restore(self, name: str) -> None:
        """つないだときの値に戻す.

        Args:
            name: 設定値の名前

        """
        value = self.rows[name].owner.parameters.default(name)
        if value is not None:
            self.rows[name].edit.setText(f"{value:g}")
            self._send(name, f"{value:g}")

    def _send(self, name: str, text: str, duration_s: float = 0.0) -> None:
        """値を調べて送り、断られたら理由を残す."""
        owner = self.rows[name].owner
        store = owner.parameters
        param = store.get(name)
        if param is None:
            return
        try:
            owner.send(commands.set_param(name, param.parse(text), duration_s))
            owner.request_parameters()  # ほかの設定値の範囲も変わることがある
        except (commands.CommandError, ConnectionError) as e:
            store.reject(name, str(e))
        self.update_rows(None)

    def _poll(self, key: str, owner: Acquisition) -> None:
        """設定値の一覧を頼む. 返事のない接続先（対応していない sim_inv）には、つないだときの 1 回だけ頼む.

        Args:
            key: 頼んだ時刻を覚えておく名前
            owner: 頼む相手

        """
        if not owner.can_query:
            return
        now, last = time.monotonic(), self._polled_at.get(key)
        if last is None or (owner.parameters.parameters and now - last >= PARAM_POLL_S):
            self._polled_at[key] = now
            owner.request_parameters()

    def _build(self, board: tuple[Parameter, ...], motor: tuple[Parameter, ...]) -> None:
        """行を作り直す（仮想モータの行は、区切りの下に置く）."""
        assert self.acquisition is not None
        self._clear()
        for i, p in enumerate(board):
            self.rows[p.name] = ParameterRow(self, i, p, self.acquisition)
        if motor:
            assert self.acquisition.motor is not None
            title = QtWidgets.QLabel("<b>仮想モータ</b>")
            self.grid.addWidget(title, 2 * len(board), 0, 1, 2)
            self.duration = QtWidgets.QDoubleSpinBox()
            self.duration.setRange(0.0, MAX_DURATION_S)
            self.duration.setDecimals(3)
            self.duration.setSingleStep(0.1)
            self.duration.setSuffix(" s 間だけ")
            self.duration.setSpecialValueText("戻さない")
            self.duration.setToolTip("「変更」の後、この時間が過ぎたら元の値に戻す")
            self.grid.addWidget(self.duration, 2 * len(board), 2, 1, 3)
            for i, p in enumerate(motor, start=len(board) + 1):
                self.rows[p.name] = ParameterRow(self, i, p, self.acquisition.motor)

    # @trace SPEC-TOOL-026
    def _show_motor_state(self, motor: Acquisition | None) -> None:
        """仮想モータとつながっていなければ、理由を出す."""
        text = ""
        if motor is not None and not motor.running:
            text = "仮想モータにつながっていないので、負荷トルクなどを変えられません"
            if motor.error is not None:
                text += f"（{motor.error}）"
        self.motor_message.setText(text)
        self.motor_message.setVisible(bool(text))

    def update_rows(self, state: str | None) -> None:
        """今の値・範囲・結果を出し直す（再描画のたびに呼ぶ）.

        Args:
            state: 最新の状態（STOP / RUN / FAULT）。None なら、入力できるかは変えない

        """
        if self.acquisition is None:
            return
        motor = self.acquisition.motor
        self._poll("board", self.acquisition)
        # 制御方式は、操作パネルで切り替える
        on_board = tuple(
            p for p in self.acquisition.parameters.parameters if p.name != CONTROL_MODE
        )
        on_motor: tuple[Parameter, ...] = ()
        if motor is not None:
            self._poll("motor", motor)
            on_motor = motor.parameters.parameters
        params = (*on_board, *on_motor)
        if [p.name for p in params] != list(self.rows):
            self._build(on_board, on_motor)
        self._show_motor_state(motor)
        self.setVisible(bool(params) or motor is not None)
        for p in params:
            row = self.rows[p.name]
            can = row.owner.source.can_send and (row.owner is not motor or row.owner.running)
            row.value.setText(f"{p.value:g} {p.unit}".strip())
            note = "・STOP のときだけ" if p.stop_only else ""
            row.range.setText(f"<small>{p.range_text}{note}</small>")
            result = row.owner.parameters.result(p.name)
            if result is not None:
                row.result.setText(result.text)
                row.result.setStyleSheet("" if result.ok else "color: #e53935")
            if state is not None:
                for w in (row.edit, row.button, row.restore):
                    w.setEnabled(can and (state == "STOP" or not p.stop_only))


# @trace SPEC-TOOL-023 SPEC-TOOL-024
class CapturePanel(QtWidgets.QWidget):
    """1 ms ごとの記録の操作: 始める・今を記録・CSV 保存. 記録ができない接続先では隠れる."""

    def __init__(self, acquisition: Acquisition | None) -> None:
        """ボタンを並べる.

        Args:
            acquisition: 指令を送る取得スレッド（None なら隠したままにする）

        """
        super().__init__()
        self.acquisition = acquisition
        self._synced = False
        column = QtWidgets.QVBoxLayout(self)
        column.setContentsMargins(0, 12, 0, 0)
        self.check = QtWidgets.QCheckBox("1 ms の記録")
        self.check.setToolTip("FAULT になると、その前 400 ms と後 100 ms の電流が自動で届く")
        self.check.clicked.connect(self._switch)
        column.addWidget(self.check)
        self.now_button = QtWidgets.QPushButton("今を記録")
        self.now_button.setToolTip("押した時刻の前 400 ms と後 100 ms の電流を送らせる")
        self.now_button.clicked.connect(lambda: self._send("now"))
        column.addWidget(self.now_button)
        self.save_button = QtWidgets.QPushButton("記録を CSV 保存")
        self.save_button.setToolTip("届いた 1 ms ごとの記録をすべて保存する")
        column.addWidget(self.save_button)
        self.message = QtWidgets.QLabel()  #: 受信の進み具合か、断られた理由
        self.message.setWordWrap(True)
        column.addWidget(self.message)
        self.setVisible(False)

    def set_acquisition(self, acquisition: Acquisition) -> None:
        """接続先を替え、始めていない状態に戻す.

        Args:
            acquisition: 新しい取得スレッド

        """
        self.acquisition = acquisition
        self._synced = False
        self.check.setChecked(False)

    def _switch(self, checked: bool) -> None:
        """記録を始めるか、やめる. 送れなければチェックを戻す."""
        if not self._send("on" if checked else "off"):
            self.check.setChecked(not checked)

    def _send(self, word: str) -> bool:
        """指令を送る. 送れたかを返す."""
        assert self.acquisition is not None
        try:
            self.acquisition.send(commands.capture(word))
        except ConnectionError:
            return False
        return True

    def update_state(self) -> None:
        """操作できるかと、受信の進み具合を最新にする（再描画のたびに呼ぶ）."""
        if self.acquisition is None:
            return
        store = self.acquisition.captures
        can = self.acquisition.source.can_send
        if store.supported and not self._synced:
            # ボードに、前につないだときの設定が残っていることがある
            self._synced = self._send("on" if self.check.isChecked() else "off")
        self.check.setEnabled(can)
        self.now_button.setEnabled(can and store.enabled)
        self.save_button.setEnabled(store.latest is not None)
        self.message.setText(store.message)
        self.setVisible(store.supported)


# @trace SPEC-TOOL-023
class CaptureCurves:
    """1 ms ごとの記録の線. 電流は電流のグラフに重ね、過電流の判定が続いた回数は下にグラフを足す."""

    def __init__(self, graphics: WaveGraphics, plots: list[pg.PlotItem]) -> None:
        """描く先を決める.

        Args:
            graphics: グラフを並べる部品
            plots: いつも出ている 3 段のグラフ（PLOTS の順）

        """
        self._graphics = graphics
        self._first = plots[0]
        self._shown: Capture | None = None
        self.count_plot: pg.PlotItem | None = None  #: 回数のグラフ（記録があるときだけ）
        self.count_curve: pg.PlotDataItem | None = None  #: 回数の線
        self.current_curve = plots[-1].plot(**CAPTURE_STYLE)  #: 電流の線

    def show(self, capture: Capture | None) -> bool:
        """記録を描く（変わっていなければ何もしない）.

        Args:
            capture: 記録（None なら消す）

        Returns:
            グラフを足したか、消したか

        """
        if capture is self._shown:
            return False
        changed = (capture is None) != (self._shown is None)
        self._shown = capture
        if capture is None:
            self.current_curve.setData([], [])
            self._graphics.removeItem(self.count_plot)
            self.count_plot = self.count_curve = None
            return True
        if self.count_plot is None:
            self.count_plot = self._graphics.add_wave_plot(CAPTURE_ROW)
            self.count_plot.setLabel("left", "判定の回数")
            self.count_plot.setXLink(self._first)
            self.count_curve = self.count_plot.plot(**CAPTURE_STYLE)
        self.current_curve.setData(capture.time_s, capture.current_a)
        assert self.count_curve is not None
        self.count_curve.setData(capture.time_s, capture.oc_count)
        return changed


# @trace SPEC-TOOL-018 SPEC-TOOL-021
class VariablePanel(QtWidgets.QScrollArea):
    """変数の一覧: チェックした変数を接続先に伝える. 対応していない接続先では隠れる.

    いつも 3 段のグラフに出ている変数は、チェックが付いたまま操作できない。
    """

    def __init__(self, acquisition: Acquisition | None) -> None:
        """空の一覧を作る（欄は、一覧が届いてから作る）.

        Args:
            acquisition: 指令を送る取得スレッド（None なら隠したままにする）

        """
        super().__init__()
        self.acquisition = acquisition
        self.checks: dict[str, QtWidgets.QCheckBox] = {}
        self._requested = False
        self._resets = 0
        self.setWidgetResizable(True)
        self.setMinimumWidth(220)
        body = QtWidgets.QWidget()
        outer = QtWidgets.QVBoxLayout(body)
        self.title = QtWidgets.QLabel()  #: 見出しと、選べる数
        outer.addWidget(self.title)
        self.box = QtWidgets.QVBoxLayout()
        outer.addLayout(self.box)
        buttons = QtWidgets.QHBoxLayout()
        self.all_button = QtWidgets.QPushButton("すべて選ぶ")
        self.all_button.setToolTip("選べる数まで、上から順に選ぶ")
        self.all_button.clicked.connect(lambda: self._check_all(True))
        self.none_button = QtWidgets.QPushButton("すべて外す")
        self.none_button.clicked.connect(lambda: self._check_all(False))
        buttons.addWidget(self.all_button)
        buttons.addWidget(self.none_button)
        outer.addLayout(buttons)
        self.period_combo = QtWidgets.QComboBox()  #: 変数を出す間隔
        self.period_combo.setToolTip("選んだ変数を出す間隔。3 段のグラフの値は、いつも 10 ms ごと")
        self.period_combo.activated.connect(self._send_period)
        outer.addWidget(self.period_combo)
        self.save_button = QtWidgets.QPushButton("変数を CSV 保存")
        self.save_button.setToolTip("選んだ変数の、表示中の範囲を保存する")
        outer.addWidget(self.save_button)
        self.message = QtWidgets.QLabel()
        self.message.setWordWrap(True)
        outer.addWidget(self.message)
        self.capture = CapturePanel(acquisition)  #: 1 ms ごとの記録の操作
        outer.addWidget(self.capture)
        outer.addStretch(1)
        self.setWidget(body)
        self.setVisible(False)

    def set_acquisition(self, acquisition: Acquisition) -> None:
        """接続先を替え、一覧を空に戻す.

        Args:
            acquisition: 新しい取得スレッド

        """
        self.acquisition = acquisition
        self._requested = False
        self._resets = acquisition.variables.resets
        self.capture.set_acquisition(acquisition)
        self.message.setText("")
        self._build(())

    def _build(self, variables: tuple[Variable, ...]) -> None:
        """欄を、種類ごとに見出しを付けて作り直す."""
        while (item := self.box.takeAt(0)) is not None:
            item.widget().hide()  # 消えるまでの間、新しい欄に重ねない
            item.widget().deleteLater()
        self.checks = {}
        always = {attr: label for attr, label, _, _ in PLOTS}
        for v in variables:
            unit = f" [{v.unit}]" if v.unit else ""
            check = QtWidgets.QCheckBox(always.get(v.name, v.label) + unit)
            check.setToolTip(v.name)
            if v.name in always:
                check.setChecked(True)
                check.setEnabled(False)
            else:
                check.clicked.connect(self._send)
            self.checks[v.name] = check
        for kind, title in KIND_TITLES.items():
            names = [v.name for v in variables if v.kind is kind]
            if names:
                self.box.addWidget(QtWidgets.QLabel(f"<b>{title}</b>"))
            for name in names:
                self.box.addWidget(self.checks[name])

    # @trace SPEC-TOOL-041
    def toggle(self, name: str) -> None:
        """変数を 1 つ選ぶか外す（ブロック図から使う）. 選べる数を超えるときは、理由を出す.

        Args:
            name: 変数の名前

        """
        check = self.checks.get(name)
        if check is None:
            return
        if check.isEnabled():
            check.click()
        elif self.acquisition is not None and self.acquisition.source.can_send:
            self.message.setText(f"選べるのは {self.acquisition.variables.limit} 個までです")

    def _check_all(self, checked: bool) -> None:
        """すべての変数を、選べる数まで選ぶか、すべて外して、接続先に伝える."""
        assert self.acquisition is not None
        always = {attr for attr, *_ in PLOTS}
        free = [c for n, c in self.checks.items() if n not in always]
        for i, check in enumerate(free):
            check.setChecked(checked and i < self.acquisition.variables.limit)
        self._send()

    def _send_period(self) -> None:
        """選んだ間隔を接続先に伝える."""
        self._send_line(commands.period(self.period_combo.currentData()))

    def _show_periods(self) -> None:
        """間隔の選択肢と、接続先が受け付けた間隔を出す（選べなければ隠す）."""
        assert self.acquisition is not None
        store, combo = self.acquisition.variables, self.period_combo
        periods = store.periods
        if [combo.itemData(i) for i in range(combo.count())] != list(periods):
            combo.clear()
            for ms in periods:
                combo.addItem(f"{ms} ms ごとに計測", ms)
        combo.setVisible(len(periods) > 1)
        combo.setEnabled(self.acquisition.source.can_send)
        if not combo.view().isVisible():  # 選んでいる途中では動かさない
            combo.setCurrentIndex(combo.findData(store.period_ms))

    def _chosen(self) -> list[str]:
        """チェックの付いた、選べる変数の名前."""
        always = {attr for attr, *_ in PLOTS}
        return [n for n, c in self.checks.items() if c.isChecked() and n not in always]

    # @trace SPEC-TOOL-051
    def show_selected(self) -> None:
        """接続先が受け付けた選択に、チェックを合わせる（シナリオが変数を選んだときに使う）."""
        if self.acquisition is None:
            return
        always = {attr for attr, *_ in PLOTS}
        selected = self.acquisition.variables.selected
        for name, check in self.checks.items():
            if name not in always:
                check.setChecked(name in selected)

    def _send(self) -> None:
        """今のチェックを接続先に伝える."""
        self._send_line(commands.watch(self._chosen()))

    def _send_line(self, line: str) -> None:
        """指令を送る. 送れなければ理由を出す."""
        assert self.acquisition is not None
        self.message.setText("")
        try:
            self.acquisition.send(line)
        except ConnectionError as e:
            self.message.setText(str(e))

    def update_list(self) -> None:
        """一覧と、操作できるかを最新にする（再描画のたびに呼ぶ）."""
        if self.acquisition is None:
            return
        source, store = self.acquisition.source, self.acquisition.variables
        if self.acquisition.can_query and not self._requested:
            self._requested = True
            self.acquisition.request_variables()
        variables = store.variables
        if self._resets != store.resets or [v.name for v in variables] != list(self.checks):
            self._resets = store.resets
            self._build(variables)
            if variables and not source.simulation:
                self._send()  # ボードに、前につないだときの選択が残っていることがある
        self.setVisible(bool(variables))
        self.title.setText(f"<b>観測する信号</b>（{store.limit} 個まで選べます）")
        self._show_periods()
        if store.error:
            self.message.setText(store.error)
        chosen = self._chosen()
        always = {attr for attr, *_ in PLOTS}
        for name, check in self.checks.items():
            if name not in always:
                full = len(chosen) >= store.limit and not check.isChecked()
                check.setEnabled(source.can_send and not full)
        self.all_button.setEnabled(source.can_send)
        self.none_button.setEnabled(source.can_send)
        self.save_button.setEnabled(bool(store.selected))
        self.capture.update_state()


# @trace SPEC-TOOL-019
class TraceCurves:
    """選んだ変数の線. 単位が同じグラフがあれば重ね、なければ下にグラフを足す.

    ディジタル信号は、0 と 1 の線が重なって読めなくならないように、1 つのグラフの中で段を分ける。
    """

    def __init__(self, graphics: WaveGraphics, plots: list[pg.PlotItem]) -> None:
        """描く先を決める.

        Args:
            graphics: グラフを並べる部品
            plots: いつも出ている 3 段のグラフ（PLOTS の順）

        """
        self._graphics = graphics
        self._first = plots[0]
        self._base = {unit: plot for (_, _, unit, _), plot in zip(PLOTS, plots, strict=True)}
        self._layout: tuple[Variable, ...] = ()
        self.extra: dict[str, pg.PlotItem] = {}  #: 足したグラフ（単位ごと。ディジタル信号は 1 つ）
        self._slots: dict[str, int] = {}  # 線の色と書き方の番号（選んでいる間は変えない）
        self._lanes: dict[str, int] = {}  # ディジタル信号の段（下から 0、1、…）
        self.curves: dict[str, pg.PlotDataItem] = {}  #: 変数の線（名前ごと）

    def arrange(self, shown: tuple[Variable, ...]) -> bool:
        """選んだ変数に合わせて、グラフと線を作り直す（変わっていなければ何もしない）.

        Args:
            shown: 選んだ変数

        Returns:
            作り直したか

        """
        if shown == self._layout:
            return False
        self._layout = shown
        for plot in self._base.values():
            for curve in self.curves.values():
                if curve in plot.items:
                    plot.removeItem(curve)
            if plot.legend is not None:
                plot.scene().removeItem(plot.legend)
                plot.legend = None
        for plot in self.extra.values():
            self._graphics.removeItem(plot)
        self.extra, self.curves = {}, {}
        names = [v.name for v in shown]
        self._slots = {n: i for n, i in self._slots.items() if n in names}
        free = (i for i in range(len(names)) if i not in self._slots.values())
        for name in [n for n in names if n not in self._slots]:
            self._slots[name] = next(free)
        digital = [v for v in shown if v.kind is Kind.DIGITAL]
        self._lanes = {v.name: len(digital) - 1 - i for i, v in enumerate(digital)}
        if digital:
            self._add_digital_plot(digital)
        for v in shown:
            index = self._slots[v.name]
            style = TRACE_STYLES[index // len(TRACE_COLORS) % len(TRACE_STYLES)]
            pen = pg.mkPen(TRACE_COLORS[index % len(TRACE_COLORS)], width=2, style=style)
            if v.name in self._lanes:
                self.curves[v.name] = self.extra[DIGITAL_PLOT].plot(pen=pen, name=v.label)
                continue
            plot = self._base.get(v.unit) or self.extra.get(v.unit) or self._add_plot(v.unit)
            if plot.legend is None:
                plot.addLegend(offset=(-10, 10))
            self.curves[v.name] = plot.plot(pen=pen, name=v.label)
            # 線が多いときに、凡例がグラフからはみ出さないようにする
            plot.legend.setColumnCount((len(plot.legend.items) + 2) // 3)
        return True

    def _add_digital_plot(self, digital: list[Variable]) -> None:
        """ディジタル信号のグラフを足し、段ごとに名前と 0・1 の目盛りを付ける."""
        plot = self._add_plot(DIGITAL_PLOT)
        plot.setLabel("left", "0 / 1")
        plot.showGrid(x=True, y=False, alpha=0.3)
        self.fit_digital()
        ticks = []
        for v in digital:
            lane = self._lanes[v.name]
            ticks += [(lane, "0"), (lane + DIGITAL_HEIGHT, "1")]
            line = pg.InfiniteLine(
                pos=lane,
                angle=0,
                pen=pg.mkPen((110, 110, 110), width=1),
                label=v.label,
                labelOpts={"position": 0.0, "anchors": [(0, 1), (0, 1)], "color": (220, 220, 220)},
            )
            plot.addItem(line)
        plot.getAxis("left").setTicks([ticks])

    def fit_digital(self) -> None:
        """ディジタル信号のグラフがあれば、縦軸をすべての段が入る範囲にする."""
        plot = self.extra.get(DIGITAL_PLOT)
        if plot is not None:
            plot.setYRange(0, len(self._lanes), padding=0.02)

    def _add_plot(self, unit: str) -> pg.PlotItem:
        """単位のグラフを、一番下に足す."""
        plot = self._graphics.add_wave_plot(len(self._base) + len(self.extra))
        plot.setLabel("left", f"[{unit}]" if unit else "値")
        plot.setClipToView(True)
        plot.setDownsampling(auto=True, mode="peak")
        plot.setXLink(self._first)
        self.extra[unit] = plot
        return plot

    def show(self, traces: Traces) -> None:
        """波形を描く.

        Args:
            traces: 選んだ変数の波形

        """
        if not self.curves:
            return
        time_s, rows = measure.break_gaps(traces.time_s, traces.values, SAMPLE_PERIOD_S)
        for name, curve in self.curves.items():
            if name in traces.names:
                values = rows[:, traces.names.index(name)]
                if name in self._lanes:
                    values = self._lanes[name] + DIGITAL_HEIGHT * values
                curve.setData(time_s, values, connect="finite")


# @trace SPEC-TOOL-016
class ChangeMarks:
    """設定値や段階が変わった時刻に、すべてのグラフへ縦線を引く（1 段目に内容を書く）."""

    def __init__(
        self,
        plots: list[pg.PlotItem],
        color: tuple[int, int, int] = CHANGE_COLOR,
        text_color: tuple[int, int, int] = CHANGE_TEXT_COLOR,
        top: float = 0.95,
    ) -> None:
        """線を引くグラフを決める.

        Args:
            plots: グラフ（上から順）
            color: 線の色
            text_color: 文字の色
            top: 文字の高さ（0 が下の端、1 が上の端）

        """
        self._plots = plots
        self._color = color
        self._text_color = text_color
        self._top = top
        self._shown: tuple[Change | Step, ...] = ()
        self._lines: list[tuple[pg.PlotItem, pg.InfiniteLine]] = []

    def set_plots(self, plots: list[pg.PlotItem]) -> None:
        """線を引くグラフを替えるて、線を引き直す.

        Args:
            plots: グラフ（上から順。1 段目は替えない）

        """
        shown = self._shown
        self.show(())
        self._plots = plots
        self.show(shown)

    def show(self, changes: tuple[Change | Step, ...]) -> None:
        """変更の記録に合わせて、線を引き直す（変わっていなければ何もしない）.

        Args:
            changes: 反映された変更か、入った段階

        """
        if changes == self._shown:
            return
        for plot, line in self._lines:
            plot.removeItem(line)
        self._lines = []
        self._shown = changes
        pen = pg.mkPen(self._color, width=1, style=QtCore.Qt.PenStyle.DashLine)
        for i, change in enumerate(changes):
            for plot in self._plots:
                first = plot is self._plots[0]
                # 続けて変えたときに文字が重ならないよう、高さを 3 段に分ける
                opts = {
                    "color": self._text_color,
                    "fill": (0, 0, 0, 200),
                    "position": self._top - 0.12 * (i % 3),
                    "anchors": [(0, 0.5)] * 2,
                }
                line = pg.InfiniteLine(
                    pos=change.time_s,
                    angle=90,
                    pen=pen,
                    label=change.text if first else None,
                    labelOpts=opts if first else None,
                )
                plot.addItem(line, ignoreBounds=True)
                self._lines.append((plot, line))

    @property
    def count(self) -> int:
        """引いている線の数（すべてのグラフの合計。テスト用）."""
        return len(self._lines)


# @trace SPEC-TOOL-001 SPEC-TOOL-002 SPEC-TOOL-003 SPEC-TOOL-004 SPEC-TOOL-005 SPEC-TOOL-011 SPEC-TOOL-012
class WaveformWindow(QtWidgets.QMainWindow):
    """波形表示のメインウィンドウ."""

    def __init__(
        self,
        controller: DisplayController,
        acquisition: Acquisition | None = None,
        replay_speed: float = DEFAULT_REPLAY_SPEED,
    ) -> None:
        """画面を組み立てる（タイマーは start() で動かす）.

        Args:
            controller: 表示の判断
            acquisition: 取得スレッド（状態表示と終了の検出に使う。None なら表示しない）
            replay_speed: 記録を読み込むときの再生の速さの初期値（選択肢にない値は ×1）

        """
        super().__init__()
        self.controller = controller
        self.acquisition = acquisition
        self.last_frame: Frame | None = None  #: 最後に描いた内容（CSV の保存に使う）
        room = self.screen().availableGeometry()
        self.resize(min(WINDOW_SIZE[0], room.width()), min(WINDOW_SIZE[1], room.height()))
        #: 最適化で選んだ縦軸の合わせ方（None なら自動. しきい値の線なども入る）
        self.vertical_fit: measure.VerticalFit | None = None
        self._ticks: tuple[object, ...] = ()  # 時間軸の目盛りを最後に決めたときの条件
        self._update_title()

        central = QtWidgets.QWidget()
        layout = QtWidgets.QVBoxLayout(central)
        layout.addLayout(self._build_toolbar())
        layout.addLayout(self._build_trigger_bar())
        self.control_panel = ControlPanel(acquisition)
        layout.addWidget(self.control_panel)
        self.graphics = WaveGraphics()
        self.graphics.box_started.connect(self._on_box_started)
        self.parameter_panel = ParameterPanel(acquisition)
        split = QtWidgets.QSplitter()
        self.variable_panel = VariablePanel(acquisition)
        self.variable_panel.save_button.clicked.connect(self._ask_save_variables)
        self.variable_panel.capture.save_button.clicked.connect(self._ask_save_capture)
        split.addWidget(self.variable_panel)
        split.addWidget(self.graphics)
        self.scenario_panel = ScenarioPanel(acquisition)
        self.scenario_panel.started.connect(self._on_scenario_started)
        self.side = QtWidgets.QSplitter(QtCore.Qt.Orientation.Vertical)
        self.side.addWidget(self.parameter_panel)
        self.side.addWidget(self.scenario_panel)
        split.addWidget(self.side)
        split.setStretchFactor(1, 1)
        layout.addWidget(split, stretch=1)
        self.cursor_panel = CursorPanel()
        layout.addWidget(self.cursor_panel)
        self.status = QtWidgets.QLabel()
        self.status.setToolTip(
            "バッファ溢れ: 保持できる長さ（600 s）を超えたので、古い順に捨てたサンプルの数"
        )
        layout.addWidget(self.status)
        self.setCentralWidget(central)

        self._build_diagram()

        self.plots: list[pg.PlotItem] = []
        self.curves: dict[str, pg.PlotDataItem] = {}
        self.bands: list[StateBands] = []
        for row, (attr, label, unit, color) in enumerate(PLOTS):
            plot = self.graphics.add_wave_plot(row)
            plot.setLabel("left", label, units=unit)
            plot.setClipToView(True)
            plot.setDownsampling(auto=True, mode="peak")
            if self.plots:
                plot.setXLink(self.plots[0])
            self.curves[attr] = plot.plot(pen=pg.mkPen(color, width=2))
            self.plots.append(plot)
            self.bands.append(StateBands(plot))
        self.plots[-1].setLabel("bottom", "時刻", units="s")
        dash = pg.mkPen((214, 39, 40), style=QtCore.Qt.PenStyle.DashLine)
        self.oc_lines = [pg.InfiniteLine(pos=0, angle=0, pen=dash) for _ in range(2)]
        for line in self.oc_lines:
            self.plots[-1].addItem(line)
        self._show_oc_threshold(OC_THRESHOLD_A)
        self.change_marks = ChangeMarks(self.plots)
        self.stage_marks = ChangeMarks(self.plots, STAGE_COLOR, STAGE_TEXT_COLOR, 0.35)
        self.trace_curves = TraceCurves(self.graphics, self.plots)
        self.capture_curves = CaptureCurves(self.graphics, self.plots)
        self.trigger_lines: list[pg.InfiniteLine] = []  #: トリガ時刻の縦線（3 段それぞれ）
        for plot in self.plots:
            line = pg.InfiniteLine(angle=90, pen=pg.mkPen((230, 50, 50), width=2))
            line.setVisible(False)
            plot.addItem(line, ignoreBounds=True)
            self.trigger_lines.append(line)

        self.level_line = pg.InfiniteLine(
            angle=0, movable=True, pen=pg.mkPen((255, 160, 0), width=1), label="トリガの値"
        )  #: トリガの値の横線（信号の値でかけるときだけ、そのグラフに出す）
        self.level_line.sigPositionChanged.connect(
            lambda line: self.level_spin.setValue(line.value())
        )
        self._level_plot: pg.PlotItem | None = None

        self.timer = QtCore.QTimer(self)
        self.timer.setInterval(int(REDRAW_PERIOD_S * 1000))
        self.timer.timeout.connect(self.refresh)
        self.replay_speed = replay_speed
        self._apply_mode(Mode.LIVE)

    @property
    def replay_speed(self) -> float:
        """記録を読み込むときの再生の速さ（実時間の倍率。0 は一度に読み込む）."""
        return float(self.speed_combo.currentData())

    @replay_speed.setter
    def replay_speed(self, value: float) -> None:
        """再生の速さを選ぶ（選択肢にない値は ×1）."""
        index = self.speed_combo.findData(float(value))
        self.speed_combo.setCurrentIndex(index if index >= 0 else self.speed_combo.findData(1.0))

    def _show_oc_threshold(self, threshold_a: float) -> None:
        """過電流しきい値の破線（正と負）の位置を合わせる."""
        for line, sign in zip(self.oc_lines, (1, -1), strict=True):
            line.setValue(sign * threshold_a)

    # @trace SPEC-TOOL-015 SPEC-TOOL-016
    def _show_parameters(self) -> None:
        """設定値の表・変更の縦線・過電流しきい値の破線を、最新の一覧に合わせる."""
        if self.acquisition is None:
            return
        latest = self.acquisition.latest  # 観測を止めている間も、今の状態に合わせる
        self.parameter_panel.update_rows("STOP" if latest is None else latest.state)
        store = self.acquisition.parameters
        motor = self.acquisition.motor
        changes = store.changes if motor is None else (*store.changes, *motor.parameters.changes)
        self.change_marks.show(changes)
        self.scenario_panel.update_state()
        if self.scenario_panel.running:
            self.variable_panel.show_selected()
        self.stage_marks.show(self.scenario_panel.steps)
        self.side.setVisible(
            not (self.parameter_panel.isHidden() and self.scenario_panel.isHidden())
        )
        threshold = store.get("oc_threshold_a")
        self._show_oc_threshold(OC_THRESHOLD_A if threshold is None else threshold.value)

    # @trace SPEC-TOOL-018 SPEC-TOOL-019
    def _show_variables(self) -> None:
        """変数の一覧と、選んだ変数の線を最新にする."""
        if self.acquisition is None:
            return
        self.variable_panel.update_list()
        store = self.acquisition.variables
        known = {v.name: v for v in store.variables}
        traces = self._visible_traces()
        shown = tuple(known[n] for n in traces.names if n in known)
        arranged = self.trace_curves.arrange(shown)
        captured = self.capture_curves.show(self.acquisition.captures.latest)
        if arranged or captured:
            for marks in (self.change_marks, self.stage_marks):
                marks.set_plots(self._all_plots())
        self.trace_curves.show(traces)

    def _extra_plots(self) -> list[pg.PlotItem]:
        """3 段のグラフの下に足したグラフ."""
        count = self.capture_curves.count_plot
        return [*self.trace_curves.extra.values(), *([count] if count is not None else [])]

    def _update_title(self) -> None:
        """ウィンドウの題名に接続先を出す."""
        title = "waveform-viewer"
        if self.acquisition is not None:
            title += " — " + self.acquisition.source.describe()
        self.setWindowTitle(title)

    def _build_toolbar(self) -> QtWidgets.QHBoxLayout:
        """操作部（観測・表示幅・拡大・最適化・カーソル）を作る."""
        bar = QtWidgets.QHBoxLayout()
        self.observe_button = QtWidgets.QPushButton("観測停止")
        self.observe_button.clicked.connect(self.toggle_observation)
        bar.addWidget(self.observe_button)
        self.pause_button = QtWidgets.QPushButton("一時停止")
        self.pause_button.setToolTip("表示だけを止める（観測は続ける）")
        self.pause_button.clicked.connect(self.toggle_pause)
        bar.addWidget(self.pause_button)
        bar.addWidget(QtWidgets.QLabel("表示幅 [s]"))
        self.window_spin = QtWidgets.QDoubleSpinBox()
        self.window_spin.setRange(MIN_WINDOW_S, MAX_WINDOW_S)
        self.window_spin.setDecimals(1)
        self.window_spin.setSingleStep(1.0)
        self.window_spin.setValue(self.controller.window_s)
        bar.addWidget(self.window_spin)
        self.div_combo = QtWidgets.QComboBox()  #: 1 目盛りの時間
        self.div_combo.setToolTip(f"1 目盛りの時間（画面の幅は {DIVISIONS} 目盛り）")
        self.div_combo.setPlaceholderText("s / 目盛り")
        for seconds in TIME_PER_DIV_S:
            self.div_combo.addItem(f"{seconds:g} s / 目盛り", seconds)
        self.div_combo.activated.connect(
            lambda: self.window_spin.setValue(self.div_combo.currentData() * DIVISIONS)
        )
        bar.addWidget(self.div_combo)
        self.window_spin.valueChanged.connect(self._on_window_changed)
        self._on_window_changed(self.window_spin.value())
        self.all_button = QtWidgets.QPushButton("全体")
        self.all_button.setToolTip("受信・読み込みしたデータ全体を止めて表示する")
        self.all_button.clicked.connect(self.show_all)
        bar.addWidget(self.all_button)
        self.optimize_button = QtWidgets.QToolButton()
        self.optimize_button.setText("表示の最適化")
        self.optimize_button.setPopupMode(QtWidgets.QToolButton.ToolButtonPopupMode.MenuButtonPopup)
        menu = QtWidgets.QMenu(self.optimize_button)
        for kind in Optimize:
            menu.addAction(kind.value).triggered.connect(lambda _=False, k=kind: self.optimize(k))
        self.optimize_button.setMenu(menu)
        self._last_optimize = Optimize.BOTH
        self.optimize_button.setToolTip("波形が収まる範囲に合わせる（▼ で種類を選ぶ）")
        self.optimize_button.clicked.connect(lambda: self.optimize(self._last_optimize))
        bar.addWidget(self.optimize_button)
        self.undo_button = QtWidgets.QPushButton("拡大を戻す")
        self.undo_button.setToolTip("拡大・縮小を 1 回分戻す")
        self.undo_button.clicked.connect(self.undo_zoom)
        bar.addWidget(self.undo_button)
        self.drag_combo = QtWidgets.QComboBox()
        self.drag_combo.addItems(["ドラッグ: 四角で拡大縮小", "ドラッグ: 移動"])
        self.drag_combo.setToolTip("四角は、右へ囲むと拡大、左へ囲むと縮小する")
        self.drag_combo.currentIndexChanged.connect(self._on_drag_changed)
        bar.addWidget(self.drag_combo)
        self.cursor_check = QtWidgets.QCheckBox("カーソル")
        self.cursor_check.setToolTip("2 本の線をドラッグして、時刻の差と値を測る")
        self.cursor_check.toggled.connect(self._on_cursor_toggled)
        bar.addWidget(self.cursor_check)
        self.diagram_button = QtWidgets.QPushButton("ブロック図")
        self.diagram_button.setCheckable(True)
        self.diagram_button.setChecked(True)
        self.diagram_button.setToolTip("制御ブロック図を出す・隠す")
        self.diagram_button.toggled.connect(self._show_diagram)
        bar.addWidget(self.diagram_button)
        bar.addStretch(1)
        return bar

    # @trace SPEC-TOOL-005 SPEC-TOOL-037
    def _build_trigger_bar(self) -> QtWidgets.QHBoxLayout:
        """トリガの条件と、記録と再生のボタンを並べる."""
        bar = QtWidgets.QHBoxLayout()
        self.trigger_check = QtWidgets.QCheckBox("トリガ")
        self.trigger_check.setChecked(self.controller.trigger_enabled)
        self.trigger_check.toggled.connect(self._on_trigger_toggled)
        bar.addWidget(self.trigger_check)
        self.source_combo = QtWidgets.QComboBox()
        for label, source in TRIGGER_SOURCES:
            self.source_combo.addItem(label, source)
        self.source_combo.setToolTip("波形を止めるきっかけにする信号")
        bar.addWidget(self.source_combo)
        self.slope_combo = QtWidgets.QComboBox()
        self.slope_combo.addItem("↑ 上がるとき", Slope.RISING)
        self.slope_combo.addItem("↓ 下がるとき", Slope.FALLING)
        bar.addWidget(self.slope_combo)
        self.level_spin = QtWidgets.QDoubleSpinBox()
        self.level_spin.setRange(-MAX_TRIGGER_LEVEL, MAX_TRIGGER_LEVEL)
        self.level_spin.setToolTip("この値を横切ったら止める（グラフの横線をドラッグしても変わる）")
        bar.addWidget(self.level_spin)
        self.repeat_combo = QtWidgets.QComboBox()
        self.repeat_combo.addItem("単発", False)
        self.repeat_combo.addItem("繰り返し", True)
        self.repeat_combo.setToolTip(
            "単発: 1 回止めたら「再開」まで待つ / 繰り返し: トリガのたびに表示を新しくする"
        )
        bar.addWidget(self.repeat_combo)
        self.pre_spin, self.post_spin = QtWidgets.QDoubleSpinBox(), QtWidgets.QDoubleSpinBox()
        for spin, prefix, value in (
            (self.pre_spin, "前 ", self.controller.pre_trigger_s),
            (self.post_spin, "後 ", self.controller.post_trigger_s),
        ):
            spin.setRange(MIN_TRIGGER_SPAN_S, MAX_TRIGGER_SPAN_S)
            spin.setDecimals(1)
            spin.setSingleStep(0.1)
            spin.setPrefix(prefix)
            spin.setSuffix(" s")
            spin.setValue(value)
            spin.setToolTip("トリガの前後に表示する時間")
            spin.valueChanged.connect(self._on_trigger_changed)
            bar.addWidget(spin)
        for combo in (self.source_combo, self.slope_combo, self.repeat_combo):
            combo.currentIndexChanged.connect(self._on_trigger_changed)
        self.level_spin.valueChanged.connect(self._on_trigger_changed)
        for widget in (self.slope_combo, self.level_spin):
            widget.setEnabled(False)  # FAULT では使わない
        self.mode_label = QtWidgets.QLabel()
        self.mode_label.setMinimumWidth(1)  # 文字が長くなっても、グラフの配置を動かさない
        bar.addWidget(self.mode_label)
        bar.addStretch(1)

        self.open_button = QtWidgets.QPushButton("CSV 読込")
        self.open_button.clicked.connect(self._ask_open)
        bar.addWidget(self.open_button)
        self.speed_combo = QtWidgets.QComboBox()
        self.speed_combo.setToolTip("読み込んだ記録の再生の速さ")
        for label, speed in REPLAY_SPEEDS:
            self.speed_combo.addItem(label, speed)
        bar.addWidget(self.speed_combo)
        self.save_csv_button = QtWidgets.QPushButton("CSV 保存")
        self.save_csv_button.setToolTip("表示中の波形を CSV で保存する")
        self.save_csv_button.clicked.connect(self._ask_save_csv)
        bar.addWidget(self.save_csv_button)
        self.save_png_button = QtWidgets.QPushButton("PNG 保存")
        self.save_png_button.setToolTip("表示中のグラフを画像で保存する")
        self.save_png_button.clicked.connect(self._ask_save_png)
        bar.addWidget(self.save_png_button)
        self.record_message = QtWidgets.QLabel()  #: 保存・読み込みの結果
        bar.addWidget(self.record_message)
        return bar

    # ---- 操作 ----

    def start(self) -> None:
        """再描画のタイマーを動かす."""
        self.timer.start()

    def toggle_pause(self) -> None:
        """流れる表示なら止め、止めている（一時停止・トリガ）なら流れる表示に戻す."""
        if self.controller.mode is Mode.LIVE:
            self.controller.pause()
        else:
            self.controller.resume()
        self.refresh()

    # @trace SPEC-TOOL-036
    def toggle_observation(self) -> None:
        """観測を止めるか、始める. 止めても接続は保つので、運転の指令は送れる."""
        if self.acquisition is None:
            return
        self.acquisition.observing = not self.acquisition.observing
        if self.acquisition.observing:
            self.controller.restart()
        else:
            self.controller.hold()
        self.refresh()

    def _on_box_started(self) -> None:
        """流れる表示で四角を描き始めたら、表示を止める."""
        if self.controller.mode is Mode.LIVE:
            self.controller.hold()
            self.refresh()

    def undo_zoom(self) -> None:
        """拡大・縮小を 1 回分戻す."""
        self.graphics.undo()
        self.refresh()

    def _on_drag_changed(self, index: int) -> None:
        """左ドラッグの働き（四角か移動か）を変える."""
        self.graphics.box_zoom = index == 0

    # @trace SPEC-TOOL-039
    def optimize(self, kind: Optimize) -> None:
        """波形が収まるように、表示範囲を合わせる. 縦軸の合わせ方は、流れる表示でも保つ.

        Args:
            kind: 種類（ボタンを押すと、最後に選んだ種類を繰り返す）

        """
        self._last_optimize = kind
        self.optimize_button.setText(f"表示の最適化: {kind.value}")
        time_too = kind in (Optimize.BOTH, Optimize.TIME)
        self.vertical_fit = VERTICAL_FITS.get(kind, self.vertical_fit)
        mode = self.controller.mode
        if mode is Mode.LIVE:
            if time_too:
                self._fit_live_window()
            self.refresh()
            return
        self.graphics.remember()
        if time_too:
            keep = kind is Optimize.TIME
            if mode is Mode.PAUSED:
                self._widen_to_all(keep_vertical=keep)
            elif self.last_frame is not None and len(self.last_frame.series):
                t = self.last_frame.series.time_s
                self.plots[0].setXRange(float(t[0]), float(t[-1]), padding=0)
        if kind in VERTICAL_FITS:
            self._fit_vertical()
        self.refresh()

    def _fit_live_window(self) -> None:
        """流れる表示の表示幅を、ためてあるデータの長さに合わせる（上限は 60 s）."""
        samples = self.controller.buffer.snapshot()
        if samples:
            self.window_spin.setValue(samples[-1].time_s - samples[0].time_s)

    def _widen_to_all(self, keep_vertical: bool) -> None:
        """止めてある表示を、ためてあるデータ全体に広げる（拡大の記録は残す）."""
        with self.graphics.keeping_history() as views:
            self.controller.show_all()
            self.refresh()
        if keep_vertical:
            for view in views:
                if not view.auto_y:
                    view.plot.setYRange(*view.y, padding=0)

    def _fit_vertical(self) -> None:
        """すべてのグラフの縦軸を、見えている波形に合わせる."""
        live = self.controller.mode is Mode.LIVE
        x = tuple(self.plots[0].viewRange()[0])
        threshold = abs(self.oc_lines[0].value())
        for plot in self._all_plots():
            if plot is self.trace_curves.extra.get(DIGITAL_PLOT):
                continue
            if self.vertical_fit is None:
                plot.setAutoVisible(y=not live)
                plot.enableAutoRange(axis="y")
                continue
            curves = [
                (np.asarray(c.xData), np.asarray(c.yData))
                for c in plot.listDataItems()
                if c.xData is not None
            ]
            limit = threshold if plot is self.plots[-1] else None
            y = measure.fit_range(curves, x, self.vertical_fit, limit)
            if y is not None:
                plot.setYRange(*y, padding=0)
        self.trace_curves.fit_digital()

    # @trace SPEC-TOOL-040
    def _on_cursor_toggled(self, checked: bool) -> None:
        """カーソルを出すか、隠す."""
        if checked:
            self.cursor_panel.show_on(tuple(self.plots[0].viewRange()[0]))
        else:
            self.cursor_panel.setVisible(False)
        self._show_cursors()

    def _show_cursors(self) -> None:
        """カーソルの線と、測った値の表を最新にする."""
        panel = self.cursor_panel
        panel.arrange(self._all_plots())
        if panel.isHidden() or self.last_frame is None:
            return
        view = tuple(self.plots[0].viewRange()[0])
        if self.controller.mode is Mode.LIVE:
            panel.follow(view)
            panel.arrange(self._all_plots())
        else:
            panel.set_view(view)
        series = self.last_frame.series
        channels = [
            Channel(f"{label} [{unit}]", series.time_s, getattr(series, attr))
            for attr, label, unit, _ in PLOTS
        ]
        if self.acquisition is not None and self.trace_curves.curves:
            traces = self._visible_traces()
            for v in self.acquisition.variables.variables:
                if v.name in self.trace_curves.curves and v.name in traces.names:
                    unit = f" [{v.unit}]" if v.unit else ""
                    channels.append(Channel(v.label + unit, traces.time_s, traces.column(v.name)))
        panel.measure(channels)

    # @trace SPEC-TOOL-041
    def _build_diagram(self) -> None:
        """制御ブロック図を、グラフの上に置く（切り離して別の画面にもできる）."""
        self.block_view = BlockView()
        self.block_view.clicked.connect(self.variable_panel.toggle)
        self.diagram_dock = QtWidgets.QDockWidget("制御ブロック図", self)
        self.diagram_dock.setFeatures(
            QtWidgets.QDockWidget.DockWidgetFeature.DockWidgetMovable
            | QtWidgets.QDockWidget.DockWidgetFeature.DockWidgetFloatable
        )
        self.diagram_dock.setWidget(self.block_view)
        self.addDockWidget(QtCore.Qt.DockWidgetArea.TopDockWidgetArea, self.diagram_dock)
        self.diagram_dock.setVisible(False)

    def _show_diagram(self) -> None:
        """ブロック図を、接続先の信号と、波形に出している信号に合わせる."""
        acq = self.acquisition
        variables = () if acq is None else acq.variables.variables
        diagram = diagram_for(frozenset(v.name for v in variables))
        self.diagram_button.setEnabled(diagram is not None)
        visible = diagram is not None and self.diagram_button.isChecked()
        changed = diagram is not self.block_view.diagram
        if acq is not None and visible:
            self.block_view.show_diagram(diagram, self._chip_states(acq))
        if visible == self.diagram_dock.isHidden():
            self.diagram_dock.setVisible(visible)
            changed = visible
        if diagram is not None and visible and changed:
            self.diagram_dock.setWindowTitle(
                f"制御ブロック図 — {diagram.title}（信号を押すと、波形に出る・消える）"
            )
            height = min(int(diagram.height * DIAGRAM_SCALE), MAX_DIAGRAM_HEIGHT)
            self.resizeDocks([self.diagram_dock], [height], QtCore.Qt.Orientation.Vertical)

    def _chip_states(self, acq: Acquisition) -> dict[str, ChipState]:
        """ブロック図の札の様子（線の色と、表示中の最後の値）を作る."""
        always = {attr: color for attr, _, _, color in PLOTS}
        samples = self.last_frame.samples if self.last_frame is not None else ()
        traces = self._visible_traces()
        states = {}
        held = self.controller.mode is not Mode.LIVE
        for v in acq.variables.variables:
            if v.name in always:
                value = getattr(samples[-1], v.name) if samples else None
                states[v.name] = ChipState(always[v.name], value, v.unit, fixed=True)
                continue
            curve = self.trace_curves.curves.get(v.name)
            color, value = None, None
            if curve is not None:
                color = curve.opts["pen"].color().getRgb()[:3]
                if v.name in traces.names and len(traces.time_s):
                    value = float(traces.column(v.name)[-1])
            states[v.name] = ChipState(color, value, v.unit, not acq.source.can_send, held)
        return states

    def _on_scenario_started(self) -> None:
        """シナリオを始めたら、止めてある波形を流れる表示に戻す."""
        if self.controller.mode is not Mode.LIVE:
            self.controller.resume()

    def show_all(self) -> None:
        """データ全体を止めて表示する（再開で流れる表示に戻る）."""
        self.controller.show_all()
        self.refresh()

    # ---- 記録と再生 ----

    # @trace SPEC-TOOL-011
    def save_csv(self, path: str | Path) -> int:
        """表示中の波形を CSV（SPEC-SIM-003 の形式）で保存する.

        Args:
            path: 保存先

        Returns:
            保存したサンプルの数

        """
        samples = self.last_frame.samples if self.last_frame is not None else ()
        lo, hi = self._shown_range()
        count = save_csv([s for s in samples if lo <= s.time_s <= hi], path)
        self.record_message.setText(f"保存: {Path(path).name}（{count} 件）")
        return count

    # @trace SPEC-TOOL-020
    def save_variables(self, path: str | Path) -> int:
        """選んだ変数の、表示中の範囲を CSV で保存する（今の CSV とは別のファイル）.

        Args:
            path: 保存先

        Returns:
            保存した行の数

        """
        assert self.acquisition is not None
        frame, shown = self._frame_range(), self._shown_range()
        lo, hi = max(frame[0], shown[0]), min(frame[1], shown[1])
        count = save_traces(self.acquisition.variables.traces(lo, hi), path)
        self.record_message.setText(f"保存: {Path(path).name}（{count} 件）")
        return count

    # @trace SPEC-TOOL-024
    def save_capture(self, path: str | Path) -> int:
        """届いた 1 ms ごとの記録を CSV で保存する（今の CSV とは別のファイル）.

        Args:
            path: 保存先

        Returns:
            保存した行の数（記録がなければ 0 で、ファイルは作らない）

        """
        capture = self.acquisition.captures.latest if self.acquisition is not None else None
        if capture is None:
            return 0
        count = save_capture(capture, path)
        self.record_message.setText(f"保存: {Path(path).name}（{count} 件）")
        return count

    def _visible_traces(self) -> Traces:
        """表示中の波形と同じ時刻の範囲の、選んだ変数の波形."""
        assert self.acquisition is not None
        return self.acquisition.variables.traces(*self._frame_range())

    def _frame_range(self) -> tuple[float, float]:
        """描いた波形の時刻の範囲（波形がなければ、何も入らない範囲）."""
        t = self.last_frame.series.time_s if self.last_frame is not None else ()
        return (float(t[0]), float(t[-1])) if len(t) else (0.0, -1.0)

    def _shown_range(self) -> tuple[float, float]:
        """画面に見えている時刻の範囲（拡大していれば、その範囲. 流れる表示では限らない）."""
        if self.controller.mode is Mode.LIVE:
            return -np.inf, np.inf
        lo, hi = self.plots[0].viewRange()[0]
        return lo - 1e-9, hi + 1e-9

    # @trace SPEC-TOOL-012
    def save_png(self, path: str | Path) -> bool:
        """表示中のグラフ（3 段）を PNG で保存する.

        Args:
            path: 保存先

        Returns:
            保存できたか

        """
        ok = self.graphics.grab().save(str(path), "PNG")
        self.record_message.setText(f"保存: {Path(path).name}" if ok else f"保存できません: {path}")
        return ok

    # @trace SPEC-TOOL-011
    def open_recording(self, path: str | Path, speed: float | None = None) -> None:
        """記録（CSV）を読み込んで再生する. 今の接続は止め、バッファを空にしてから読み込む（ファイルがなければ何も変えない）.

        Args:
            path: CSV ファイル（保存した記録や sim_inv の出力）
            speed: 再生の速さ（None なら画面で選んだ速さ）

        """
        if speed is None:
            speed = self.replay_speed
        if not Path(path).is_file():
            self.record_message.setText(f"読み込めません: {path}")  # 今の接続はそのまま
            return
        self.scenario_panel.abort()
        if self.acquisition is not None:
            self.acquisition.stop()
        buffer: SampleBuffer = self.controller.buffer
        buffer.clear()
        self.controller.reset()
        acq = Acquisition(FileSource(path, speed), buffer)
        try:
            acq.start()
        except OSError as e:
            self.record_message.setText(f"読み込めません: {e}")
            return
        self.acquisition = acq
        self.control_panel.acquisition = acq
        self.parameter_panel.set_acquisition(acq)
        self.variable_panel.set_acquisition(acq)
        self.scenario_panel.set_acquisition(acq)
        self._update_title()
        self.record_message.setText(f"読込: {Path(path).name}")
        self.refresh()

    def _ask_save_csv(self) -> None:
        """保存先を選ばせて CSV を保存する."""
        path, _ = QtWidgets.QFileDialog.getSaveFileName(
            self, "表示中の波形を CSV で保存", "waveform.csv", CSV_FILTER
        )
        if path:
            self.save_csv(path)

    def _ask_save_variables(self) -> None:
        """保存先を選ばせて、選んだ変数を CSV で保存する."""
        path, _ = QtWidgets.QFileDialog.getSaveFileName(
            self, "選んだ変数を CSV で保存", "variables.csv", CSV_FILTER
        )
        if path:
            self.save_variables(path)

    def _ask_save_capture(self) -> None:
        """保存先を選ばせて、1 ms ごとの記録を CSV で保存する."""
        path, _ = QtWidgets.QFileDialog.getSaveFileName(
            self, "1 ms ごとの記録を CSV で保存", "capture.csv", CSV_FILTER
        )
        if path:
            self.save_capture(path)

    def _ask_save_png(self) -> None:
        """保存先を選ばせて PNG を保存する."""
        path, _ = QtWidgets.QFileDialog.getSaveFileName(
            self, "表示中のグラフを PNG で保存", "waveform.png", PNG_FILTER
        )
        if path:
            self.save_png(path)

    def _ask_open(self) -> None:
        """ファイルを選ばせて記録を読み込む."""
        path, _ = QtWidgets.QFileDialog.getOpenFileName(
            self, "記録の CSV を読み込む", "", CSV_FILTER
        )
        if path:
            self.open_recording(path)

    def _on_window_changed(self, value: float) -> None:
        """表示幅の変更を反映する."""
        self.controller.window_s = value
        # 表示幅が選択肢と合わなければ、選んでいない状態にする
        index = next(
            (i for i, s in enumerate(TIME_PER_DIV_S) if abs(s * DIVISIONS - value) < 1e-6), -1
        )
        self.div_combo.setCurrentIndex(index)

    def _on_trigger_toggled(self, checked: bool) -> None:
        """トリガの有効・無効を反映する."""
        self.controller.trigger_enabled = checked
        self._show_level_line()

    # @trace SPEC-TOOL-037
    def _on_trigger_changed(self) -> None:
        """トリガの条件・動作・前後の時間を反映する."""
        source = self.source_combo.currentData()
        by_value = source is not TriggerSource.FAULT
        self.slope_combo.setEnabled(by_value)
        self.level_spin.setEnabled(by_value)
        self.controller.trigger_condition = TriggerCondition(
            source, self.slope_combo.currentData(), self.level_spin.value()
        )
        self.controller.trigger_repeat = self.repeat_combo.currentData()
        self.controller.pre_trigger_s = self.pre_spin.value()
        self.controller.post_trigger_s = self.post_spin.value()
        self._show_level_line()

    def _show_level_line(self) -> None:
        """トリガの値の横線を、信号のグラフに出す（FAULT と、トリガが無効のときは消す）."""
        source = self.controller.trigger_condition.source.value
        names = [attr for attr, *_ in PLOTS]
        shown = self.controller.trigger_enabled and source in names
        plot = self.plots[names.index(source)] if shown else None
        if plot is not self._level_plot:
            if self._level_plot is not None:
                self._level_plot.removeItem(self.level_line)
            if plot is not None:
                plot.addItem(self.level_line, ignoreBounds=True)
            self._level_plot = plot
        with QtCore.QSignalBlocker(self.level_line):
            self.level_line.setValue(self.level_spin.value())

    # ---- 描画 ----

    def refresh(self) -> Frame:
        """表示の判断を更新し、その結果を描く（タイマーから REDRAW_PERIOD_S ごとに呼ばれる）.

        Returns:
            描いた内容（テスト用）

        """
        if self.acquisition is not None and not self.acquisition.running:
            self.controller.finish()
        frame = self.controller.update()
        self.last_frame = frame
        broken = len(frame.series) != len(frame.samples)  # 途切れがある
        for attr, curve in self.curves.items():
            values = getattr(frame.series, attr)
            curve.setData(frame.series.time_s, values, connect="finite" if broken else "all")
        for bands in self.bands:
            bands.show(frame.segments)
        if frame.x_range is not None:
            self.plots[0].setXRange(*frame.x_range, padding=0)
            self.graphics.forget()
        for line in self.trigger_lines:
            line.setVisible(frame.trigger_s is not None)
            if frame.trigger_s is not None:
                line.setValue(frame.trigger_s)
        self._show_variables()
        if frame.x_range is not None:
            self._fit_vertical()
        self._show_ticks()
        self._show_cursors()
        self._show_diagram()
        self._apply_mode(frame.mode)
        self._show_status()
        self.control_panel.update_enabled()
        if self.scenario_panel.running:  # 途中で STOP になる段階でも、制御方式は変えさせない
            self.control_panel.mode_combo.setEnabled(False)
        self._show_parameters()
        return frame

    def _all_plots(self) -> list[pg.PlotItem]:
        """いつもの 3 段と、下に足したグラフ."""
        return [*self.plots, *self._extra_plots()]

    # @trace SPEC-TOOL-003
    def _show_ticks(self) -> None:
        """流れる表示では、時間軸を DIVISIONS 目盛りに分ける（止めたら、拡大に合わせて自動にする）."""
        plots = self._all_plots()
        live = self.controller.mode is Mode.LIVE
        step = self.controller.window_s / DIVISIONS if live else None
        if self._ticks == (step, *plots):
            return
        self._ticks = (step, *plots)
        for plot in plots:
            plot.getAxis("bottom").setTickSpacing(major=step, minor=step)

    def _show_observation(self) -> None:
        """観測のボタンを、接続先の様子に合わせる."""
        acq = self.acquisition
        observing = acq is None or acq.observing
        running = acq is not None and acq.running
        replay = acq is not None and isinstance(acq.source, FileSource)
        scenario = self.scenario_panel.running
        self.observe_button.setText("観測停止" if observing else "観測開始")
        self.observe_button.setEnabled(running and not replay and not scenario)
        color = "#e53935" if observing else "#43a047"
        self.observe_button.setStyleSheet(
            f"QPushButton:enabled {{ color: {color}; font-weight: bold }}"
        )
        if replay:
            tip = "記録の再生中は使えません。「一時停止」を使ってください"
        elif scenario:
            tip = "テストシナリオは波形を調べながら進むので、終わるまで止められません"
        else:
            tip = "波形の取り込みを止める・始める（接続は保ち、運転の指令は送れる）"
        self.observe_button.setToolTip(tip)
        self.pause_button.setEnabled(observing or not running)
        self.undo_button.setEnabled(self.graphics.zoomed)

    def _apply_mode(self, mode: Mode) -> None:
        """モードに合わせてボタンの表示とマウス操作（拡大・移動）を切り替える."""
        live = mode is Mode.LIVE
        self.pause_button.setText("一時停止" if live else "再開")
        text = {
            Mode.LIVE: "表示中",
            Mode.PAUSED: "一時停止中（マウスで拡大・移動）",
            Mode.TRIGGERED: "トリガで停止（マウスで拡大・移動）",
        }
        fault = self.controller.trigger_condition.source is TriggerSource.FAULT
        if fault:
            text[Mode.TRIGGERED] = "FAULT で停止（マウスで拡大・移動）"
        self._show_observation()
        if self.acquisition is not None and not self.acquisition.observing:
            self.mode_label.setText("観測停止中（マウスで拡大・移動）")
        elif live and self.controller.trigger_pending:
            what = "FAULT" if fault else "条件"
            self.mode_label.setText(f"トリガ: {what} を検出、後ろの波形を待っています")
        else:
            self.mode_label.setText(text[mode])
        for plot in self._all_plots():
            plot.setMouseEnabled(x=not live, y=not live)

    def _show_status(self) -> None:
        """受信の件数と異常を表示する."""
        if self.acquisition is None:
            self.status.setText("")
            return
        st = self.acquisition.stats()
        text = (
            f"受信 {st.received}　変換 {st.accepted}　破棄 {st.rejected}　バッファ溢れ {st.dropped}"
        )
        if self.acquisition.error is not None:
            text += f"　異常: {self.acquisition.error}"
        elif not self.acquisition.running:
            text += "　（取得元が終了しました）"
        self.status.setText(text)

    def closeEvent(self, event: object) -> None:  # noqa: N802  Qt の名前に合わせる
        """ウィンドウを閉じたら、取得を止める（シミュレータも終了させる）.

        Args:
            event: Qt の閉じるイベント

        """
        self.timer.stop()
        self.scenario_panel.abort()
        if self.acquisition is not None:
            self.acquisition.stop()
        super().closeEvent(event)  # type: ignore[arg-type]


def run_gui(
    acquisition: Acquisition,
    controller: DisplayController,
    replay_speed: float = DEFAULT_REPLAY_SPEED,
    scenario: str | None = None,
) -> int:
    """画面を開いて取得を始め、ウィンドウが閉じられるまで動かす.

    Args:
        acquisition: 取得スレッド（まだ始めていないもの）
        controller: 表示の判断
        replay_speed: 画面から記録を読み込むときの再生の速さの初期値
        scenario: 始めに開いておくテストシナリオのファイル（None なら開かない）

    Returns:
        終了コード（0: 正常 / 1: 最後の取得元で異常）

    """
    app = pg.mkQApp("waveform-viewer")
    win = WaveformWindow(controller, acquisition, replay_speed)
    if scenario is not None:
        win.scenario_panel.open(scenario)
    acquisition.start()
    win.start()
    win.show()
    app.exec()
    last = win.acquisition or acquisition  # 画面で記録を読み込んだら、取得元は入れ替わっている
    last.stop()
    return 1 if last.error is not None else 0
