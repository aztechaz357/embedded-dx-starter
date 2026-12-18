"""受け入れテスト（AT-TOOL-01）: 波形表示ツールを使う人の要求が満たされているかを、画面の操作で確かめる.

利用者による受け入れの前に自動で繰り返し確かめるためのもので、利用者の判断の代わりにはならない。
"""

from __future__ import annotations

import os
import time

import pytest

os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")
pg = pytest.importorskip("pyqtgraph")

from waveform_viewer.acquisition import Acquisition  # noqa: E402
from waveform_viewer.buffer import SampleBuffer  # noqa: E402
from waveform_viewer.display import DisplayController, Mode  # noqa: E402
from waveform_viewer.gui import WaveformWindow  # noqa: E402
from waveform_viewer.sources import ProcessSource  # noqa: E402


# AT-TOOL-01 画面だけで、運転・異常の観察・復帰・記録ができる
#
# - **要求**: REQ-TOOL-01、REQ-TOOL-03、REQ-TOOL-04
# - **目的**: 開発者が別の道具を使わずに、異常の瞬間を調べて記録に残せることを確認する。
# - **技法**: ユースケース（画面のボタンと入力欄だけで操作する）
# - **前提**: シミュレータにつないだ画面が開いている
# - **手順**:
#   1. 目標周波数を 50 Hz にして「運転」を押す
#   2. 負荷抵抗を 1 Ω にして「変更」を押し、異常停止で画面が止まるまで待つ
#   3. 止まった画面を CSV と PNG で保存する
#   4. 電流が下がってから、負荷抵抗を 20 Ω に戻し「異常リセット」「運転」を押す
#   5. 保存した CSV を開く
# - **期待値**:
#   - 手順 2: 異常停止の前後が止まって表示され、その中に RUN と FAULT がある
#   - 手順 3: 2 つのファイルができる
#   - 手順 4: 再び RUN になる
#   - 手順 5: 保存したときと同じサンプルが表示される
# - **Verifies**: SPEC-TOOL-001 SPEC-TOOL-005 SPEC-TOOL-009 SPEC-TOOL-010 SPEC-TOOL-011 SPEC-TOOL-012
def test_developer_investigates_a_fault_on_screen(sim_inv, tmp_path):
    app = pg.mkQApp("waveform-viewer-test")
    buf = SampleBuffer()
    acq = Acquisition(
        ProcessSource([str(sim_inv), "--realtime", "--manual", "--duration", "0"]), buf
    )
    win = WaveformWindow(DisplayController(buf), acq)
    panel = win.control_panel

    def watch(what: str, cond) -> None:
        deadline = time.monotonic() + 10.0
        while time.monotonic() < deadline:
            app.processEvents()
            last = buf.snapshot(1)
            if last and cond(last[0]):
                return
            time.sleep(0.01)
        pytest.fail(f"{what} にならない")

    acq.start()
    win.start()
    try:
        watch("停止", lambda s: s.state == "STOP" and panel.run_button.isEnabled())
        panel.freq_spin.setValue(50.0)
        panel.run_button.click()
        watch("運転", lambda s: s.state == "RUN" and s.freq_hz >= 20.0)

        panel.load_spin.setValue(1.0)
        panel.load_button.click()
        watch("異常停止の表示", lambda _: win.controller.mode is Mode.TRIGGERED)
        win.refresh()
        shown = win.last_frame.samples
        assert {"RUN", "FAULT"} <= {s.state for s in shown}

        csv, png = tmp_path / "fault.csv", tmp_path / "fault.png"
        assert win.save_csv(csv) == len(shown)
        assert win.save_png(png)
        assert png.stat().st_size > 0

        watch("電流の減衰", lambda s: abs(s.current_a) < 1.0)
        panel.load_spin.setValue(20.0)
        panel.load_button.click()
        panel.reset_button.click()
        watch("解除", lambda s: s.state == "STOP")
        panel.run_button.click()
        watch("再運転", lambda s: s.state == "RUN")

        win.open_recording(csv, speed=0.0)
        watch("再生の終わり", lambda _: not win.acquisition.running)
        win.show_all()
        assert list(win.last_frame.samples) == list(shown)
    finally:
        win.close()
        acq.stop()
