"""オシロスコープの操作と制御ブロック図の画面のコンポーネントテスト（UT-OSC-01〜08）. 画面を出さない Qt（offscreen）で動かす."""

from __future__ import annotations

import os
import time
from collections.abc import Callable

import pytest

os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")
pg = pytest.importorskip("pyqtgraph")

from pyqtgraph.Qt import QtCore, QtTest  # noqa: E402
from test_acquisition import row  # noqa: E402
from test_display import fill, running  # noqa: E402
from test_gui import BoardSource, make_window, window_with_parameters  # noqa: E402

from waveform_viewer.acquisition import Acquisition  # noqa: E402
from waveform_viewer.buffer import SampleBuffer  # noqa: E402
from waveform_viewer.display import DisplayController, Mode  # noqa: E402
from waveform_viewer.gui import Optimize, WaveformWindow  # noqa: E402
from waveform_viewer.samples import Sample  # noqa: E402
from waveform_viewer.trigger import TriggerSource  # noqa: E402


@pytest.fixture(scope="module")
def app():
    """画面の部品を作るための Qt の準備."""
    return pg.mkQApp("test")


def wait(condition: Callable[[], bool]) -> None:
    """条件がそろうまで待つ."""
    limit = time.monotonic() + 5.0
    while not condition():
        assert time.monotonic() < limit, "時間切れ"
        time.sleep(0.005)


def drag(win: WaveformWindow, plot: int, start: tuple, end: tuple) -> None:
    """グラフの上を、幅と高さに対する割合の位置でドラッグする."""
    box = win.plots[plot].getViewBox()
    size = box.rect()
    points = [QtCore.QPointF(size.width() * x, size.height() * y) for x, y in (start, end)]
    win.graphics.box_started.emit()
    box.apply_box(*points)
    win.refresh()


def x_range(win: WaveformWindow) -> list[float]:
    """見えている時間の範囲."""
    return win.plots[0].viewRange()[0]


# UT-OSC-01 観測を止めると取り込みが止まり、運転停止の指令は送れる
#
# - **目的**: 観測の停止と運転の停止が別の操作で、観測を止めてもモータを止められることを確認する。
# - **技法**: 状態遷移テスト（観測中 → 停止 → 観測中）
# - **手順**:
#   1. 波形が届いている接続先で「観測停止」を押し、さらに波形と変数の行を届ける
#   2. 「運転停止」を押す
#   3. 「観測開始」を押し、波形を届ける
# - **期待値**:
#   - 手順 1: バッファと受信の件数は増えない。今の状態は分かる。「一時停止」は押せない
#   - 手順 2: "stop" を送る
#   - 手順 3: 流れる表示に戻り、バッファが増える
# - **Verifies**: SPEC-TOOL-036
def test_observation_stops_without_disconnecting(app):
    src, buf = BoardSource(), SampleBuffer()
    acq = Acquisition(src, buf)
    win = WaveformWindow(DisplayController(buf), acq)
    acq.start()
    for i in range(3):
        src.received.put(row(i))
    wait(lambda: len(buf) == 3)
    win.refresh()
    assert win.observe_button.text() == "観測停止" and win.observe_button.isEnabled()
    win.observe_button.click()
    src.received.put("0.03,FAULT,0,0,0")
    wait(lambda: acq.latest.state == "FAULT")
    win.refresh()
    assert len(buf) == 3 and acq.stats().received == 3
    assert win.observe_button.text() == "観測開始" and not win.pause_button.isEnabled()
    assert "観測停止中" in win.mode_label.text()
    win.control_panel.stop_button.click()
    assert src.sent[-1] == "stop"
    win.observe_button.click()
    src.received.put(row(500))
    wait(lambda: len(buf) == 4)
    assert win.refresh().mode is Mode.LIVE
    win.close()


# UT-OSC-02 四角で囲んで拡大・縮小し、1 回ずつ戻す
#
# - **目的**: 右へ囲むと拡大、左へ囲むと縮小になり、元の範囲に戻せることを確認する。
# - **技法**: 操作のテスト、同値分割（右・左・細長い・小さすぎる）
# - **手順**:
#   1. 10 s 分の流れる表示（表示幅 5 s）で、グラフの中央の半分を右へ囲む
#   2. 同じ四角を左へ囲む
#   3. 高さのない四角で囲む
#   4. 小さすぎる四角で囲む
#   5. 「拡大を戻す」を 3 回押す
# - **期待値**:
#   - 手順 1: 表示が止まり、時間の幅が半分になる。下のグラフも同じ範囲になる
#   - 手順 2: 元の範囲に戻る大きさに縮む
#   - 手順 3: 時間だけが変わり、縦軸は変わらない
#   - 手順 4: 何も変わらない
#   - 手順 5: 始めの範囲に戻り、ボタンが押せなくなる
# - **Verifies**: SPEC-TOOL-038
def test_box_zooms_in_and_out(app):
    win = make_window(running(1001))
    win.show()
    win.refresh()
    first = x_range(win)
    drag(win, 1, (0.25, 0.25), (0.75, 0.75))
    assert win.controller.mode is Mode.PAUSED
    assert x_range(win) == pytest.approx([6.25, 8.75], abs=0.05)
    assert win.plots[2].viewRange()[0] == pytest.approx([6.25, 8.75], abs=0.05)
    drag(win, 1, (0.75, 0.75), (0.25, 0.25))
    assert x_range(win) == pytest.approx(first, abs=0.05)
    y = win.plots[1].viewRange()[1]
    drag(win, 1, (0.5, 0.5), (0.75, 0.5))
    assert x_range(win) == pytest.approx([7.5, 8.75], abs=0.05)
    assert win.plots[1].viewRange()[1] == pytest.approx(y)
    before = x_range(win)
    drag(win, 1, (0.5, 0.5), (0.501, 0.501))
    assert x_range(win) == before
    for _ in range(3):
        assert win.undo_button.isEnabled()
        win.undo_button.click()
    assert x_range(win) == pytest.approx(first, abs=0.05)
    assert not win.undo_button.isEnabled()
    win.close()


# UT-OSC-03 拡大しているときは、見えている範囲だけを保存する
#
# - **目的**: 「表示中の波形」の保存が、画面に見えている範囲と一致することを確認する。
# - **技法**: 同値分割（拡大なし・拡大）
# - **手順**:
#   1. 10 s 分の表示（表示幅 5 s）を、中央の半分に拡大して保存する
# - **期待値**:
#   - 保存する件数は、見えている 2.5 s 分（約 250 件）
# - **Verifies**: SPEC-TOOL-011 SPEC-TOOL-038
def test_saves_only_visible_range(app, tmp_path):
    win = make_window(running(1001))
    win.show()
    win.refresh()
    drag(win, 0, (0.25, 0.25), (0.75, 0.75))
    assert win.save_csv(tmp_path / "zoom.csv") == pytest.approx(250, abs=5)
    win.close()


# UT-OSC-04 表示の最適化を、種類を選んで行う
#
# - **目的**: 種類ごとに、決まった軸だけが合うことを確認する。
# - **技法**: デシジョンテーブル（種類 × 流れる表示・止めた表示）
# - **手順**:
#   1. 出力電流 10 A・10 s 分の流れる表示で「縦軸と時間軸」を選ぶ
#   2. 「対称」「しきい値も入れる」を選ぶ
#   3. 一時停止して拡大し、「時間軸だけ」を選ぶ
#   4. 「縦軸だけ」を選び、ボタンの本体を押す
# - **期待値**:
#   - 手順 1: 表示幅が 10 s になる
#   - 手順 2: 電流の縦軸は ±10 A と ±15 A がちょうど入る範囲。次の再描画でも保つ
#   - 手順 3: 時間軸は全体になり、拡大した縦軸は変わらない。「拡大を戻す」で前の範囲に戻れる
#   - 手順 4: 電流の縦軸は 10 A の付近だけになり、しきい値の線（15 A）は入らない。ボタンは最後に選んだ種類を繰り返す
# - **Verifies**: SPEC-TOOL-039
def test_optimize_by_kind(app):
    win = make_window(running(1001))
    win.show()
    win.refresh()
    win.optimize(Optimize.BOTH)
    assert win.window_spin.value() == 10.0
    for kind, top in ((Optimize.SYMMETRIC, 11.0), (Optimize.THRESHOLD, 16.5)):
        win.optimize(kind)
        win.refresh()
        assert win.plots[2].viewRange()[1] == pytest.approx([-top, top], rel=0.01)
    drag(win, 2, (0.25, 0.3), (0.5, 0.4))
    zoomed_x, zoomed_y = win.plots[2].viewRange()
    win.optimize(Optimize.TIME)
    assert x_range(win) == pytest.approx([0.0, 10.01], abs=0.01)
    assert win.plots[2].viewRange()[1] == pytest.approx(zoomed_y)
    win.undo_button.click()
    assert x_range(win) == pytest.approx(zoomed_x)
    win.optimize(Optimize.VERTICAL)
    app.processEvents()
    lo, hi = win.plots[2].viewRange()[1]
    assert lo <= 10 <= hi and hi - lo < 2
    assert win.optimize_button.text().endswith("縦軸だけ")
    win.optimize_button.click()
    assert win.optimize_button.text().endswith("縦軸だけ")
    win.close()


# UT-OSC-05 トリガの条件と、1 目盛りの時間を画面で選ぶ
#
# - **目的**: 画面の入力が、表示の判断に正しく伝わることを確認する。
# - **技法**: 操作のテスト
# - **手順**:
#   1. 出力電流・下がるとき・5 A・繰り返し・前 0.5 s・後 2 s を選ぶ
#   2. 横線を 8 A の位置に動かす
#   3. FAULT に戻す
#   4. 1 目盛り 2 s を選び、次に表示幅を 7 s にする
# - **期待値**:
#   - 手順 1: 条件・動作・時間が伝わり、電流のグラフに横線が出る
#   - 手順 2: 値は 8 A になる
#   - 手順 3: 横線は消え、向きと値は選べなくなる
#   - 手順 4: 表示幅は 20 s。7 s は選択肢にないので、目盛りの欄は選んでいない状態になる
# - **Verifies**: SPEC-TOOL-003 SPEC-TOOL-037
def test_trigger_and_time_per_division_controls(app):
    win = make_window(running(100))
    ctl = win.controller
    win.source_combo.setCurrentIndex(win.source_combo.findData(TriggerSource.CURRENT))
    win.slope_combo.setCurrentIndex(1)
    win.level_spin.setValue(5.0)
    win.repeat_combo.setCurrentIndex(1)
    win.pre_spin.setValue(0.5)
    win.post_spin.setValue(2.0)
    c = ctl.trigger_condition
    assert (c.source, c.slope.value, c.level) == (TriggerSource.CURRENT, "falling", 5.0)
    assert ctl.trigger_repeat and (ctl.pre_trigger_s, ctl.post_trigger_s) == (0.5, 2.0)
    assert win.level_line in win.plots[2].items
    win.level_line.setValue(8.0)
    assert ctl.trigger_condition.level == 8.0
    win.source_combo.setCurrentIndex(0)
    assert win.level_line not in win.plots[2].items and not win.level_spin.isEnabled()
    win.div_combo.setCurrentIndex(win.div_combo.findData(2.0))
    win.div_combo.activated.emit(win.div_combo.currentIndex())
    assert ctl.window_s == 20.0
    win.window_spin.setValue(7.0)
    assert win.div_combo.currentIndex() == -1


# UT-OSC-06 カーソルで時刻の差と値を測る
#
# - **目的**: 2 本のカーソルが全部のグラフで同じ時刻を指し、測った値が表に出ることを確認する。
# - **技法**: 操作のテスト、状態遷移テスト（流れる表示 → 一時停止 → 消す）
# - **手順**:
#   1. 流れる表示でカーソルを出す
#   2. 一時停止し、2 段目のカーソル A を 8 s、B を 8.5 s に動かす
#   3. カーソルを消す
# - **期待値**:
#   - 手順 1: 画面の 1/3 と 2/3 の時刻にある
#   - 手順 2: 3 段とも同じ時刻になり、差は 0.500 s、1 / 差は 2 Hz。表の電流の A の値は 10
#   - 手順 3: 表も線も消える
# - **Verifies**: SPEC-TOOL-040
def test_cursors_measure_time_and_values(app):
    win = make_window(running(1001))
    win.refresh()
    win.cursor_check.setChecked(True)
    panel = win.cursor_panel
    assert panel.positions == pytest.approx([5 + 5 / 3, 5 + 10 / 3], abs=0.05)
    win.pause_button.click()
    lines = panel._lines
    lines[win.plots[1]][0].setValue(8.0)
    lines[win.plots[1]][1].setValue(8.5)
    win.refresh()
    assert all([line.value() for line in pair] == [8.0, 8.5] for pair in lines.values())
    assert "B − A 0.500 s" in panel.times.text() and "2 Hz" in panel.times.text()
    assert panel.table.item(2, 1).text() == "10"
    win.cursor_check.setChecked(False)
    assert panel.isHidden() and not lines


# UT-OSC-07 ブロック図の札を押すと、波形に出す信号が変わる
#
# - **目的**: 図の中の信号を押して、信号の一覧と同じ選択ができることを確認する。
# - **技法**: 操作のテスト、同値分割（選べる・いつも出ている・接続先にない）
# - **手順**:
#   1. freq_hz・target_hz を知らせる接続先で再描画する
#   2. 目標周波数・出力周波数・ゲートの札を押す
#   3. 選択が受け付けられ、値が届いた後に再描画する
#   4. 「ブロック図」のボタンを押す
# - **期待値**:
#   - 手順 1: V/f 制御の図が出る
#   - 手順 2: "watch target_hz" だけを送り、一覧のチェックも付く
#   - 手順 3: 札に 30 Hz と出て、線と同じ色になる
#   - 手順 4: 図が隠れる
# - **Verifies**: SPEC-TOOL-041
def test_diagram_chips_select_signals(app):
    win, src = window_with_parameters("RUN")
    fill(win.controller.buffer, [Sample(0.01 * k, "RUN", 50, 200, 10) for k in range(1, 11)])
    store = win.acquisition.variables
    for line in ("# var freq_hz Hz", "# var target_hz Hz", "# end vars"):
        store.feed(line)
    win.show()
    win.refresh()
    app.processEvents()
    assert not win.diagram_dock.isHidden() and "V/f 制御" in win.diagram_dock.windowTitle()
    src.sent.clear()
    for name in ("target_hz", "freq_hz", "gate_on"):
        QtTest.QTest.mouseClick(
            win.block_view,
            QtCore.Qt.MouseButton.LeftButton,
            pos=win.block_view.chip_center(name),
        )
    assert src.sent == ["watch target_hz"]
    assert win.variable_panel.checks["target_hz"].isChecked()
    store.feed("# ok watch target_hz")
    store.feed("@0.05,30.0")
    win.refresh()
    state = win.block_view.states["target_hz"]
    pen = win.trace_curves.curves["target_hz"].opts["pen"]
    assert state.text == "30 Hz" and state.color == pen.color().getRgb()[:3]
    win.diagram_button.click()
    assert win.diagram_dock.isHidden()
    win.close()


# UT-OSC-08 マウスのドラッグで四角を描き、離したときに拡大する
#
# - **目的**: 本物のマウスの操作（押す・動かす・離す）で、四角が出て、拡大と移動が切り替わることを確認する。
# - **技法**: 操作のテスト、同値分割（四角・移動）
# - **手順**:
#   1. 流れる表示で、周波数のグラフの中央の半分を、左上から右下へドラッグする
#   2. 「移動」に切り替え、右へドラッグする
# - **期待値**:
#   - 手順 1: 動かしている間は四角が見える。離すと消え、時間の幅が半分になる
#   - 手順 2: 時間の幅は変わらず、前の時刻が見える
# - **Verifies**: SPEC-TOOL-038
def test_mouse_drag_draws_box_or_pans(app):
    win = make_window(running(1001))
    win.show()
    win.refresh()
    app.processEvents()
    view, box = win.graphics.viewport(), win.plots[0].getViewBox()
    left = QtCore.Qt.MouseButton.LeftButton

    def at(x: float, y: float) -> QtCore.QPoint:
        size = box.rect()
        scene = box.mapToScene(QtCore.QPointF(size.width() * x, size.height() * y))
        return win.graphics.mapFromScene(scene)

    def drag_mouse(start: tuple, end: tuple) -> bool:
        """ドラッグし、離す前に四角が見えていたかを返す."""
        QtTest.QTest.mousePress(view, left, pos=at(*start))
        for k in (0.5, 1.0):
            x, y = (a + (b - a) * k for a, b in zip(start, end, strict=True))
            QtTest.QTest.mouseMove(view, at(x, y), 30)
            app.processEvents()
        shown = box.rbScaleBox.isVisible()
        QtTest.QTest.mouseRelease(view, left, pos=at(*end))
        win.refresh()
        app.processEvents()
        return shown

    assert drag_mouse((0.25, 0.25), (0.75, 0.75))
    assert not box.rbScaleBox.isVisible() and win.controller.mode is Mode.PAUSED
    lo, hi = x_range(win)
    assert (lo, hi) == pytest.approx((6.25, 8.75), abs=0.1)
    win.drag_combo.setCurrentIndex(1)
    assert not drag_mouse((0.25, 0.5), (0.75, 0.5))
    moved = x_range(win)
    assert moved[1] - moved[0] == pytest.approx(hi - lo) and moved[0] < lo - 1
    win.close()
