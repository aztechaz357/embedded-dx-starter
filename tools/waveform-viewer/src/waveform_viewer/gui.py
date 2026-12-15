"""波形表示の画面（pyqtgraph + Qt）: 周波数・電圧・電流の 3 段グラフと状態の帯（SPEC-TOOL-001〜005）、操作パネル（SPEC-TOOL-009〜010）、記録と再生（SPEC-TOOL-011〜012）.

表示の判断はすべて :class:`waveform_viewer.display.DisplayController` が行い、この画面はその結果を描くだけにする。
"""

from __future__ import annotations

from pathlib import Path

import pyqtgraph as pg
from pyqtgraph.Qt import QtCore, QtWidgets

from waveform_viewer import commands
from waveform_viewer.acquisition import Acquisition
from waveform_viewer.buffer import SampleBuffer
from waveform_viewer.display import (
    MAX_WINDOW_S,
    MIN_WINDOW_S,
    REDRAW_PERIOD_S,
    DisplayController,
    Frame,
    Mode,
    Segment,
)
from waveform_viewer.recording import DEFAULT_REPLAY_SPEED, FileSource, save_csv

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
#: 過電流しきい値 [A]（SPEC-PROT-002。電流のグラフに破線で示す）
OC_THRESHOLD_A = 15.0
#: 再生の速さの選択肢: (表示, 実時間の倍率。0 は一度に読み込む)
REPLAY_SPEEDS = (("一括", 0.0), ("×1", 1.0), ("×2", 2.0), ("×5", 5.0), ("×10", 10.0))
#: ファイルの選択画面で使う絞り込み
CSV_FILTER = "CSV (*.csv);;すべてのファイル (*)"
PNG_FILTER = "PNG (*.png)"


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

        row.addWidget(QtWidgets.QLabel("目標周波数 [Hz]"))
        self.freq_spin = QtWidgets.QDoubleSpinBox()
        self.freq_spin.setRange(0.1, commands.MAX_FREQ_HZ)
        self.freq_spin.setDecimals(1)
        self.freq_spin.setValue(50.0)
        row.addWidget(self.freq_spin)
        self.run_button = QtWidgets.QPushButton("運転")
        self.run_button.clicked.connect(lambda: self._send(commands.run(self.freq_spin.value())))
        row.addWidget(self.run_button)
        self.stop_button = QtWidgets.QPushButton("停止")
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
        sim = can and self.simulation
        for w in (self.load_label, self.load_spin, self.load_button):
            w.setEnabled(sim)
        if self.acquisition is not None and not self.acquisition.source.simulation:
            self.load_button.setToolTip(
                "実機につないでいるときは、シミュレーションの条件は変えられません"
            )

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
        self.resize(1100, 760)
        self._update_title()

        central = QtWidgets.QWidget()
        layout = QtWidgets.QVBoxLayout(central)
        layout.addLayout(self._build_toolbar())
        self.control_panel = ControlPanel(acquisition)
        layout.addWidget(self.control_panel)
        self.graphics = pg.GraphicsLayoutWidget()
        layout.addWidget(self.graphics, stretch=1)
        self.status = QtWidgets.QLabel()
        layout.addWidget(self.status)
        self.setCentralWidget(central)

        self.plots: list[pg.PlotItem] = []
        self.curves: dict[str, pg.PlotDataItem] = {}
        self.bands: list[StateBands] = []
        for row, (attr, label, unit, color) in enumerate(PLOTS):
            plot = self.graphics.addPlot(row=row, col=0)
            plot.setLabel("left", label, units=unit)
            plot.showGrid(x=True, y=True, alpha=0.3)
            plot.setClipToView(True)
            plot.setDownsampling(auto=True, mode="peak")
            if self.plots:
                plot.setXLink(self.plots[0])
            self.curves[attr] = plot.plot(pen=pg.mkPen(color, width=2))
            self.plots.append(plot)
            self.bands.append(StateBands(plot))
        self.plots[-1].setLabel("bottom", "時刻", units="s")
        for y in (OC_THRESHOLD_A, -OC_THRESHOLD_A):
            self.plots[-1].addItem(
                pg.InfiniteLine(
                    pos=y, angle=0, pen=pg.mkPen((214, 39, 40), style=QtCore.Qt.PenStyle.DashLine)
                )
            )
        self.trigger_lines: list[pg.InfiniteLine] = []  #: トリガ時刻の縦線（3 段それぞれ）
        for plot in self.plots:
            line = pg.InfiniteLine(angle=90, pen=pg.mkPen((230, 50, 50), width=2))
            line.setVisible(False)
            plot.addItem(line, ignoreBounds=True)
            self.trigger_lines.append(line)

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

    def _update_title(self) -> None:
        """ウィンドウの題名に接続先を出す."""
        title = "waveform-viewer"
        if self.acquisition is not None:
            title += " — " + self.acquisition.source.describe()
        self.setWindowTitle(title)

    def _build_toolbar(self) -> QtWidgets.QHBoxLayout:
        """操作部（表示幅・一時停止・トリガ）を作る."""
        bar = QtWidgets.QHBoxLayout()
        bar.addWidget(QtWidgets.QLabel("表示幅 [s]"))
        self.window_spin = QtWidgets.QDoubleSpinBox()
        self.window_spin.setRange(MIN_WINDOW_S, MAX_WINDOW_S)
        self.window_spin.setDecimals(1)
        self.window_spin.setSingleStep(1.0)
        self.window_spin.setValue(self.controller.window_s)
        self.window_spin.valueChanged.connect(self._on_window_changed)
        bar.addWidget(self.window_spin)
        self.pause_button = QtWidgets.QPushButton("一時停止")
        self.pause_button.clicked.connect(self.toggle_pause)
        bar.addWidget(self.pause_button)
        self.trigger_check = QtWidgets.QCheckBox("FAULT でトリガ")
        self.trigger_check.setChecked(self.controller.trigger_enabled)
        self.trigger_check.toggled.connect(self._on_trigger_toggled)
        bar.addWidget(self.trigger_check)
        self.all_button = QtWidgets.QPushButton("全体")
        self.all_button.setToolTip("受信・読み込みしたデータ全体を止めて表示する")
        self.all_button.clicked.connect(self.show_all)
        bar.addWidget(self.all_button)
        self.mode_label = QtWidgets.QLabel()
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
        count = save_csv(samples, path)
        self.record_message.setText(f"保存: {Path(path).name}（{count} 件）")
        return count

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

    def _on_trigger_toggled(self, checked: bool) -> None:
        """トリガの有効・無効を反映する."""
        self.controller.trigger_enabled = checked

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
        for attr, curve in self.curves.items():
            curve.setData(frame.series.time_s, getattr(frame.series, attr))
        for bands in self.bands:
            bands.show(frame.segments)
        if frame.x_range is not None:
            self.plots[0].setXRange(*frame.x_range, padding=0)
            for plot in self.plots:
                plot.enableAutoRange(axis="y")
        for line in self.trigger_lines:
            line.setVisible(frame.trigger_s is not None)
            if frame.trigger_s is not None:
                line.setValue(frame.trigger_s)
        self._apply_mode(frame.mode)
        self._show_status()
        self.control_panel.update_enabled()
        return frame

    def _apply_mode(self, mode: Mode) -> None:
        """モードに合わせてボタンの表示とマウス操作（拡大・移動）を切り替える."""
        live = mode is Mode.LIVE
        self.pause_button.setText("一時停止" if live else "再開")
        text = {
            Mode.LIVE: "表示中",
            Mode.PAUSED: "一時停止中（マウスで拡大・移動）",
            Mode.TRIGGERED: "FAULT で停止（マウスで拡大・移動）",
        }
        if live and self.controller.trigger_pending:
            self.mode_label.setText("トリガ: FAULT を検出、後ろの波形を待っています")
        else:
            self.mode_label.setText(text[mode])
        for plot in self.plots:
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
        if self.acquisition is not None:
            self.acquisition.stop()
        super().closeEvent(event)  # type: ignore[arg-type]


def run_gui(
    acquisition: Acquisition,
    controller: DisplayController,
    replay_speed: float = DEFAULT_REPLAY_SPEED,
) -> int:
    """画面を開いて取得を始め、ウィンドウが閉じられるまで動かす.

    Args:
        acquisition: 取得スレッド（まだ始めていないもの）
        controller: 表示の判断
        replay_speed: 画面から記録を読み込むときの再生の速さの初期値

    Returns:
        終了コード（0: 正常 / 1: 最後の取得元で異常）

    """
    app = pg.mkQApp("waveform-viewer")
    win = WaveformWindow(controller, acquisition, replay_speed)
    acquisition.start()
    win.start()
    win.show()
    app.exec()
    last = win.acquisition or acquisition  # 画面で記録を読み込んだら、取得元は入れ替わっている
    last.stop()
    return 1 if last.error is not None else 0
