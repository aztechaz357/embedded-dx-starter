"""取得元（sources）の単体テスト（UT-SRC-01〜08）とシミュレータとの結合テスト（ST-TOOL-01）."""

from __future__ import annotations

import socket
import threading
import time

import pytest
from conftest import fake_sim

from waveform_viewer.sources import (
    DEFAULT_BAUD,
    DEFAULT_UDP_PORT,
    ProcessSource,
    SerialSource,
    Source,
    UdpSource,
)


class FakeSerial:
    """pyserial の Serial の代わり（read で決めた断片を順に返す）."""

    def __init__(self, port: str, baud: int, timeout: float, chunks: list[bytes]) -> None:
        """開いた条件と、返す断片を記録する."""
        self.opened = (port, baud, timeout)
        self._chunks = list(chunks)
        self.closed = False
        self.written: list[bytes] = []

    @property
    def in_waiting(self) -> int:
        """受信済みのバイト数（次の断片の長さ）."""
        return len(self._chunks[0]) if self._chunks else 0

    def read(self, size: int) -> bytes:
        """次の断片を返す. 無くなったら少し待って空を返す（タイムアウトの代わり）."""
        if self._chunks:
            return self._chunks.pop(0)
        time.sleep(0.01)
        return b""

    def write(self, data: bytes) -> int:
        """書いたバイト列を記録する."""
        self.written.append(data)
        return len(data)

    def close(self) -> None:
        """閉じたことを記録する."""
        self.closed = True


def collect(source: Source, n: int, timeout_s: float = 5.0) -> list[str]:
    """別スレッドで lines() を回し、n 行集まったら止めて返す."""
    got: list[str] = []

    def run() -> None:
        for line in source.lines():
            got.append(line)
            if len(got) >= n:
                break

    t = threading.Thread(target=run, daemon=True)
    t.start()
    t.join(timeout_s)
    source.stop()
    t.join(1.0)
    return got


# UT-SRC-01 3 種類の取得元は同じインタフェースを持つ
#
# - **目的**: 接続先をデータ取得部の差し替えだけで切り替えられることを確認する。
# - **技法**: インタフェースの確認
# - **手順**:
#   1. ProcessSource・SerialSource・UdpSource を作る
# - **期待値**:
#   - すべて Source の派生で、start・lines・stop・describe を持つ
#   - UART の既定は 115200 bps、UDP の既定ポートは 50000
# - **Verifies**: SPEC-TOOL-006
def test_all_sources_share_interface():
    sources = [ProcessSource(["sim_inv"]), SerialSource("COM3"), UdpSource()]
    for s in sources:
        assert isinstance(s, Source)
        assert all(callable(getattr(s, m)) for m in ("start", "lines", "stop", "describe"))
    assert DEFAULT_BAUD == 115_200
    assert DEFAULT_UDP_PORT == 50_000
    assert "115200" in SerialSource("COM3").describe()


# UT-SRC-02 プロセスの標準出力を 1 行ずつ、届いた順に読む
#
# - **目的**: シミュレータを起動して標準出力を読めることを、擬似シミュレータで確認する。
# - **技法**: 正常系（別プロセス）
# - **手順**:
#   1. 3 行を出力して終わる擬似シミュレータを ProcessSource で起動し、lines() を最後まで回す
# - **期待値**:
#   - 3 行を出力順に得る（改行なし）
#   - プロセスの終了コード = 0
# - **Verifies**: SPEC-TOOL-006
def test_process_source_reads_stdout_lines():
    src = ProcessSource(fake_sim(["a", "b", "c"]))
    src.start()
    assert list(src.lines()) == ["a", "b", "c"]
    src.stop()
    assert src.returncode == 0


# UT-SRC-03 止めると、終わらないプロセスも終了させる
#
# - **目的**: 表示ツールを閉じたとき、実行時間 0（終わりなし）のシミュレータが残らないことを確認する。
# - **技法**: 異常系（終了しないプロセス）
# - **手順**:
#   1. 1 行出力した後も終わらない擬似シミュレータを起動する
#   2. 1 行受け取ったら stop する
# - **期待値**:
#   - 1 行受け取れる
#   - stop の後、プロセスは終了している（終了コードがある）
# - **Verifies**: SPEC-TOOL-006
def test_process_source_stop_terminates_process():
    src = ProcessSource(fake_sim(["first"], forever=True))
    src.start()
    assert collect(src, 1) == ["first"]
    assert src.returncode is not None


# UT-SRC-04 start の前に lines を呼ぶとエラーになる
#
# - **目的**: 使い方の誤りを早く検出できることを確認する。
# - **技法**: 異常系
# - **手順**:
#   1. 3 種類の取得元で、start せずに lines() を回す
# - **期待値**:
#   - すべて RuntimeError
# - **Verifies**: SPEC-TOOL-006
def test_lines_before_start_raises():
    for s in (ProcessSource(["x"]), SerialSource("COM3"), UdpSource()):
        with pytest.raises(RuntimeError):
            next(iter(s.lines()))


# UT-SRC-05 UART の断片を行に組み立てて返す
#
# - **目的**: 実機から行の途中で区切られて届いても、行として受け取れることを確認する。
# - **技法**: テストダブル（pyserial の代わりに FakeSerial を注入）
# - **手順**:
#   1. 断片 b"0.00,STOP,0.00,0" と b".00,0.000\r\n0.01,RUN,0.50,2.00,0.000\n" を返す FakeSerial で開く
#   2. 2 行受け取ったら stop する
# - **期待値**:
#   - FakeSerial は ("COM7", 115200, 0.1) で開かれる
#   - 2 行を得る
#   - stop でポートが閉じられる
# - **Verifies**: SPEC-TOOL-006 SPEC-TOOL-007
def test_serial_source_assembles_lines():
    chunks = [b"0.00,STOP,0.00,0", b".00,0.000\r\n0.01,RUN,0.50,2.00,0.000\n"]
    made: list[FakeSerial] = []

    def factory(port: str, baud: int, timeout: float) -> FakeSerial:
        made.append(FakeSerial(port, baud, timeout, chunks))
        return made[-1]

    src = SerialSource("COM7", serial_factory=factory)
    src.start()
    assert collect(src, 2) == ["0.00,STOP,0.00,0.00,0.000", "0.01,RUN,0.50,2.00,0.000"]
    assert made[0].opened == ("COM7", 115_200, 0.1)
    assert made[0].closed


# UT-SRC-08 仮想評価ボードの UART に TCP でつなぐ
#
# - **目的**: 実機の UART と同じ取得元で、仮想評価ボードの UART（TCP）を読み、指令も送れることを確認する。
# - **技法**: 正常系（ローカルホストの実ソケット）
# - **手順**:
#   1. ローカルホストの TCP サーバに socket:// でつなぐ
#   2. サーバから b"0.00,STOP,0.00,0.00,0.000\n" を送り、ツールから "run 50" を送る
# - **期待値**:
#   - 1 行を得る
#   - サーバに b"run 50\n" が届く
# - **Verifies**: SPEC-TOOL-006 SPEC-TOOL-009
def test_serial_source_opens_tcp_socket():
    with socket.create_server(("127.0.0.1", 0)) as server:
        server.settimeout(5.0)
        src = SerialSource(f"socket://127.0.0.1:{server.getsockname()[1]}")
        src.start()
        board, _ = server.accept()
        with board:
            board.settimeout(5.0)
            src.send("run 50")
            assert board.recv(64) == b"run 50\n"
            board.sendall(b"0.00,STOP,0.00,0.00,0.000\n")
            assert collect(src, 1) == ["0.00,STOP,0.00,0.00,0.000"]


# UT-SRC-06 UDP のデータグラムを行として受け取る
#
# - **目的**: 1 つのデータグラムに複数行が入っていても、改行で終わっていなくても受け取れることを確認する。
# - **技法**: 正常系（ローカルホストの実ソケット）
# - **手順**:
#   1. 空いているポートで UdpSource を開く
#   2. b"0.00,STOP,0.00,0.00,0.000\n0.01,STOP,0.00,0.00,0.000\n" と
#      b"0.02,STOP,0.00,0.00,0.000"（改行なし）を送る
# - **期待値**:
#   - 3 行を送った順に得る
# - **Verifies**: SPEC-TOOL-006 SPEC-TOOL-007
def test_udp_source_receives_datagrams():
    src = UdpSource(port=0, host="127.0.0.1")
    src.start()
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as tx:
        tx.sendto(
            b"0.00,STOP,0.00,0.00,0.000\n0.01,STOP,0.00,0.00,0.000\n", ("127.0.0.1", src.port)
        )
        tx.sendto(b"0.02,STOP,0.00,0.00,0.000", ("127.0.0.1", src.port))
    assert collect(src, 3) == [f"0.0{i},STOP,0.00,0.00,0.000" for i in range(3)]
    assert "udp: 127.0.0.1:" in src.describe()


# UT-SRC-07 UDP は受信がなくても止められる
#
# - **目的**: 何も届かない間も、受信待ちの区切りごとに停止の指示を確かめることを確認する。
# - **技法**: 異常系（無受信）
# - **手順**:
#   1. 空いているポートで開き、何も送らずに 0.3 s 後に stop する
# - **期待値**:
#   - lines() のループが 1 s 以内に終わる
# - **Verifies**: SPEC-TOOL-006
def test_udp_source_stops_without_traffic():
    src = UdpSource(port=0, host="127.0.0.1")
    src.start()
    t = threading.Thread(target=lambda: list(src.lines()), daemon=True)
    t.start()
    time.sleep(0.3)
    src.stop()
    t.join(1.0)
    assert not t.is_alive()


# ST-TOOL-01 ビルド済みの sim_inv を実時間モードで起動して読む
#
# - **目的**: 実際のシミュレータ（C 版または Rust 版）と、標準出力でつながることを確認する。
# - **技法**: 結合テスト（sim_inv がビルドされていなければ飛ばす）
# - **手順**:
#   1. sim_inv --realtime --duration 0.2 を ProcessSource で起動し、lines() を最後まで回す
# - **期待値**:
#   - ヘッダ 1 行 ＋ 21 行（0.00〜0.20 s）
#   - 最後の行は "0.20," で始まる
#   - 読み終えるまでに 0.15 s 以上かかる（実時間で届いている）
# - **Verifies**: SPEC-TOOL-006
def test_reads_built_sim_inv_in_realtime(sim_inv):
    src = ProcessSource([str(sim_inv), "--realtime", "--duration", "0.2"])
    t0 = time.monotonic()
    src.start()
    lines = list(src.lines())
    elapsed = time.monotonic() - t0
    src.stop()
    assert len(lines) == 22
    assert lines[-1].startswith("0.20,")
    assert elapsed >= 0.15
