"""テストシナリオの画面（scenario_view と gui）のコンポーネントテスト（UT-SCV-01〜06）. 画面を出さない Qt（offscreen）で動かす."""

from __future__ import annotations

import os
import time
from collections.abc import Callable, Iterator

import pytest

os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")
pg = pytest.importorskip("pyqtgraph")

from test_scenario import OVERLOAD, FakeBoard, FakeSim, scenario  # noqa: E402

from waveform_viewer import templates  # noqa: E402
from waveform_viewer.acquisition import Acquisition  # noqa: E402
from waveform_viewer.buffer import SampleBuffer  # noqa: E402
from waveform_viewer.display import DisplayController, Mode  # noqa: E402
from waveform_viewer.gui import WaveformWindow  # noqa: E402
from waveform_viewer.scenario import parse  # noqa: E402
from waveform_viewer.scenario_run import Outcome, Step  # noqa: E402
from waveform_viewer.scenario_view import COLOR_FAILED, COLOR_NOW, DiagramView, arrange  # noqa: E402


@pytest.fixture(scope="module")
def app():
    """画面の部品を作るための Qt の準備."""
    return pg.mkQApp("test")


@pytest.fixture
def window(app) -> Iterator[tuple[WaveformWindow, FakeBoard]]:
    """評価ボードの代わりにつないだ画面."""
    source, buf = FakeBoard(), SampleBuffer()
    acq = Acquisition(source, buf, Acquisition(source.motor, SampleBuffer()))
    win = WaveformWindow(DisplayController(buf), acq)
    acq.start()
    yield win, source
    win.close()


def refresh_until(win: WaveformWindow, done: Callable[[], bool]) -> None:
    """条件がそろうまで描き直す."""
    limit = time.monotonic() + 10.0
    while not done():
        win.refresh()
        assert time.monotonic() < limit, "時間切れ"
        time.sleep(0.005)
    win.refresh()


# UT-SCV-01 段階を上から下へ並べ、矢印を描き方で分ける
#
# - **目的**: 戻る矢印や、飛び越す矢印があっても、図から消えないことを確認する。
# - **技法**: 同値分割（次の段階・離れた段階・不合格）
# - **手順**:
#   1. a → b → c → 合格 に、c から a へ戻る矢印、a から c へ飛ぶ矢印、b から不合格への矢印 3 本を足して並べる
# - **期待値**:
#   - 箱は a・b・c・合格 の順で重ならない。不合格は箱にならない
#   - 8 本の矢印がすべて、描き方のどれかに 1 回だけ入る
#   - 不合格のきっかけが 3 つある b は、ほかより高い
# - **Verifies**: SPEC-TOOL-033
def test_arranges_diagram():
    s = scenario(
        "[*] --> a",
        "a --> b : after 1 s",
        "a --> c : when state == RUN",
        "b --> 不合格 : when state == FAULT",
        "b --> 不合格 : when freq_hz > 60",
        "b --> 不合格 : when current_a > 9",
        "b --> c : after 1 s",
        "c --> a : after 1 s",
        "c --> 合格 : when state == STOP",
    )
    boxes = arrange(s)
    assert [b.stage for b in boxes] == ["a", "b", "c", "合格"]
    assert all(x.top + x.height < y.top for x, y in zip(boxes, boxes[1:], strict=False))
    drawn = [t for b in boxes for t in (*b.below, *b.jumps, *b.fails)]
    assert sorted(t.line for t in drawn) == sorted(t.line for t in s.transitions)
    assert [len(b.jumps) for b in boxes] == [1, 0, 1, 0]
    assert boxes[1].height > boxes[0].height


# UT-SCV-02 今の段階と、不合格に移った段階に色を付ける
#
# - **目的**: 図を見て、どこにいるか、どこで不合格になったかが分かることを確認する。
# - **技法**: 状態遷移テスト（何もない → 実行中 → 不合格）
# - **手順**:
#   1. 何もない図を描く。戻る矢印のあるシナリオを描き、a に入ったところを描く
#   2. a から不合格に移ったところを描く
# - **期待値**:
#   - 手順 1: a の箱の中が、今の段階の色になる
#   - 手順 2: a の箱の中が、不合格の色になる
# - **Verifies**: SPEC-TOOL-033
def test_colors_current_stage(app):
    view = DiagramView()
    view.grab()
    s = scenario(
        "[*] --> a : run 50",
        "a --> b : after 1 s",
        "a --> 不合格 : when state == FAULT",
        "b --> a : after 1 s",
        "b --> 合格 : when state == STOP",
    )
    view.show_scenario(s)
    view.resize(400, view.minimumHeight())
    box = view.box_of("a")

    def color() -> str:
        """箱の左の端の近く（文字のない所）の色."""
        return view.grab().toImage().pixelColor(view._left() + 6, box.top + 14).name()

    entered = Step("a", 1.0, "run 50")
    view.show_steps((entered,))
    assert color() == COLOR_NOW.name()
    view.failed_stage = "a"
    view.show_steps((entered, Step("不合格", 2.0, "when state == FAULT")))
    assert color() == COLOR_FAILED.name()
    view.show_scenario(None)
    assert not view.boxes and view.current == ""


# UT-SCV-03 画面から実行し、段階の縦線と結果を出して保存する
#
# - **目的**: 波形を見ながら実行し、後から段階の時刻を確かめられることを確認する。
# - **技法**: 状態遷移テスト（開く → 実行中 → 合格）
# - **手順**:
#   1. 波形を一時停止し、シナリオを開いて「実行」を押す
#   2. 終わるまで描き直し、結果を保存する
# - **期待値**:
#   - 手順 1: 開く前は「実行」を押せない。実行中は「中止」だけを押せ、波形は流れる表示に戻る
#   - 手順 2: 合格と出る。段階の縦線は、3 段のグラフに 3 本ずつ。CSV は見出しと 3 行
# - **Verifies**: SPEC-TOOL-033 SPEC-TOOL-034
def test_runs_scenario_from_window(window, tmp_path):
    win, _ = window
    panel = win.scenario_panel
    path = tmp_path / "s.mmd"
    path.write_text(OVERLOAD, encoding="utf-8")
    win.refresh()
    assert not panel.isHidden() and not panel.run_button.isEnabled()
    assert panel.save(tmp_path / "none.csv") == 0 and not (tmp_path / "none.csv").exists()

    win.toggle_pause()
    panel.open(path)
    assert panel.run_button.isEnabled() and not panel.abort_button.isEnabled()
    panel.run_button.click()
    assert win.controller.mode is Mode.LIVE
    assert panel.abort_button.isEnabled() and not panel.open_button.isEnabled()
    runner = panel.runner
    panel.start()  # 実行中は、重ねて始めない
    assert panel.runner is runner
    refresh_until(win, lambda: not panel.running)
    assert "合格" in panel.title.text() and panel.diagram.current == "合格"
    assert panel.message.isHidden()
    assert win.stage_marks.count == 9 and win.change_marks.count > 0

    out = tmp_path / "r.csv"
    assert panel.save(out) == 3
    rows = out.read_text(encoding="utf-8").splitlines()
    assert rows[0] == "time_s,stage,trigger" and len(rows) == 4
    assert rows[1].endswith(",加速,run 50") and rows[3].endswith(",合格,when state == FAULT")


# UT-SCV-04 中止すると止まり、画面を閉じても止まる
#
# - **目的**: 画面の操作をやめた後に、モータが回り続けないことを確認する。
# - **技法**: 状態遷移テスト（実行中 → 中止、実行中 → 記録の再生）
# - **手順**:
#   1. 終わらないシナリオを実行して「中止」を押し、結果を保存する
#   2. もう一度実行し、実行中に記録の CSV を読み込む
# - **期待値**:
#   - 手順 1: 中止と出て、停止指令を送る。CSV の最後の行に中止と出る
#   - 手順 2: 停止指令を送ってから切り替わり、シナリオの操作は隠れて、段階の縦線も消える
# - **Verifies**: SPEC-TOOL-031 SPEC-TOOL-033 SPEC-TOOL-034
def test_abort_stops_motor(window, tmp_path):
    win, source = window
    panel = win.scenario_panel
    path = tmp_path / "s.mmd"
    path.write_text(
        "stateDiagram-v2\n[*] --> a : run 50, load_nm = 2\na --> 合格 : when freq_hz > 60\n合格 --> [*]",
        encoding="utf-8",
    )
    panel.open(path)
    panel.run_button.click()
    refresh_until(win, lambda: panel.diagram.current == "a")
    panel.abort_button.click()
    refresh_until(win, lambda: not panel.running)
    assert panel.progress.outcome is Outcome.ABORTED and "中止" in panel.title.text()
    assert source.sent[-1] == "stop" and source.motor.sent[-1] == "set load_nm 0.0"
    assert panel.save(tmp_path / "r.csv") == 1
    assert (tmp_path / "r.csv").read_text(encoding="utf-8").splitlines()[-1] == ",中止,"

    refresh_until(win, lambda: win.last_frame.samples[-1].state == "STOP")
    panel.run_button.click()
    refresh_until(win, lambda: panel.diagram.current == "a")
    recording = tmp_path / "w.csv"
    win.save_csv(recording)
    win.open_recording(recording, 0.0)
    assert source.sent[-1] == "stop" and source.motor.sent[-1] == "set load_nm 0.0"
    assert panel.isHidden() and win.side.isHidden() and win.stage_marks.count == 0


# UT-SCV-05 誤りを出し、ファイルを直すと読み直す
#
# - **目的**: エディタで直しながら試せることを確認する。
# - **技法**: 状態遷移テスト（誤り → 正しい → なくなる）、異常系（始められない状態）
# - **手順**:
#   1. 書き方の誤ったファイルを開く
#   2. ファイルを正しく書き直す
#   3. FAULT のままで実行する
#   4. ファイルを消す
# - **期待値**:
#   - 手順 1: 行の番号が出て、実行できない
#   - 手順 2: 操作しなくても図が出て、実行できる
#   - 手順 3: 異常リセットが要ると出る
#   - 手順 4: 読み込めないと出る
# - **Verifies**: SPEC-TOOL-033
def test_reloads_changed_file(window, tmp_path, monkeypatch):
    monkeypatch.setattr("waveform_viewer.scenario_view.WATCH_PERIOD_S", 0.0)
    win, source = window
    panel = win.scenario_panel
    path = tmp_path / "s.mmd"
    path.write_text("stateDiagram-v2\n[*] -> a", encoding="utf-8")
    panel.open(path)
    assert "2 行目" in panel.message.text() and not panel.run_button.isEnabled()
    assert not panel.message.isHidden() and panel.scroll.isHidden()

    path.write_text(OVERLOAD, encoding="utf-8")
    refresh_until(win, lambda: panel.scenario is not None)
    assert panel.run_button.isEnabled() and panel.message.isHidden()
    assert [b.stage for b in panel.diagram.boxes] == [b.stage for b in arrange(parse(OVERLOAD))]

    source.state = "FAULT"
    refresh_until(win, lambda: win.last_frame.samples[-1].state == "FAULT")
    panel.run_button.click()
    refresh_until(win, lambda: not panel.running)
    assert "異常リセット" in panel.message.text()

    path.unlink()
    refresh_until(win, lambda: panel.scenario is None)
    assert "読み込めません" in panel.message.text()


# UT-SCV-06 テンプレートを選んで実行し、複製して直す
#
# - **目的**: 図を書かなくても、よくある動かし方を選ぶだけで試せることを確認する。
# - **技法**: 状態遷移テスト（選ぶ → 複製する → 実行する）、異常系（写せない場所）
# - **手順**:
#   1. シミュレータの代わりにつなぎ、設定値の一覧が届くのを待つ
#   2. 「起動 → 一定の速度 → 停止」を選ぶ。次に、一覧の始めの行を選ぶ
#   3. ないフォルダに複製する。次に、正しい場所に複製し、始めの目標を 20 Hz に書き直し、表示に目標周波数を足して実行する
# - **期待値**:
#   - 手順 1: V/f 制御で使えるテンプレートだけが並ぶ。複製はまだできない
#   - 手順 2: 題名と説明と図が出て、実行できる。始めの行を選んでも、開いたものは変わらない
#   - 手順 3: 写せない理由が出る。写した後は、一覧は始めの行に戻り、書き直した 20 Hz で動いて合格になる。信号の一覧で、目標周波数にチェックが付く。テンプレートは変わらない
# - **Verifies**: SPEC-TOOL-051 SPEC-TOOL-052
def test_selects_template(app, tmp_path, monkeypatch):
    monkeypatch.setattr("waveform_viewer.scenario_view.WATCH_PERIOD_S", 0.0)
    source, buf = FakeSim(), SampleBuffer()
    acq = Acquisition(source, buf)
    win = WaveformWindow(DisplayController(buf), acq)
    panel, box = win.scenario_panel, win.scenario_panel.template_box
    acq.start()
    try:
        refresh_until(win, lambda: box.count() > 1)
        names = [box.itemData(i).name for i in range(1, box.count())]
        assert "load_ramp_trip" in names and "step_response" not in names
        assert not panel.isHidden() and not panel.copy_button.isEnabled()

        index = names.index("start_stop") + 1
        box.setCurrentIndex(index)
        box.activated.emit(index)
        original = panel.path.read_bytes()
        assert "起動" in panel.title.text() and "30 Hz" in panel.note.text()
        assert panel.run_button.isEnabled() and panel.diagram.boxes
        box.setCurrentIndex(0)
        box.activated.emit(0)
        assert box.currentIndex() == index and panel.path.stem == "start_stop"

        panel.copy_to(tmp_path / "none" / "x.mmd")
        assert "複製できません" in panel.message.text() and panel.path.stem == "start_stop"
        mine = tmp_path / "mine.mmd"
        panel.copy_to(mine)
        assert panel.path == mine and box.currentIndex() == 0
        text = mine.read_text(encoding="utf-8").replace("run 30", "run 20")
        text = text.replace(">= 30", ">= 20").replace("%% 接続先", "%% 表示: target_hz\n%% 接続先")
        mine.write_text(text, encoding="utf-8")
        refresh_until(win, lambda: panel.scenario.start.label == "run 20")
        panel.run_button.click()
        assert not box.isEnabled() and not panel.copy_button.isEnabled()
        refresh_until(win, lambda: not panel.running)
        assert panel.progress.outcome is Outcome.PASSED, panel.progress.message
        assert win.variable_panel.checks["target_hz"].isChecked()
        assert "run 20" in source.sent and win.stage_marks.count == 12
        assert (templates.folder() / "start_stop.mmd").read_bytes() == original
    finally:
        win.close()
