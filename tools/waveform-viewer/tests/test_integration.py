"""コンポーネント統合テスト（IT-ACQ-01・02、IT-GUI-01・02）: 取得元・取得スレッド・バッファ・画面をつなぐ."""

from __future__ import annotations

import os
import time

import pytest

os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")
pg = pytest.importorskip("pyqtgraph")

from conftest import fake_sim  # noqa: E402
from test_acquisition import ListSource, row  # noqa: E402
from test_commands import ECHO_SIM  # noqa: E402
from test_display import fill, running, scenario  # noqa: E402
from test_gui import RecordingSource  # noqa: E402

from waveform_viewer.acquisition import Acquisition  # noqa: E402
from waveform_viewer.buffer import SampleBuffer  # noqa: E402
from waveform_viewer.display import DisplayController, Mode  # noqa: E402
from waveform_viewer.gui import WaveformWindow  # noqa: E402
from waveform_viewer.recording import save_csv  # noqa: E402
from waveform_viewer.samples import CSV_HEADER  # noqa: E402
from waveform_viewer.sources import ProcessSource  # noqa: E402


@pytest.fixture(scope="module")
def app():
    """テスト全体で 1 つの Qt アプリケーション."""
    return pg.mkQApp("waveform-viewer-test")


# IT-ACQ-01 実時間で届く行を、届いたそばからバッファに入れる
#
# - **目的**: プロセスの取得元と組み合わせ、終了を待たずに受信したサンプルを読み出せることを確認する。
# - **技法**: 結合（擬似シミュレータ、20 ms 間隔で 5 行）
# - **手順**:
#   1. 擬似シミュレータを取得し始める
#   2. 1 件目が入るまで待ち、その時点で取得が続いているかを見る
#   3. 終わるまで待つ
# - **期待値**:
#   - 手順 2: バッファに 1 件以上あり、取得はまだ動いている
#   - 手順 3: バッファに 5 件
# - **Verifies**: SPEC-TOOL-006 SPEC-TOOL-008
def test_samples_are_available_while_streaming():
    acq = Acquisition(
        ProcessSource(fake_sim([CSV_HEADER] + [row(i) for i in range(5)], period_s=0.2)),
        SampleBuffer(),
    )
    acq.start()
    deadline = time.monotonic() + 5.0
    while len(acq.buffer) == 0 and time.monotonic() < deadline:
        time.sleep(0.01)
    assert len(acq.buffer) >= 1
    assert acq.running
    acq.join(5.0)
    acq.stop()
    assert len(acq.buffer) == 5


# IT-ACQ-02 取得スレッドから指令を送れる
#
# - **目的**: 画面が取得スレッド（Acquisition）を通して指令を送れることを確認する。
# - **技法**: 結合（擬似シミュレータ）
# - **手順**:
#   1. 擬似シミュレータで取得を始め、Acquisition.send で "quit" を送る
# - **期待値**:
#   - 擬似シミュレータに届き、"got:quit" を受信する（変換できない行として数える）
# - **Verifies**: SPEC-TOOL-009
def test_acquisition_forwards_send():
    acq = Acquisition(ProcessSource(ECHO_SIM), SampleBuffer())
    acq.start()
    try:
        acq.send("quit")
        deadline = time.monotonic() + 5.0
        while acq.stats().received < 1 and time.monotonic() < deadline:
            time.sleep(0.01)
        assert acq.stats().received == 1
        assert acq.stats().rejected == 1
    finally:
        acq.stop()


# IT-GUI-01 受信の件数と取得元の終了を表示し、閉じると取得を止める
#
# - **目的**: 画面の下に受信・破棄の件数を出し、ウィンドウを閉じたら取得（シミュレータ）を止めることを確認する。
# - **技法**: 結合（取得スレッドと画面）
# - **手順**:
#   1. 正しい行 3 つと壊れた行 1 つを返す取得元で取得し、終わるまで待って refresh する
#   2. ウィンドウを閉じる
# - **期待値**:
#   - 手順 1: 状態表示に「受信 4」「破棄 1」「取得元が終了しました」が出る
#   - 手順 2: 取得元に停止が伝わっている
# - **Verifies**: SPEC-TOOL-001
def test_status_shows_counts_and_close_stops_acquisition(app):
    src = ListSource([row(0), row(1), "x", row(2)])
    acq = Acquisition(src, SampleBuffer())
    win = WaveformWindow(DisplayController(acq.buffer), acq)
    acq.start()
    acq.join(2.0)
    win.refresh()
    text = win.status.text()
    assert "受信 4" in text
    assert "破棄 1" in text
    assert "取得元が終了しました" in text
    win.close()
    assert src.stopping


# IT-GUI-02 記録を読み込んで同じ画面で再生する
#
# - **目的**: 保存した CSV を画面から読み込み、受信と同じ表示（トリガを含む）で見直せることを確認する。
# - **技法**: 結合（画面 + 再生の取得元）、異常系（存在しないファイル）
# - **手順**:
#   1. 受信中の取得元を持つ画面で、標準シナリオ 301 件（1.52 s で FAULT）の CSV を一括で読み込む
#   2. 読み込みが終わってから refresh する
#   3. 存在しないファイルを読み込む
# - **期待値**:
#   - 手順 1: 元の取得元は止まり、題名は読み込んだファイルになる。操作パネルは無効（指令を送れない）
#   - 手順 2: バッファは 301 件だけ（前のデータは残らない）。FAULT のトリガで止まり、縦線は 1.52 s
#   - 手順 3: 取得元は替わらず、結果の欄に "読み込めません"
# - **Verifies**: SPEC-TOOL-011 SPEC-TOOL-005
def test_opens_recording_and_replays_it(app, tmp_path):
    path = tmp_path / "rec.csv"
    save_csv(scenario(301), path)
    old_src = RecordingSource(simulation=True)
    buf = SampleBuffer()
    fill(buf, running(50))
    win = WaveformWindow(DisplayController(buf), Acquisition(old_src, buf), replay_speed=0.0)
    win.open_recording(path)
    assert old_src.stopping
    assert "rec.csv" in win.windowTitle()
    assert not win.control_panel.run_button.isEnabled()
    acq = win.acquisition
    assert acq is not None
    acq.join(5.0)
    frame = win.refresh()
    assert len(buf) == 301
    assert frame.mode is Mode.TRIGGERED
    assert win.trigger_lines[0].value() == pytest.approx(1.52)
    win.open_recording(tmp_path / "missing.csv")
    assert win.acquisition is acq
    assert win.record_message.text().startswith("読み込めません")
