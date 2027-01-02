"""取得スレッド（acquisition）と起動オプション（__main__）のコンポーネントテスト（UT-ACQ-01〜05、UT-CLI-01〜02）."""

from __future__ import annotations

import threading
import time
from collections.abc import Iterator

from waveform_viewer.__main__ import build_parser, make_motor, make_source
from waveform_viewer.acquisition import Acquisition, AcquisitionStats
from waveform_viewer.buffer import SampleBuffer
from waveform_viewer.samples import CSV_HEADER, VECTOR_CSV_HEADER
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


# UT-CLI-01 起動オプションで接続先を選ぶ
#
# - **目的**: シミュレータ・UART・UDP を起動オプションで切り替えられることを確認する。
# - **技法**: 同値分割（3 種類の接続先）
# - **手順**:
#   1. "--sim sim_inv --duration 3"、"--sim sim_inv --control vector --manual"、"--serial COM3 --baud 9600"、"--udp"、"--udp 6000" を解析して取得元を作る
# - **期待値**:
#   - それぞれ ProcessSource（sim_inv --realtime --duration 3.0）、同（--control vector --manual が付く）、SerialSource（9600 bps）、
#     UdpSource（ポート 50000）、UdpSource（ポート 6000）
# - **Verifies**: SPEC-TOOL-006
def test_options_select_source():
    p = build_parser()
    sim = make_source(p.parse_args(["--sim", "sim_inv", "--duration", "3"]))
    assert isinstance(sim, ProcessSource)
    assert sim.describe() == "process: sim_inv --realtime --duration 3.0"
    vec = make_source(p.parse_args(["--sim", "sim_inv", "--control", "vector", "--manual"]))
    assert vec.describe().endswith("--duration 0.0 --control vector --manual")
    ser = make_source(p.parse_args(["--serial", "COM3", "--baud", "9600"]))
    assert isinstance(ser, SerialSource)
    assert "9600" in ser.describe()
    udp = make_source(p.parse_args(["--udp"]))
    assert isinstance(udp, UdpSource)
    assert udp.port == 50_000
    assert make_source(p.parse_args(["--udp", "6000"])).port == 6000


# UT-CLI-02 仮想評価ボードでは、UART と仮想モータの 2 つにつなぐ
#
# - **目的**: 実機につないだときに、仮想モータの操作が出ないことも確認する。
# - **技法**: 同値分割（仮想評価ボード・場所の指定あり・ほかの接続先）
# - **手順**:
#   1. "--virtual-board"、"--virtual-board 192.0.2.1"、"--serial COM3"、"--udp" を解析して、2 つの接続を作る
# - **期待値**:
#   - 仮想評価ボードでは、UART が 3456 番、仮想モータが 3457 番。場所を省くと localhost
#   - ほかの接続先では、仮想モータは None
# - **Verifies**: SPEC-TOOL-025 SPEC-TOOL-026
def test_virtual_board_connects_motor():
    p = build_parser()
    for options, host in (([], "localhost"), (["192.0.2.1"], "192.0.2.1")):
        args = p.parse_args(["--virtual-board", *options])
        assert f"socket://{host}:3456 " in make_source(args).describe()
        motor = make_motor(args)
        assert f"socket://{host}:3457 " in motor.source.describe()
        assert motor.source.simulation
    assert make_motor(p.parse_args(["--serial", "COM3"])) is None
    assert make_motor(p.parse_args(["--udp"])) is None


class RefusedSource(ListSource):
    """つながらない取得元."""

    def start(self) -> None:
        """つながらない."""
        raise OSError("refused")


# UT-ACQ-04 仮想モータにつながらなくても、波形は受け取る
#
# - **目的**: 負荷を変える操作の故障で、波形が見られなくならないことを確認する。
# - **技法**: 異常系（つながらない・途中で切れる）、正常系
# - **手順**:
#   1. つながらない仮想モータと一緒に、2 行を返す取得元を始めて、終わるまで待つ
#   2. 返事の途中で切れる仮想モータで、同じことをする
# - **期待値**:
#   - どちらも波形は 2 行届き、理由は仮想モータの側だけに残る
#   - 手順 2: 切れる前に届いた負荷トルクは読める
# - **Verifies**: SPEC-TOOL-026
def test_waveform_continues_without_motor():
    reply = ["# param load_nm 5 0 30 N·m any", "# end params", "# x"]
    for source in (RefusedSource([]), ListSource(reply, fail_after=2)):
        motor = Acquisition(source, SampleBuffer())
        acq = Acquisition(ListSource([row(0), row(1)]), SampleBuffer(), motor)
        acq.start()
        acq.join(5.0)
        motor.join(5.0)
        assert acq.error is None and acq.stats().accepted == 2
        assert isinstance(motor.error, OSError) and not motor.running
        acq.stop()
    assert motor.parameters.get("load_nm").value == 5.0


class AnsweringSource(ListSource):
    """送られた指令を記録する取得元."""

    def __init__(self, lines: list[str]) -> None:
        """返す行を決める."""
        super().__init__(lines)
        self.sent: list[str] = []

    def send(self, line: str) -> None:
        """送られた指令を記録する."""
        self.sent.append(line)


# UT-ACQ-05 制御方式が切り替わったら、前の変数を捨てて、一覧を取り直す
#
# - **目的**: 切り替えた後に、前の制御方式の信号や波形が残らないことを確認する。
# - **技法**: 状態遷移、同値分割（切り替わった・同じ制御方式・断られた）
# - **手順**:
#   1. V/f 制御の一覧と、選んだ変数の値 1 行を返した後、同じ制御方式を指定した返事と、断った返事を返す
#   2. 手順 1 の後に、ベクトル制御に切り替えた返事と、新しい CSV のヘッダを返す
# - **期待値**:
#   - 手順 1: 何も送らず、選択と波形は残る
#   - 手順 2: params と vars を 1 回ずつ送り、変数の一覧・選択・波形は空になる。ヘッダは、捨てた行に数えない
# - **Verifies**: SPEC-TOOL-042
def test_reloads_lists_when_control_mode_changes():
    lines = ["# param control_mode 0 0 1 - stop", "# end params"]
    lines += ["# var target_hz Hz variable", "# end vars", "# ok watch target_hz", "@0.00,50"]
    lines += ["# ok set control_mode 0 0.01", "# error set control_mode 理由"]
    switched = ["# ok set control_mode 1 0.02", VECTOR_CSV_HEADER]
    for extra, sent, left in (([], [], 1), (switched, ["params", "vars"], 0)):
        src = AnsweringSource([*lines, *extra])
        acq = Acquisition(src, SampleBuffer())
        acq.start()
        acq.join(5.0)
        store = acq.variables
        assert acq.error is None and src.sent == sent
        assert len(store.variables) == len(store.selected) == left
        assert len(store.traces(0.0, 1.0).time_s) == left
        assert acq.stats().rejected == 0
