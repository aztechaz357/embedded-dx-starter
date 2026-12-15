"""取得スレッド（acquisition）とコマンドライン（__main__）のテスト（UT-ACQ-01〜04、UT-CLI-01〜02）."""

from __future__ import annotations

import io
import sys
import threading
import time
from collections.abc import Iterator

import pytest
from conftest import fake_sim

from waveform_viewer.__main__ import build_parser, main, make_source
from waveform_viewer.acquisition import Acquisition, AcquisitionStats
from waveform_viewer.buffer import SampleBuffer
from waveform_viewer.samples import CSV_HEADER
from waveform_viewer.sources import ProcessSource, SerialSource, Source, UdpSource


class ListSource(Source):
    """決めた行を返す取得元（テスト用）. fail_after を指定すると、その行数の後に例外を出す."""

    def __init__(self, lines: list[str], fail_after: int | None = None) -> None:
        """返す行と、例外を出す位置を決める."""
        super().__init__()
        self._lines = lines
        self._fail_after = fail_after
        self.started = False

    def start(self) -> None:
        """開始を記録する."""
        self.started = True

    def lines(self) -> Iterator[str]:
        """決めた行を順に返す."""
        for i, line in enumerate(self._lines):
            if self._fail_after is not None and i == self._fail_after:
                raise OSError("device disconnected")
            yield line

    def _close(self) -> None:
        """閉じる資源はない."""


def row(i: int) -> str:
    """時刻 i × 10 ms の CSV 行（テスト用）."""
    return f"{i * 0.01:.2f},RUN,50.00,200.00,10.000"


# UT-ACQ-01 行を変換してバッファに入れ、件数を数える
#
# - **目的**: ヘッダ行を読み飛ばし、壊れた行は捨てて数えながら取得を続けることを確認する。
# - **技法**: 同値分割（ヘッダ・正しい行・壊れた行の混在）
# - **手順**:
#   1. ヘッダ、正しい行 2 つ、壊れた行 1 つ、正しい行 1 つを返す取得元で取得し、終わるまで待つ
# - **期待値**:
#   - バッファに 3 件
#   - 件数: received = 4、accepted = 3、rejected = 1、dropped = 0
#   - error = None
# - **Verifies**: SPEC-TOOL-007 SPEC-TOOL-008
def test_converts_lines_and_counts_rejects():
    src = ListSource([CSV_HEADER, row(0), row(1), "1.0,RU", row(2)])
    acq = Acquisition(src, SampleBuffer())
    acq.start()
    acq.join(2.0)
    assert src.started
    assert len(acq.buffer) == 3
    assert acq.stats() == AcquisitionStats(received=4, accepted=3, rejected=1, dropped=0)
    assert acq.error is None


# UT-ACQ-02 描画が遅れても受信したサンプルを捨てない
#
# - **目的**: 取得が描画と別のスレッドで動き、描画（読み出し）が遅くても取りこぼさないことを確認する。
# - **技法**: 並行性テスト（遅い読み出し）
# - **手順**:
#   1. 10,000 行を一気に返す取得元で取得を始める
#   2. 別スレッドで 50 ms ごとに写しを取る（遅い描画の代わり）
# - **期待値**:
#   - 取得が終わったとき、バッファに 10,000 件が順に入っている
#   - dropped = 0
# - **Verifies**: SPEC-TOOL-008
def test_slow_reader_does_not_lose_samples():
    n = 10_000
    acq = Acquisition(ListSource([row(i) for i in range(n)]), SampleBuffer())
    stop = threading.Event()

    def slow_reader() -> None:
        while not stop.is_set():
            acq.buffer.snapshot(500)
            time.sleep(0.05)

    reader = threading.Thread(target=slow_reader)
    reader.start()
    acq.start()
    acq.join(10.0)
    stop.set()
    reader.join()
    samples = acq.buffer.snapshot()
    assert len(samples) == n
    assert [s.time_s for s in samples] == [round(i * 0.01, 2) for i in range(n)]
    assert acq.stats().dropped == 0


# UT-ACQ-03 取得元の異常は error に残して止まる
#
# - **目的**: UART の切断などで取得元が例外を出しても、ツールが落ちずに理由を画面に出せることを確認する。
# - **技法**: 異常系（取得元の例外）
# - **手順**:
#   1. 2 行返した後に OSError を出す取得元で取得し、終わるまで待つ
# - **期待値**:
#   - バッファに 2 件
#   - error は OSError（"device disconnected"）
#   - 取得スレッドは止まっている
# - **Verifies**: SPEC-TOOL-007
def test_source_error_is_kept():
    acq = Acquisition(ListSource([row(0), row(1), row(2)], fail_after=2), SampleBuffer())
    acq.start()
    acq.join(2.0)
    assert len(acq.buffer) == 2
    assert isinstance(acq.error, OSError)
    assert not acq.running


# UT-ACQ-04 実時間で届く行を、届いたそばからバッファに入れる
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


# UT-CLI-01 起動オプションで接続先を選ぶ
#
# - **目的**: シミュレータ・UART・UDP を起動オプションで切り替えられることを確認する。
# - **技法**: 同値分割（3 種類の接続先）
# - **手順**:
#   1. "--sim sim_inv --duration 3"、"--serial COM3 --baud 9600"、"--udp"、"--udp 6000" を解析して取得元を作る
# - **期待値**:
#   - それぞれ ProcessSource（sim_inv --realtime --duration 3.0）、SerialSource（9600 bps）、
#     UdpSource（ポート 50000）、UdpSource（ポート 6000）
# - **Verifies**: SPEC-TOOL-006
def test_options_select_source():
    p = build_parser()
    sim = make_source(p.parse_args(["--sim", "sim_inv", "--duration", "3"]))
    assert isinstance(sim, ProcessSource)
    assert sim.describe() == "process: sim_inv --realtime --duration 3.0"
    ser = make_source(p.parse_args(["--serial", "COM3", "--baud", "9600"]))
    assert isinstance(ser, SerialSource)
    assert "9600" in ser.describe()
    udp = make_source(p.parse_args(["--udp"]))
    assert isinstance(udp, UdpSource)
    assert udp.port == 50_000
    assert make_source(p.parse_args(["--udp", "6000"])).port == 6000


# UT-CLI-02 シミュレータを最後まで受信して件数を表示する
#
# - **目的**: コマンドラインから取得を実行し、件数と最新のサンプルを表示して正常終了することを確認する。
# - **技法**: 結合（擬似シミュレータ）
# - **手順**:
#   1. 取得元を擬似シミュレータ（ヘッダ ＋ 3 行）に差し替えて main を実行する
# - **期待値**:
#   - 終了コード = 0
#   - 標準エラーに "accepted=3" と最新のサンプル "0.02,RUN,50.00,200.00,10.000" が出る
# - **Verifies**: SPEC-TOOL-006
def test_main_prints_stats(monkeypatch, capsys):
    monkeypatch.setattr(
        "waveform_viewer.__main__.make_source",
        lambda args: ProcessSource(fake_sim([CSV_HEADER, row(0), row(1), row(2)])),
    )
    assert main(["--sim", "sim_inv", "--headless"]) == 0
    err = capsys.readouterr().err
    assert "accepted=3" in err
    assert "latest=0.02,RUN,50.00,200.00,10.000" in err


# UT-CLI-03 日本語を表せない文字コードの出力でも起動できる
#
# - **目的**: 英語版 Windows（cp1252）のコンソールや、その文字コードへのリダイレクトでも、日本語のヘルプや件数の表示で落ちないことを確認する（CI の Windows で見つかった不具合）。
# - **技法**: 異常系（日本語を表せない文字コード）
# - **手順**:
#   1. 標準出力・標準エラーを cp1252（表せない文字は例外）に差し替えて、--help で起動する
# - **期待値**:
#   - 終了コード 0 で終わる（UnicodeEncodeError にならない）
#   - 英字の部分（"usage: waveform-viewer"）はそのまま出て、日本語は "?" に置き換わる
# - **Verifies**: SPEC-TOOL-013
def test_help_survives_non_japanese_console(monkeypatch):
    out = io.TextIOWrapper(io.BytesIO(), encoding="cp1252", errors="strict")
    err = io.TextIOWrapper(io.BytesIO(), encoding="cp1252", errors="strict")
    monkeypatch.setattr(sys, "stdout", out)
    monkeypatch.setattr(sys, "stderr", err)
    with pytest.raises(SystemExit) as e:
        main(["--help"])
    assert e.value.code == 0
    out.flush()
    text = out.buffer.getvalue().decode("cp1252")
    assert "usage: waveform-viewer" in text
    assert "?" in text
