"""接続先への指令（commands と各取得元の send）のテスト（UT-TCMD-01〜03、UT-SND-01〜04、ST-TOOL-02）."""

from __future__ import annotations

import math
import socket
import sys
import threading
import time

import pytest
from test_sources import FakeSerial, collect

from waveform_viewer import commands
from waveform_viewer.acquisition import Acquisition
from waveform_viewer.buffer import SampleBuffer
from waveform_viewer.sources import ProcessSource, SerialSource, UdpSource

#: 標準入力の行を "got:<行>" として標準出力に返す擬似シミュレータ
ECHO_SIM = [
    sys.executable,
    "-c",
    "import sys\nfor l in sys.stdin:\n    print('got:' + l.strip(), flush=True)\n",
]


# UT-TCMD-01 5 種類の指令を sim_inv の形式で作る
#
# - **目的**: 操作パネルが C 版・Rust 版の sim_inv と同じ形式（SPEC-SIM-007）で指令を送ることを確認する。
# - **技法**: 同値分割（指令の種類ごとに 1 つ）
# - **手順**:
#   1. run(50)、run(12.5)、stop()、reset()、load(5)、quit_() を呼ぶ
# - **期待値**:
#   - "run 50"、"run 12.5"、"stop"、"reset"、"load 5"、"quit"（余分な 0 を付けない）
# - **Verifies**: SPEC-TOOL-009 SPEC-TOOL-010
def test_builds_commands_in_sim_format():
    assert commands.run(50) == "run 50"
    assert commands.run(12.5) == "run 12.5"
    assert commands.stop() == "stop"
    assert commands.reset() == "reset"
    assert commands.load(5) == "load 5"
    assert commands.quit_() == "quit"


# UT-TCMD-02 範囲の外の値は送る前に止める
#
# - **目的**: sim_inv が拒否する値を、画面の側で先に止めて理由を示せることを確認する。
# - **技法**: 境界値（周波数 0 / 400 / 400.1 Hz、抵抗 0.09 / 0.1 / 1000 / 1000.5 Ω）、無限大・NaN
# - **手順**:
#   1. 範囲の端と外の値で run / load を呼ぶ
# - **期待値**:
#   - run(400)、load(0.1)、load(1000) は作れる
#   - run(0)、run(400.1)、run(inf)、load(0.09)、load(1000.5)、load(nan) は CommandError
# - **Verifies**: SPEC-TOOL-009 SPEC-TOOL-010
def test_rejects_out_of_range_values():
    assert commands.run(400) == "run 400"
    assert commands.load(0.1) == "load 0.1"
    assert commands.load(1000) == "load 1000"
    for bad in (0, 400.1, math.inf):
        with pytest.raises(commands.CommandError):
            commands.run(bad)
    for bad in (0.09, 1000.5, math.nan):
        with pytest.raises(commands.CommandError):
            commands.load(bad)


# UT-TCMD-03 シミュレーションの条件を変えられるのはシミュレータだけ
#
# - **目的**: 実機（UART・UDP）につないでいるとき、負荷抵抗の操作を無効にできることを確認する。
# - **技法**: 同値分割（3 種類の取得元）
# - **手順**:
#   1. ProcessSource・SerialSource・UdpSource の simulation を調べる
# - **期待値**:
#   - ProcessSource だけ True
# - **Verifies**: SPEC-TOOL-010
def test_only_process_source_is_simulation():
    assert ProcessSource(["sim_inv"]).simulation
    assert not SerialSource("COM1").simulation
    assert not UdpSource().simulation


# UT-SND-01 シミュレータには標準入力で指令を送る
#
# - **目的**: 操作パネルの指令が、起動したシミュレータの標準入力に 1 行ずつ届くことを確認する。
# - **技法**: 結合（擬似シミュレータ）
# - **手順**:
#   1. 標準入力の行を "got:<行>" として返す擬似シミュレータを起動する
#   2. "run 30"、"stop" を送り、2 行受け取る
#   3. 止めてから "reset" を送る
# - **期待値**:
#   - 手順 2: "got:run 30"、"got:stop"
#   - 手順 3: 送れない（ConnectionError）
# - **Verifies**: SPEC-TOOL-009
def test_process_source_sends_to_stdin():
    src = ProcessSource(ECHO_SIM)
    assert not src.can_send
    src.start()
    try:
        src.send("run 30")
        src.send("stop")
        assert collect(src, 2) == ["got:run 30", "got:stop"]
    finally:
        src.stop()
    with pytest.raises(ConnectionError):
        src.send("reset")


# UT-SND-02 UART には同じポートで指令を送る
#
# - **目的**: 実機につないでいるとき、指令が UART に改行付きで書かれることを確認する。
# - **技法**: 結合（偽のシリアルポート）
# - **手順**:
#   1. 偽のポートで開き、"run 50" を送る
#   2. 開く前の取得元で "stop" を送る
# - **期待値**:
#   - 手順 1: ポートに b"run 50\n" が書かれる
#   - 手順 2: 送れない（ConnectionError）
# - **Verifies**: SPEC-TOOL-009
def test_serial_source_writes_commands():
    ports: list[FakeSerial] = []

    def factory(port: str, baud: int, timeout: float) -> FakeSerial:
        ports.append(FakeSerial(port, baud, timeout, []))
        return ports[-1]

    with pytest.raises(ConnectionError):
        SerialSource("COM9", serial_factory=factory).send("stop")
    src = SerialSource("COM9", serial_factory=factory)
    src.start()
    src.send("run 50")
    src.stop()
    assert ports[0].written == [b"run 50\n"]


# UT-SND-03 UDP は最後にデータを送ってきた相手に指令を返す
#
# - **目的**: UDP でつないだ実機に、受信と同じ経路で指令を返せることを確認する。
# - **技法**: 結合（自分の PC 内の UDP）
# - **手順**:
#   1. 空いているポートで待ち受け、まだ何も受け取らずに送れるか調べる
#   2. 相手のソケットから 1 行送り、受け取る
#   3. "reset" を送り、相手のソケットで受け取る
# - **期待値**:
#   - 手順 1: 送れない（送り先が分からない）
#   - 手順 3: 相手に b"reset\n" が届く
# - **Verifies**: SPEC-TOOL-009
def test_udp_source_replies_to_peer():
    src = UdpSource(port=0, host="127.0.0.1")
    src.start()
    peer = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    peer.settimeout(2.0)
    try:
        assert not src.can_send
        got: list[str] = []
        reader = threading.Thread(target=lambda: got.extend(src.lines()), daemon=True)
        reader.start()
        peer.sendto(b"0.00,STOP,0.00,0.00,0.000\n", ("127.0.0.1", src.port))
        deadline = time.monotonic() + 5.0
        while not got and time.monotonic() < deadline:
            time.sleep(0.01)
        assert got == ["0.00,STOP,0.00,0.00,0.000"]
        src.send("reset")
        assert peer.recvfrom(64)[0] == b"reset\n"
    finally:
        peer.close()
        src.stop()


# UT-SND-04 取得スレッドから指令を送れる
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


# ST-TOOL-02 ビルド済みの sim_inv を操作パネルの指令で動かす
#
# - **目的**: ツールから送った運転・負荷抵抗・異常リセット・終了の指令で、実物のシミュレータが動くことを確認する。
# - **技法**: システムテスト（実物の sim_inv、標準シナリオなし）
# - **前提**: sim_inv がビルド済み（なければ飛ばす）
# - **手順**:
#   1. sim_inv --realtime --manual --duration 0 で取得を始める
#   2. run 50 を送り、RUN になるまで待つ
#   3. load 1 を送り、FAULT になるまで待つ
#   4. 電流が 1 A 未満に下がるまで待ち（下がる前のリセットは再び過電流で FAULT になる）、reset を送って STOP になるまで待つ
#   5. quit を送り、取得が終わるまで待つ
# - **期待値**:
#   - 手順 2〜4: それぞれ 3 s 以内にその状態の行が届く
#   - 手順 5: 3 s 以内に取得元が終わり、異常はない
# - **Verifies**: SPEC-TOOL-009 SPEC-TOOL-010
def test_controls_built_sim_inv(sim_inv):
    acq = Acquisition(
        ProcessSource([str(sim_inv), "--realtime", "--manual", "--duration", "0"]), SampleBuffer()
    )

    def wait_until(what: str, cond) -> None:
        deadline = time.monotonic() + 3.0
        while time.monotonic() < deadline:
            last = acq.buffer.snapshot(1)
            if last and cond(last[0]):
                return
            time.sleep(0.02)
        pytest.fail(f"{what} にならない")

    def wait_state(state: str) -> None:
        wait_until(state, lambda s: s.state == state)

    acq.start()
    try:
        wait_state("STOP")
        acq.send(commands.run(50))
        wait_state("RUN")
        acq.send(commands.load(1))
        wait_state("FAULT")
        wait_until("電流 1 A 未満", lambda s: abs(s.current_a) < 1.0)
        acq.send(commands.reset())
        wait_state("STOP")
        acq.send(commands.quit_())
        acq.join(3.0)
        assert not acq.running
        assert acq.error is None
    finally:
        acq.stop()
