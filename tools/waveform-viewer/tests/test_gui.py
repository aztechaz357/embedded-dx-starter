"""波形表示の画面（gui）のコンポーネントテスト（UT-GUI-01〜05・07〜11、操作パネル・設定値の表・変数の一覧・1 ms ごとの記録・仮想モータ UT-PNL-01〜14）. 画面を出さない Qt（offscreen）で動かす."""

from __future__ import annotations

import os
import queue
import time
from collections.abc import Iterator

import pytest

os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")
pg = pytest.importorskip("pyqtgraph")

from test_acquisition import ListSource  # noqa: E402
from test_display import fill, running, scenario  # noqa: E402

from waveform_viewer.acquisition import Acquisition  # noqa: E402
from waveform_viewer.buffer import SampleBuffer  # noqa: E402
from waveform_viewer.display import REDRAW_PERIOD_S, DisplayController, Mode  # noqa: E402
from waveform_viewer.gui import WaveformWindow  # noqa: E402
from waveform_viewer.samples import CSV_HEADER, Sample  # noqa: E402


class RecordingSource(ListSource):
    """送った指令を記録する取得元（受信する行はない）."""

    def __init__(self, simulation: bool, connected: bool = True, fail: bool = False) -> None:
        """シミュレータか実機か、送れるか、送ると失敗するかを決める."""
        super().__init__([])
        self.simulation = simulation
        self._connected = connected
        self._fail = fail
        self.sent: list[str] = []

    @property
    def can_send(self) -> bool:
        """決めたとおりに送れるかを返す."""
        return self._connected

    def send(self, line: str) -> None:
        """送った行を記録する（fail なら ConnectionError）."""
        if self._fail:
            raise ConnectionError("closed")
        self.sent.append(line)


class BoardSource(RecordingSource):
    """評価ボードの代わり: 入れた行を、止めるまで返す."""

    queryable = True

    def __init__(self) -> None:
        """行のない状態で作る."""
        super().__init__(simulation=False)
        self.received: queue.Queue[str] = queue.Queue()

    def lines(self) -> Iterator[str]:
        """入れた行を順に返す."""
        while not self.stopping:
            try:
                yield self.received.get(timeout=0.01)
            except queue.Empty:
                continue


@pytest.fixture(scope="module")
def app():
    """テスト全体で 1 つの Qt アプリケーション."""
    return pg.mkQApp("waveform-viewer-test")


def make_window(samples: list[Sample], **kw) -> WaveformWindow:
    """サンプルを入れたバッファで画面を作る（取得スレッドなし）."""
    buf = SampleBuffer()
    fill(buf, samples)
    return WaveformWindow(DisplayController(buf, **kw))


# UT-GUI-01 3 段のグラフに共通の時間軸で描き、状態を帯で示す
#
# - **目的**: 周波数・電圧・電流を縦に並べ、時間軸をそろえ、状態を背景の帯で色分けすることを確認する。
# - **技法**: 画面のスモークテスト（offscreen）
# - **手順**:
#   1. 標準シナリオの 0〜2.00 s を入れて refresh する（表示幅 5 s）
# - **期待値**:
#   - グラフは 3 つで、2・3 段目の時間軸は 1 段目に連動している
#   - 3 本の線はどれも 201 点
#   - 各グラフに帯が 3 つ（STOP・RUN・FAULT）
#   - 再描画の間隔は 50 ms
# - **Verifies**: SPEC-TOOL-001 SPEC-TOOL-002
def test_three_plots_share_time_axis_with_state_bands(app):
    win = make_window(scenario(201))
    win.refresh()
    assert len(win.plots) == 3
    assert all(p.getViewBox().linkedView(0) is win.plots[0].getViewBox() for p in win.plots[1:])
    assert all(len(c.xData) == 201 for c in win.curves.values())
    assert [b.visible_count for b in win.bands] == [3, 3, 3]
    assert win.timer.interval() == int(REDRAW_PERIOD_S * 1000)


# UT-GUI-02 表示幅の入力で時間軸の幅が変わる
#
# - **目的**: 画面の入力から表示幅を変えられることを確認する。
# - **技法**: 操作のテスト
# - **手順**:
#   1. ずっと RUN の 0〜2.99 s を入れ、表示幅の入力を 2 s にして refresh する
# - **期待値**:
#   - controller.window_s = 2
#   - 時間軸の範囲がおよそ (0.99, 2.99)
# - **Verifies**: SPEC-TOOL-003
def test_window_spinbox_changes_time_span(app):
    win = make_window(running(300))
    win.window_spin.setValue(2.0)
    win.refresh()
    assert win.controller.window_s == 2.0
    lo, hi = win.plots[0].getViewBox().viewRange()[0]
    assert lo == pytest.approx(0.99, abs=0.05)
    assert hi == pytest.approx(2.99, abs=0.05)


# UT-GUI-03 一時停止ボタンで止め、マウスで拡大・移動できるようにする
#
# - **目的**: 一時停止中は表示を止めて拡大・移動ができ、再開で流れる表示に戻ることを確認する。
# - **技法**: 操作のテスト（状態遷移）
# - **手順**:
#   1. refresh した後、一時停止ボタンを押す
#   2. もう一度押す
# - **期待値**:
#   - 手順 1: モードは PAUSED、ボタンは「再開」、マウス操作が有効
#   - 手順 2: モードは LIVE、ボタンは「一時停止」、マウス操作が無効
# - **Verifies**: SPEC-TOOL-004
def test_pause_button_toggles_mode_and_mouse(app):
    win = make_window(scenario(100))
    win.refresh()
    win.pause_button.click()
    assert win.controller.mode is Mode.PAUSED
    assert win.pause_button.text() == "再開"
    assert win.plots[0].getViewBox().state["mouseEnabled"] == [True, True]
    win.pause_button.click()
    assert win.controller.mode is Mode.LIVE
    assert win.pause_button.text() == "一時停止"
    assert win.plots[0].getViewBox().state["mouseEnabled"] == [False, False]


# UT-GUI-04 トリガで止めると、トリガ時刻に縦線を引く
#
# - **目的**: FAULT への遷移で止めた波形で、トリガの時刻が分かることを確認する。
# - **技法**: 画面のスモークテスト
# - **手順**:
#   1. 標準シナリオの 0〜2.60 s を入れて refresh する
#   2. トリガのチェックを外す
# - **期待値**:
#   - 手順 1: モードは TRIGGERED、3 段すべてに縦線が表示され、位置は 1.52 s
#   - 手順 2: controller のトリガが無効になる
# - **Verifies**: SPEC-TOOL-005
def test_trigger_line_marks_fault(app):
    win = make_window(scenario(261))
    frame = win.refresh()
    assert frame.mode is Mode.TRIGGERED
    assert all(line.isVisible() for line in win.trigger_lines)
    assert all(line.value() == pytest.approx(1.52) for line in win.trigger_lines)
    win.trigger_check.setChecked(False)
    assert not win.controller.trigger_enabled


# UT-GUI-05 表示幅 60 s（6,000 点 × 3 本）でも再描画は 50 ms 未満
#
# - **目的**: 100 Hz の受信で、最大の表示幅でも 20 fps 以上の再描画が追いつくことを確認する。
# - **技法**: 性能（表示幅の最大値、offscreen で実際に描く）
# - **手順**:
#   1. 70 s 分を入れ、表示幅 60 s で refresh と描画（processEvents）を 10 回行い、平均時間を測る
# - **期待値**:
#   - 平均 50 ms 未満
# - **Verifies**: SPEC-TOOL-002
def test_refresh_is_fast_enough_for_60s_window(app):
    samples = [Sample(round(k * 0.01, 2), "RUN", 50, 200, 10) for k in range(7000)]
    win = make_window(samples, window_s=60.0)
    win.show()
    win.refresh()
    app.processEvents()
    t0 = time.perf_counter()
    for _ in range(10):
        win.refresh()
        app.processEvents()
    avg = (time.perf_counter() - t0) / 10
    win.close()
    assert avg < REDRAW_PERIOD_S


# UT-PNL-01 操作パネルのボタンで指令を送る
#
# - **目的**: 運転（目標周波数）・停止・異常リセット・負荷抵抗のボタンで、決まった形式の指令を送ることを確認する。
# - **技法**: 操作のテスト（送った行を記録する取得元）
# - **手順**:
#   1. シミュレータとして振る舞う記録用の取得元で画面を作る
#   2. 目標周波数を 30 にして運転、停止、異常リセットを押す
#   3. 負荷抵抗を 5 にして変更を押す
# - **期待値**:
#   - 送った行は "run 30"、"stop"、"reset"、"load 5" の順
#   - パネルに最後に送った指令 "送信: load 5" が出る
# - **Verifies**: SPEC-TOOL-009 SPEC-TOOL-010
def test_panel_buttons_send_commands(app):
    src = RecordingSource(simulation=True)
    win = WaveformWindow(DisplayController(SampleBuffer()), Acquisition(src, SampleBuffer()))
    panel = win.control_panel
    panel.freq_spin.setValue(30.0)
    panel.run_button.click()
    panel.stop_button.click()
    panel.reset_button.click()
    panel.load_spin.setValue(5.0)
    panel.load_button.click()
    assert src.sent == ["run 30", "stop", "reset", "load 5"]
    assert panel.message.text() == "送信: load 5"


# UT-PNL-02 実機につないでいるときは、負荷抵抗の操作を無効にする
#
# - **目的**: シミュレーションの条件を、実機に送らないことを確認する。
# - **技法**: 同値分割（シミュレータ / 実機 / 送れない）
# - **手順**:
#   1. シミュレータとして振る舞う取得元で画面を作り、refresh する
#   2. 実機として振る舞う取得元で画面を作り、refresh する
#   3. 送れない取得元（終了した）で画面を作り、refresh する
# - **期待値**:
#   - 手順 1: 運転と負荷抵抗の変更がどちらも有効
#   - 手順 2: 運転は有効、負荷抵抗の変更は無効
#   - 手順 3: すべて無効
# - **Verifies**: SPEC-TOOL-010
def test_panel_disables_load_for_hardware(app):
    windows = []  # 画面を最後まで残す（パネルだけ持つと、画面と一緒に消される）

    def panel_for(src: RecordingSource):
        win = WaveformWindow(DisplayController(SampleBuffer()), Acquisition(src, SampleBuffer()))
        win.refresh()
        windows.append(win)
        return win.control_panel

    sim = panel_for(RecordingSource(simulation=True))
    assert sim.run_button.isEnabled() and sim.load_button.isEnabled()
    hw = panel_for(RecordingSource(simulation=False))
    assert hw.run_button.isEnabled() and not hw.load_button.isEnabled()
    gone = panel_for(RecordingSource(simulation=True, connected=False))
    assert not gone.run_button.isEnabled() and not gone.load_button.isEnabled()


# UT-PNL-03 送れなかったときは理由をパネルに出す
#
# - **目的**: 接続先が閉じた後にボタンを押しても落ちず、理由が分かることを確認する。
# - **技法**: 異常系（送信の失敗）
# - **手順**:
#   1. 送るたびに失敗する取得元で画面を作り、停止を押す
# - **期待値**:
#   - パネルに "送信できません" で始まる理由が出る
# - **Verifies**: SPEC-TOOL-009
def test_panel_shows_send_error(app):
    src = RecordingSource(simulation=True, fail=True)
    win = WaveformWindow(DisplayController(SampleBuffer()), Acquisition(src, SampleBuffer()))
    win.control_panel.stop_button.click()
    assert win.control_panel.message.text().startswith("送信できません")


# UT-GUI-07 表示中の波形を CSV で保存する
#
# - **目的**: 画面に描いている範囲（流れる表示の時間幅、または全体）をそのまま CSV で残せることを確認する。
# - **技法**: 同値分割（流れる表示・全体）
# - **手順**:
#   1. RUN だけの 1,001 件（0〜10 s）を入れ、表示幅 5 s で refresh して保存する
#   2. 「全体」を押してから保存する
# - **期待値**:
#   - 手順 1: 501 件（5.00〜10.00 s）。1 行目はヘッダ。結果の欄にファイル名と件数
#   - 手順 2: 1,001 件
# - **Verifies**: SPEC-TOOL-011
def test_saves_displayed_waveform_as_csv(app, tmp_path):
    win = make_window(running(1001), window_s=5.0)
    win.refresh()
    path = tmp_path / "shown.csv"
    assert win.save_csv(path) == 501
    lines = path.read_text(encoding="utf-8").splitlines()
    assert lines[0] == CSV_HEADER
    assert lines[1].startswith("5.00,RUN") and lines[-1].startswith("10.00,RUN")
    assert "shown.csv（501 件）" in win.record_message.text()
    win.all_button.click()
    assert win.save_csv(tmp_path / "all.csv") == 1001


# UT-GUI-08 表示中のグラフを PNG で保存する
#
# - **目的**: 報告やレビューに貼れるように、3 段のグラフを画像で残せることを確認する。
# - **技法**: 画面のスモークテスト（offscreen）、異常系（書けない保存先）
# - **手順**:
#   1. 標準シナリオを描いて PNG に保存する
#   2. 存在しないフォルダの中に保存する
# - **期待値**:
#   - 手順 1: True。ファイルは PNG の署名で始まり、幅と高さはグラフの部品と同じ
#   - 手順 2: False。結果の欄に "保存できません"
# - **Verifies**: SPEC-TOOL-012
def test_saves_plots_as_png(app, tmp_path):
    win = make_window(scenario(301))
    win.refresh()
    path = tmp_path / "shown.png"
    assert win.save_png(path)
    data = path.read_bytes()
    assert data.startswith(b"\x89PNG\r\n\x1a\n")
    width = int.from_bytes(data[16:20], "big")
    height = int.from_bytes(data[20:24], "big")
    ratio = win.graphics.devicePixelRatioF()
    assert (width, height) == (
        round(win.graphics.width() * ratio),
        round(win.graphics.height() * ratio),
    )
    assert not win.save_png(tmp_path / "no-such-dir" / "x.png")
    assert win.record_message.text().startswith("保存できません")


def window_with_parameters(state: str = "STOP", simulation: bool = True):
    """設定値の一覧を受け取った画面と、送った行を記録する取得元を作る."""
    src = RecordingSource(simulation)
    buf = SampleBuffer()
    fill(buf, [Sample(0.0, state, 0, 0, 0)])
    acq = Acquisition(src, buf)
    for line in (
        "# param accel_rate_hz_s 50 1 200 Hz/s any",
        "# param oc_threshold_a 15 1 15 A stop",
        "# end params",
    ):
        acq.parameters.feed(line)
    return WaveformWindow(DisplayController(buf), acq), src


# UT-PNL-04 設定値の表で値を変える
#
# - **目的**: 表の入力欄から設定値を送り、送る前に誤りを止め、結果が表に出ることを確認する。
# - **技法**: 操作のテスト（送った行を記録する取得元）
# - **手順**:
#   1. 2 つの設定値の一覧を受け取った画面を refresh する
#   2. 加減速レートに 100 を入れて「変更」を押し、成功の返事を受け取って refresh する
#   3. 999 を入れて「変更」を押す
#   4. 「標準」を押す
# - **期待値**:
#   - 手順 1: 表に 2 行が出て、今の値は "50 Hz/s"
#   - 手順 2: "set accel_rate_hz_s 100.0" と "params" を送り、今の値は "100 Hz/s"、結果は "100 に変えました"
#   - 手順 3: 何も送らず、結果に範囲が出る
#   - 手順 4: "set accel_rate_hz_s 50.0" を送る
# - **Verifies**: SPEC-TOOL-015 SPEC-TOOL-017
def test_parameter_table_sends_and_shows_result(app):
    win, src = window_with_parameters()
    win.refresh()
    panel = win.parameter_panel
    assert not panel.isHidden() and list(panel.rows) == ["accel_rate_hz_s", "oc_threshold_a"]
    row = panel.rows["accel_rate_hz_s"]
    assert row.value.text() == "50 Hz/s"
    row.edit.setText("100")
    row.button.click()
    assert src.sent == ["set accel_rate_hz_s 100.0", "params"]
    win.acquisition.parameters.feed("# ok set accel_rate_hz_s 100 0.50")
    win.refresh()
    assert row.value.text() == "100 Hz/s" and row.result.text() == "100 に変えました"
    src.sent.clear()
    row.edit.setText("999")
    row.button.click()
    assert src.sent == []
    assert "範囲は 1〜200 Hz/s です" in row.result.text()
    row.restore.click()
    assert src.sent[0] == "set accel_rate_hz_s 50.0"


# UT-PNL-05 STOP でないときは保護の値を変えられず、対応しない相手では表を隠す
#
# - **目的**: 断られる操作を始めから選べないようにし、今までの接続先では画面が変わらないことを確認する。
# - **技法**: デシジョンテーブル（状態 × 設定値の種類）、同値分割（一覧の有無）
# - **手順**:
#   1. 状態 STOP・RUN・FAULT で、2 つの設定値の「変更」が押せるかを調べる
#   2. 一覧のない画面を作って refresh する
# - **期待値**:
#   - 手順 1: 加減速レートはいつでも押せる。過電流しきい値は STOP のときだけ押せる
#   - 手順 2: 表は隠れている
# - **Verifies**: SPEC-TOOL-015 SPEC-TOOL-017
def test_parameter_table_follows_state_and_support(app):
    for state, protection in (("STOP", True), ("RUN", False), ("FAULT", False)):
        win, _ = window_with_parameters(state)
        win.refresh()
        rows = win.parameter_panel.rows
        assert rows["accel_rate_hz_s"].button.isEnabled()
        assert rows["oc_threshold_a"].button.isEnabled() is protection, state
    win = make_window(running(10))
    win.refresh()
    assert win.parameter_panel.isHidden()


# UT-GUI-09 設定値を変えた時刻に縦線を引き、しきい値の破線も合わせる
#
# - **目的**: どの時刻に何を変えたかを、波形と並べて読めることを確認する。
# - **技法**: 画面のスモークテスト
# - **手順**:
#   1. 過電流しきい値を 10 A に、0.50 s に変えた返事を受け取り、2 回 refresh する
#   2. 記録を読み込む
# - **期待値**:
#   - 手順 1: 縦線は 3 段に 1 本ずつ（2 回目で増えない）。破線は ±10 A
#   - 手順 2: 縦線はなくなり、破線は ±15 A に戻り、表は隠れる
# - **Verifies**: SPEC-TOOL-016
def test_change_marks_and_threshold_line(app, tmp_path):
    win, _ = window_with_parameters()
    win.acquisition.parameters.feed("# ok set oc_threshold_a 10 0.50")
    win.refresh()
    win.refresh()
    assert win.change_marks.count == 3
    assert [line.value() for line in win.oc_lines] == [10, -10]
    path = tmp_path / "r.csv"
    path.write_text(f"{CSV_HEADER}\n0.00,STOP,0.00,0.00,0.000\n", encoding="utf-8")
    win.open_recording(path, speed=0)
    win.refresh()
    win.acquisition.stop()
    assert win.change_marks.count == 0
    assert [line.value() for line in win.oc_lines] == [15, -15]
    assert win.parameter_panel.isHidden()


def window_with_variables():
    """変数の一覧（12 個）と 0〜0.10 s の波形を受け取った画面と、送った行を記録する取得元を作る."""
    win, src = window_with_parameters("RUN")
    fill(win.controller.buffer, [Sample(0.01 * k, "RUN", 50, 200, 10) for k in range(1, 11)])
    names = [("freq_hz", "Hz"), ("target_hz", "Hz"), ("run_cmd", "-"), ("oc_count", "回")]
    for name, unit in [*names, *((f"x{i}", "X") for i in range(8))]:
        win.acquisition.variables.feed(f"# var {name} {unit}")
    win.acquisition.variables.feed("# end vars")
    win.refresh()
    return win, src


# UT-PNL-06 変数をチェックで選ぶ
#
# - **目的**: 見たい変数を画面で選び、上限を超えて選べないことを確認する。
# - **技法**: 操作のテスト（送った行を記録する取得元）、境界値分析（8 個）
# - **手順**:
#   1. 12 個の一覧を受け取り、target_hz と run_cmd を選ぶ
#   2. 合わせて 8 個になるまで選ぶ
#   3. すべて外す
#   4. 断った返事を受け取る
# - **期待値**:
#   - 始め: いつも出ている freq_hz は、チェックが付いたまま操作できない
#   - 手順 1: "watch target_hz"、"watch target_hz,run_cmd" を送る
#   - 手順 2: 残りの変数は選べなくなる。選んだ変数は外せる
#   - 手順 3: "watch off" を送る
#   - 手順 4: 理由が出る
# - **Verifies**: SPEC-TOOL-018
def test_variable_checks_send_watch(app):
    win, src = window_with_variables()
    panel = win.variable_panel
    checks = panel.checks
    assert not panel.isHidden()
    assert checks["freq_hz"].isChecked() and not checks["freq_hz"].isEnabled()
    checks["target_hz"].click()
    checks["run_cmd"].click()
    assert src.sent == ["watch target_hz", "watch target_hz,run_cmd"]
    for i in range(6):
        checks[f"x{i}"].click()
    win.refresh()
    assert not checks["x6"].isEnabled() and checks["x5"].isEnabled()
    for name in ("target_hz", "run_cmd", *(f"x{i}" for i in range(6))):
        checks[name].click()
    assert src.sent[-1] == "watch off"
    win.acquisition.variables.feed("# error watch 理由")
    win.refresh()
    assert checks["x6"].isEnabled() and panel.message.text() == "理由"


# UT-PNL-07 ベクトル制御につなぐと、計測の間隔を選べ、負荷抵抗は操作できない
#
# - **目的**: 接続先が対応している操作だけを選べることを確認する。
# - **技法**: 操作のテスト（送った行を記録する取得元）、同値分割（間隔・負荷トルクの有無）
# - **手順**:
#   1. 間隔と負荷トルクのない一覧を受け取った画面を調べる
#   2. 間隔 10・1 のある一覧と、負荷トルクのある設定値の一覧を受け取り、1 ms を選ぶ
#   3. 受け付けた返事を受け取る
# - **期待値**:
#   - 手順 1: 間隔の欄は隠れ、負荷抵抗は変えられる
#   - 手順 2: 間隔の欄が出て "period 1" を送り、返事が来るまで表示は 10 ms。負荷抵抗は変えられない
#   - 手順 3: 表示が 1 ms になる
# - **Verifies**: SPEC-TOOL-021
def test_vector_control_options(app):
    win, src = window_with_variables()
    combo = win.variable_panel.period_combo
    assert combo.isHidden() and win.control_panel.load_button.isEnabled()
    for line in ("# var iq_a A", "# period 10", "# period 1", "# end vars"):
        win.acquisition.variables.feed(line)
    for line in ("# param load_nm 0 0 10 N·m any", "# end params"):
        win.acquisition.parameters.feed(line)
    win.refresh()
    assert not combo.isHidden() and not win.control_panel.load_button.isEnabled()
    combo.setCurrentIndex(1)
    combo.activated.emit(1)
    assert src.sent[-1] == "period 1"
    win.refresh()
    assert combo.currentData() == 10
    win.acquisition.variables.feed("# ok period 1")
    win.refresh()
    assert combo.currentData() == 1


# UT-PNL-08 評価ボードには、最初の行が届いてから一覧を頼む
#
# - **目的**: ボードが後から起動しても一覧を受け取れ、前の選択が残らず、選べる数がボードの上限になることを確認する。
# - **技法**: 操作のテスト（送った行を記録する取得元）、境界値分析（4 個）
# - **手順**:
#   1. ボードから何も届かないうちに再描画する
#   2. 波形の行が 1 つ届いてから再描画する
#   3. 変数 6 個と上限 4、設定値 1 個の一覧を受け取って再描画する
#   4. 変数を 4 個選ぶ
# - **期待値**:
#   - 手順 1: 何も送らない
#   - 手順 2: params と vars を 1 回ずつ送る。一覧は隠れている
#   - 手順 3: "watch off" を送り、一覧と設定値の表が出る。見出しは 4 個。負荷抵抗は変えられない
#   - 手順 4: 5 個目は選べなくなる
# - **Verifies**: SPEC-TOOL-022
def test_board_is_queried_after_first_row(app):
    src = BoardSource()
    acq = Acquisition(src, SampleBuffer())
    win = WaveformWindow(DisplayController(acq.buffer), acq)
    panel = win.variable_panel

    def wait(condition) -> None:
        deadline = time.monotonic() + 5.0
        while not condition():
            assert time.monotonic() < deadline
            time.sleep(0.005)

    acq.start()
    try:
        win.refresh()
        assert src.sent == []
        src.received.put("0.00,STOP,0.00,0.00,0.000")
        wait(lambda: acq.stats().accepted == 1)
        win.refresh()
        win.refresh()
        assert sorted(src.sent) == ["params", "vars"] and panel.isHidden()
        for line in (
            *(f"# var x{i} A" for i in range(6)),
            "# max 4",
            "# end vars",
            "# param v_per_hz 4 0.5 8 V/Hz any",
            "# end params",
        ):
            src.received.put(line)
        wait(lambda: acq.variables.variables and acq.parameters.parameters)
        win.refresh()
        assert src.sent[2] == "watch off" and not panel.isHidden()
        assert "4 個まで" in panel.title.text()
        assert not win.parameter_panel.isHidden()
        assert not win.control_panel.load_button.isEnabled()
        for i in range(4):
            panel.checks[f"x{i}"].click()
        win.refresh()
        assert src.sent[-1] == "watch x0,x1,x2,x3"
        assert panel.checks["x3"].isEnabled() and not panel.checks["x4"].isEnabled()
    finally:
        acq.stop()


# UT-GUI-10 選んだ変数を、単位の同じグラフに重ね、なければグラフを足す
#
# - **目的**: 目標と実際の値を重ねて見られ、選択を外すと今までの 3 段に戻ることを確認する。
# - **技法**: 画面のスモークテスト、状態遷移テスト（なし → 3 つ → 1 つ → なし）
# - **手順**:
#   1. target_hz・run_cmd・oc_count が選ばれ、0.05〜0.07 s の値を受け取り、設定値を変えた返事も受け取る
#   2. 表示中の範囲を CSV で保存する
#   3. oc_count だけにする
#   4. 選択をなくす
# - **期待値**:
#   - 手順 1: target_hz は周波数のグラフに重なり、単位なしと「回」のグラフが 1 つずつ増える。変更の縦線は 5 段すべてに出る
#   - 手順 2: 1 行目は名前、続いて 3 行。今までの CSV の保存は変わらない
#   - 手順 3: 増えたグラフは 1 つで、今までの波形が残る
#   - 手順 4: 3 段だけになり、周波数のグラフの線は 1 本
# - **Verifies**: SPEC-TOOL-016 SPEC-TOOL-019 SPEC-TOOL-020
def test_selected_variables_are_drawn_by_unit(app, tmp_path):
    win, _ = window_with_variables()
    store = win.acquisition.variables
    store.feed("# ok watch target_hz,run_cmd,oc_count")
    for k in (5, 6, 7):
        store.feed(f"@0.0{k},50.0000,1.0000,{k}.0000")
    win.acquisition.parameters.feed("# ok set accel_rate_hz_s 100 0.05")
    win.refresh()
    curves = win.trace_curves
    assert curves.curves["target_hz"] in win.plots[0].items
    assert list(curves.extra) == ["", "回"]
    assert list(curves.curves["oc_count"].getData()[1]) == [5, 6, 7]
    assert win.change_marks.count == 5
    path = tmp_path / "v.csv"
    assert win.save_variables(path) == 3
    text = path.read_text(encoding="utf-8").splitlines()
    assert text[:2] == ["time_s,target_hz,run_cmd,oc_count", "0.05,50.0000,1.0000,5.0000"]
    assert win.save_csv(tmp_path / "w.csv") == 11

    store.feed("# ok watch oc_count")
    win.refresh()
    assert list(curves.extra) == ["回"]
    assert list(curves.curves["oc_count"].getData()[1]) == [5, 6, 7]

    store.feed("# ok watch off")
    win.refresh()
    assert curves.extra == {} and curves.curves == {}
    assert len(win.plots[0].listDataItems()) == 1 and win.plots[0].legend is None


# UT-PNL-13 信号を種類ごとに並べ、まとめて選ぶ
#
# - **目的**: 信号が多くても、種類から探せて、全部を一度に選べることを確認する。
# - **技法**: 操作のテスト（送った行を記録する取得元）、境界値分析（全部が選べる数に収まる・超える）
# - **手順**:
#   1. ディジタル 1・アナログ 2（1 つはいつも出ている freq_hz）・変数 1 の一覧を、上限 32 で受け取る
#   2. 「すべて選ぶ」、「すべて外す」の順に押す
#   3. 上限が 2 の一覧に替えて、「すべて選ぶ」を押す
# - **期待値**:
#   - 手順 1: 見出しと変数が、ディジタル信号・アナログ信号・変数の順に並ぶ
#   - 手順 2: freq_hz のほかの 3 つを選ぶ指令、"watch off" の順に送る。freq_hz のチェックは残る
#   - 手順 3: 始めの 2 つだけを選ぶ
# - **Verifies**: SPEC-TOOL-018
def test_signals_are_grouped_by_kind(app):
    win, src = window_with_parameters("RUN")
    panel, store = win.variable_panel, win.acquisition.variables
    signals = ("freq_hz Hz analog", "vq_v V variable", "iu_a A analog", "gate_on - digital")
    for line in (*(f"# var {v}" for v in signals), "# max 32", "# end vars"):
        store.feed(line)
    win.refresh()
    texts = [panel.box.itemAt(i).widget().text() for i in range(panel.box.count())]
    assert texts == [
        "<b>ディジタル信号</b>",
        "モータ: ゲート",
        "<b>アナログ信号</b>",
        "出力周波数 [Hz]",
        "U 相電流 [A]",
        "<b>変数</b>",
        "q 軸の電圧指令 [V]",
    ]
    panel.all_button.click()
    assert src.sent[-1] == "watch vq_v,iu_a,gate_on"
    panel.none_button.click()
    assert src.sent[-1] == "watch off" and panel.checks["freq_hz"].isChecked()

    for line in (*(f"# var {v}" for v in signals), "# max 2", "# end vars"):
        store.feed(line)
    panel.all_button.click()
    assert src.sent[-1] == "watch vq_v,iu_a"


# UT-GUI-12 ディジタル信号は、1 つのグラフの中で段を分けて描く
#
# - **目的**: 0 と 1 の信号をいくつ選んでも、線が重ならずに見分けられることを確認する。
# - **技法**: 画面のスモークテスト、同値分割（ディジタル・アナログ・単位のない変数）
# - **手順**:
#   1. gate_on・fault（ディジタル）、iu_a（アナログ）、state（単位のない変数）を選び、2 行の値を受け取る
#   2. 表示中の範囲を CSV で保存する
#   3. iu_a だけにする
# - **期待値**:
#   - 手順 1: ディジタル信号のグラフは 1 つで、線の色はどれも違う。gate_on が上の段（1.0〜1.6）、fault が下の段（0〜0.6）。iu_a は電流のグラフに重なり、state は別のグラフになる
#   - 手順 2: 段を分ける前の、0 と 1 の値が保存される
#   - 手順 3: 足したグラフはなくなる。iu_a の線の色は変わらない
# - **Verifies**: SPEC-TOOL-019 SPEC-TOOL-020
def test_digital_signals_are_drawn_in_lanes(app, tmp_path):
    win, _ = window_with_parameters("RUN")
    fill(win.controller.buffer, [Sample(0.01 * k, "RUN", 50, 200, 10) for k in range(1, 11)])
    store = win.acquisition.variables
    signals = ("gate_on - digital", "fault - digital", "iu_a A analog", "state - variable")
    for line in (*(f"# var {v}" for v in signals), "# max 32", "# end vars"):
        store.feed(line)
    store.feed("# ok watch gate_on,fault,iu_a,state")
    store.feed("@0.05,1,0,2.5,1")
    store.feed("@0.06,0,1,0,2")
    win.refresh()
    curves = win.trace_curves
    assert list(curves.extra) == ["digital", ""]
    assert list(curves.curves["gate_on"].getData()[1]) == [1.6, 1.0]
    assert list(curves.curves["fault"].getData()[1]) == [0.0, 0.6]
    assert curves.curves["iu_a"] in win.plots[2].items
    pens = {n: c.opts["pen"] for n, c in curves.curves.items()}
    assert len({p.color().name() for p in pens.values()}) == 4
    path = tmp_path / "v.csv"
    assert win.save_variables(path) == 2
    assert path.read_text(encoding="utf-8").splitlines()[1] == "0.05,1.0000,0.0000,2.5000,1.0000"
    store.feed("# ok watch iu_a")
    win.refresh()
    assert curves.extra == {}
    assert curves.curves["iu_a"].opts["pen"] == pens["iu_a"]


def window_with_capture(**kw) -> tuple[WaveformWindow, RecordingSource]:
    """1 ms ごとの記録ができる接続先につないだ画面を作る."""
    src = RecordingSource(simulation=False, **kw)
    buf = SampleBuffer()
    fill(buf, running(11))
    win = WaveformWindow(DisplayController(buf), Acquisition(src, buf))
    for line in ("# var a A", "# end vars"):
        win.acquisition.variables.feed(line)
    return win, src


# UT-PNL-09 1 ms ごとの記録を始め、今の前後を送らせる
#
# - **目的**: 対応している接続先でだけ操作が出て、押したとおりの指令を送り、送れないときは元に戻ることを確認する。
# - **技法**: 状態遷移テスト（対応なし → 対応あり → 記録中 → やめる）、異常系
# - **手順**:
#   1. 対応を知らせない接続先で再描画し、"# capture 1" を受け取って再描画する
#   2. 「1 ms の記録」にチェックを付け、受け付けた返事を受け取って、「今を記録」を押す
#   3. 記録の途中の行を受け取る
#   4. チェックを外す
#   5. 別の接続先に替える
#   6. 送ると失敗する接続先で、チェックを付ける
# - **期待値**:
#   - 手順 1: 始めは隠れていて、対応が分かると出る。前の設定が残らないように "capture off" を 1 回だけ送る
#   - 手順 2: "capture on"、"capture now" を送る。「今を記録」は、受け付けられるまで押せない
#   - 手順 3: 「受信中 1 / 2 行」と出る
#   - 手順 4: "capture off" を送る
#   - 手順 5: 隠れて、チェックが外れる
#   - 手順 6: チェックが元に戻る
# - **Verifies**: SPEC-TOOL-023
def test_capture_panel_sends_commands(app):
    win, src = window_with_capture()
    panel, store = win.variable_panel.capture, win.acquisition.captures
    win.refresh()
    assert panel.isHidden() and "capture off" not in src.sent
    store.feed("# capture 1")
    win.refresh()
    win.refresh()
    assert not panel.isHidden() and src.sent.count("capture off") == 1
    assert not panel.now_button.isEnabled() and not panel.save_button.isEnabled()

    panel.check.click()
    assert src.sent[-1] == "capture on"
    win.refresh()
    assert not panel.now_button.isEnabled()
    store.feed("# ok capture on")
    win.refresh()
    panel.now_button.click()
    assert src.sent[-1] == "capture now"

    store.feed("# capture now 0.050 2")
    store.feed("^0.049,1.00,0")
    win.refresh()
    assert panel.message.text() == "受信中 1 / 2 行"
    panel.check.click()
    assert src.sent[-1] == "capture off"

    panel.check.setChecked(True)
    win.variable_panel.set_acquisition(Acquisition(RecordingSource(False), SampleBuffer()))
    assert not panel.check.isChecked()
    panel.update_state()
    assert panel.isHidden()

    win, _ = window_with_capture(fail=True)
    win.variable_panel.capture.check.click()
    assert not win.variable_panel.capture.check.isChecked()


# UT-GUI-11 1 ms ごとの記録を、電流のグラフに重ね、判定の回数をグラフに足す
#
# - **目的**: 届いた記録が描かれ、保存でき、別の接続先に替えると消えることを確認する。
# - **技法**: 画面のスモークテスト、状態遷移テスト（なし → あり → 新しい記録 → なし）
# - **手順**:
#   1. 記録がないときに保存する
#   2. 3 行の記録を受け取り、設定値を変えた返事も受け取って、再描画する
#   3. CSV で保存する
#   4. 2 行の新しい記録を受け取る
#   5. 記録の CSV を読み込む
# - **期待値**:
#   - 手順 1: 0 行で、ファイルはできない
#   - 手順 2: 電流のグラフの線は 3 点。回数のグラフが 1 つ増え、変更の縦線は 4 段すべてに出る
#   - 手順 3: 見出しと 3 行
#   - 手順 4: グラフは増えず、線は 2 点になる
#   - 手順 5: 回数のグラフがなくなり、線は 0 点
# - **Verifies**: SPEC-TOOL-023 SPEC-TOOL-024
def test_capture_is_drawn_and_saved(app, tmp_path):
    win, _ = window_with_capture()
    store, curves = win.acquisition.captures, win.capture_curves
    path = tmp_path / "c.csv"
    assert win.save_capture(path) == 0 and not path.exists()

    for line in ("# capture 1", "# capture fault 0.051 3", "^0.049,-15.50,3", "^0.050,16.00,4"):
        store.feed(line)
    store.feed("^0.051,16.25,0")
    store.feed("# end capture")
    win.acquisition.parameters.feed("# ok set accel_rate_hz_s 100 0.05")
    win.refresh()
    assert list(curves.current_curve.getData()[1]) == [-15.5, 16.0, 16.25]
    assert list(curves.count_curve.getData()[1]) == [3, 4, 0]
    assert curves.count_plot.getViewBox().linkedView(0) is win.plots[0].getViewBox()
    assert win.change_marks.count == 4
    assert win.variable_panel.capture.message.text() == "FAULT: 0.051 s（3 行）"
    assert win.variable_panel.capture.save_button.isEnabled()
    assert win.save_capture(path) == 3
    assert path.read_text(encoding="utf-8").splitlines() == [
        "time_s,current_a,oc_count",
        "0.049,-15.500,3",
        "0.050,16.000,4",
        "0.051,16.250,0",
    ]

    plot = curves.count_plot
    for line in ("# capture now 0.060 2", "^0.060,1.00,0", "^0.061,2.00,0", "# end capture"):
        store.feed(line)
    win.refresh()
    assert curves.count_plot is plot and list(curves.current_curve.getData()[1]) == [1.0, 2.0]

    recording = tmp_path / "w.csv"
    win.save_csv(recording)
    win.open_recording(recording, 0.0)
    try:
        assert curves.count_plot is None
        data = curves.current_curve.getData()[1]
        assert data is None or len(data) == 0
    finally:
        win.acquisition.stop()


def window_with_motor(qt_app, motor_source) -> tuple[WaveformWindow, RecordingSource]:
    """仮想評価ボードにつないだ画面を作る（ファームウェアは設定値を 1 つ持つ）."""
    src, buf = RecordingSource(simulation=False), SampleBuffer()
    fill(buf, running(11))
    motor = Acquisition(motor_source, SampleBuffer())
    win = WaveformWindow(DisplayController(buf), Acquisition(src, buf, motor))
    for line in ("# param v_per_hz 4 0.5 8 V/Hz any", "# end params"):
        win.acquisition.parameters.feed(line)
    for line in ("# param load_nm 0 0 30 N·m any", "# end params"):
        motor.parameters.feed(line)
    return win, src


# UT-PNL-10 仮想モータの負荷トルクを、設定値の表から変える
#
# - **目的**: ファームウェアの設定値と同じ操作で、指令が正しい相手に届くことを確認する。
# - **技法**: 同値分割（ファームウェアの値・仮想モータの値・範囲の外）、状態遷移テスト（切断）
# - **手順**:
#   1. 仮想モータと一緒につないで再描画する
#   2. 負荷トルクに 5、次に 31 を入れて「変更」を押す。V/f 比に 3 を入れて「変更」を押す
#   3. 仮想モータとファームウェアの、変えた返事を受け取って再描画し、負荷トルクの「標準」を押す
#   4. 仮想モータとの接続を切って再描画する
# - **期待値**:
#   - 手順 1: 表に 2 行が出て、負荷抵抗の欄は隠れる。つながっていない理由は出ない
#   - 手順 2: 5 は仮想モータ、3 はファームウェアだけに送る。31 は送らずに理由を出す
#   - 手順 3: 値が 5 になり、両方の変更に縦線が出る。「標準」は 0 を送る
#   - 手順 4: 負荷トルクは押せなくなり、理由が出る。V/f 比は押せるまま
# - **Verifies**: SPEC-TOOL-025 SPEC-TOOL-026
def test_motor_load_is_changed_from_table(app):
    source = BoardSource()
    source.simulation = True
    win, board = window_with_motor(app, source)
    motor, panel = win.acquisition.motor, win.parameter_panel
    motor.start()
    try:
        win.refresh()
        assert list(panel.rows) == ["v_per_hz", "load_nm"] and "params" in source.sent
        assert win.control_panel.load_spin.isHidden() and panel.motor_message.isHidden()
        load, ratio = panel.rows["load_nm"], panel.rows["v_per_hz"]
        assert load.button.isEnabled() and load.value.text() == "0 N·m"

        for row, text in ((load, "5"), (load, "31"), (ratio, "3")):
            row.edit.setText(text)
            row.button.click()
        assert [s for s in source.sent if s != "params"] == ["set load_nm 5.0"]
        assert [s for s in board.sent if s != "params"] == ["set v_per_hz 3.0"]
        assert "範囲は 0〜30 N·m" in load.result.text()

        motor.parameters.feed("# ok set load_nm 5 0.050")
        win.acquisition.parameters.feed("# ok set v_per_hz 3 0.060")
        win.refresh()
        assert load.value.text() == "5 N·m" and win.change_marks.count == 6
        load.restore.click()
        assert "set load_nm 0.0" in source.sent
    finally:
        motor.stop()
    win.refresh()
    assert not load.button.isEnabled() and ratio.button.isEnabled()
    assert "つながっていない" in panel.motor_message.text() and not panel.motor_message.isHidden()


# UT-PNL-11 つながらなかった理由を出し、記録を読み込むと消す
#
# - **目的**: 負荷トルクの行が出ない理由が分かり、別の接続先に替えると残らないことを確認する。
# - **技法**: 異常系、状態遷移テスト（仮想評価ボード → 記録の再生）
# - **手順**:
#   1. つながらなかった仮想モータと一緒に、設定値を返さないファームウェアにつなぎ、再描画する
#   2. 記録の CSV を読み込む
# - **期待値**:
#   - 手順 1: 表の場所に、理由だけが出る
#   - 手順 2: 表が隠れ、操作パネルの負荷抵抗の欄が出る
# - **Verifies**: SPEC-TOOL-026
def test_motor_failure_is_shown(app, tmp_path):
    buf = SampleBuffer()
    fill(buf, running(11))
    motor = Acquisition(RecordingSource(simulation=True, connected=False), SampleBuffer())
    motor.error = OSError("refused")
    win = WaveformWindow(
        DisplayController(buf), Acquisition(RecordingSource(simulation=False), buf, motor)
    )
    win.refresh()
    assert not win.parameter_panel.isHidden() and not win.parameter_panel.rows
    assert "refused" in win.parameter_panel.motor_message.text()

    path = tmp_path / "w.csv"
    win.save_csv(path)
    win.open_recording(path, 0.0)
    try:
        assert win.parameter_panel.isHidden() and not win.control_panel.load_spin.isHidden()
        assert win.parameter_panel.motor_message.text() == ""
    finally:
        win.acquisition.stop()


# UT-PNL-12 仮想モータの条件を、決めた時間だけ変える
#
# - **目的**: 時間の指定が仮想モータだけに付き、元に戻った時刻にも縦線が出ることを確認する。
# - **技法**: 同値分割（時間なし・あり、仮想モータ・ファームウェア）
# - **手順**:
#   1. 時間を 0.2 s にして、負荷トルクを 5、V/f 比を 3 に変える
#   2. 変えた返事と、元に戻った返事を受け取って再描画する
#   3. 負荷トルクの「標準」を押す。時間を 0 に戻し、負荷トルクを 6 に変える
# - **期待値**:
#   - 手順 1: 負荷トルクの指令にだけ "for 0.2" が付く
#   - 手順 2: 値は 0 に戻り、縦線は 2 つの時刻に出る
#   - 手順 3: どちらも "for" は付かない
# - **Verifies**: SPEC-TOOL-027 SPEC-TOOL-028
def test_motor_condition_is_changed_for_a_while(app):
    win, board = window_with_motor(app, RecordingSource(simulation=True))
    motor, panel = win.acquisition.motor, win.parameter_panel
    win.refresh()
    panel.duration.setValue(0.2)
    for name, text in (("load_nm", "5"), ("v_per_hz", "3")):
        panel.rows[name].edit.setText(text)
        panel.apply(name)
    assert "set load_nm 5.0 for 0.2" in motor.source.sent and "set v_per_hz 3.0" in board.sent

    motor.parameters.feed("# ok set load_nm 5 0.050")
    motor.parameters.feed("# ok set load_nm 0 0.250")
    win.refresh()
    assert panel.rows["load_nm"].value.text() == "0 N·m" and win.change_marks.count == 6

    panel.restore("load_nm")
    panel.duration.setValue(0.0)
    panel.rows["load_nm"].edit.setText("6")
    panel.apply("load_nm")
    sent = [s for s in motor.source.sent if s != "params"]
    assert sent[-2:] == ["set load_nm 0.0", "set load_nm 6.0"]


# UT-PNL-14 制御方式を画面で切り替える
#
# - **目的**: STOP のときだけ制御方式を選べ、切り替わると信号の選択と図が新しくなることを確認する。
# - **技法**: 操作のテスト（送った行を記録する取得元）、状態遷移（STOP・RUN）、同値分割（切り替えられる・られない接続先）
# - **手順**:
#   1. 制御方式のない一覧を受け取った画面を調べる
#   2. 制御方式のある一覧を受け取り、変数を 1 つ選んでから、ベクトル制御を選ぶ
#   3. 切り替わった返事と、ベクトル制御の一覧を受け取る
#   4. RUN になる
#   5. 断った返事を受け取る
# - **期待値**:
#   - 手順 1: 選択欄は隠れている
#   - 手順 2: 選択欄が出て "set control_mode 1.0" を送り、返事が来るまで表示は V/f 制御。設定値の表には、制御方式の行がない
#   - 手順 3: STOP でも、シナリオの実行中は選べない。表示がベクトル制御になり、図もベクトル制御になる。変数は選ばれていない
#   - 手順 4: 選べなくなる
#   - 手順 5: 理由が出る
# - **Verifies**: SPEC-TOOL-042
def test_control_mode_is_switched_from_panel(app, monkeypatch):
    win, src = window_with_parameters()
    acq, combo = win.acquisition, win.control_panel.mode_combo
    win.refresh()
    assert combo.isHidden()

    def lists(mode: int, names: str) -> None:
        for line in (f"# param control_mode {mode} 0 1 - stop", "# end params"):
            acq.parameters.feed(line)
        for name in names.split():
            acq.variables.feed(f"# var {name} A")
        acq.variables.feed("# end vars")
        win.refresh()

    lists(0, "freq_hz target_hz")
    assert not combo.isHidden() and combo.isEnabled() and combo.currentText() == "V/f 制御"
    assert "control_mode" not in win.parameter_panel.rows
    win.variable_panel.checks["target_hz"].click()
    combo.setCurrentIndex(1)
    combo.activated.emit(1)
    assert src.sent[-1] == "set control_mode 1.0"
    win.refresh()
    assert combo.currentText() == "V/f 制御"

    acq._feed_reply("# ok set control_mode 1 0.10")
    lists(1, "freq_hz target_hz iq_ref_a")
    with monkeypatch.context() as m:
        m.setattr(type(win.scenario_panel), "running", property(lambda _: True))
        win.refresh()
        assert not combo.isEnabled()
    win.refresh()
    assert combo.isEnabled()
    assert combo.currentText() == "ベクトル制御"
    assert win.block_view.diagram.title == "ベクトル制御"
    assert not win.variable_panel.checks["target_hz"].isChecked()

    fill(win.controller.buffer, [Sample(0.2, "RUN", 1, 1, 1)])
    win.refresh()
    assert not combo.isEnabled()
    acq.parameters.feed("# error set control_mode 理由")
    win.refresh()
    assert win.control_panel.message.text() == "理由"
