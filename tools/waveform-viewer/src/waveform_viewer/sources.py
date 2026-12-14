"""データの取得元（SPEC-TOOL-006）.

取得元は共通のインタフェース :class:`Source`（開始・停止・行の受け取り）を持ち、次の 3 種類を用意する。

- :class:`ProcessSource`: シミュレータ（C 版・Rust 版の ``sim_inv --realtime``）を起動し、標準出力を読む
- :class:`SerialSource`: 実機と UART でつなぐ（既定 115200 bps）
- :class:`UdpSource`: UDP のデータグラムを受ける（既定ポート 50000）

どれも 1 行 = 1 サンプルの CSV（SPEC-SIM-003）を受け取る前提で、行への変換は :mod:`waveform_viewer.samples` が行う。
"""

from __future__ import annotations

import socket
import subprocess
import threading
from abc import ABC, abstractmethod
from collections.abc import Iterator, Sequence
from typing import Any

from waveform_viewer.samples import LineSplitter

#: 実機と UART でつなぐときの既定の通信速度 [bps]（tool_uart_baud）
DEFAULT_BAUD = 115_200
#: UDP で受信するときの既定のポート番号（tool_udp_port）
DEFAULT_UDP_PORT = 50_000
#: 受信を待つ時間の上限 [s]. 停止の指示をこの間隔で確かめる
POLL_TIMEOUT_S = 0.1


# @trace SPEC-TOOL-006
class Source(ABC):
    """データの取得元の共通インタフェース.

    使い方は ``start()`` → ``lines()`` を最後まで回す → ``stop()``。
    ``lines()`` は取得元が終わる（プロセスの終了など）か ``stop()`` が呼ばれるまで、受信した行を返し続ける。
    ``stop()`` は別のスレッドから呼んでよい。
    """

    def __init__(self) -> None:
        """停止の合図を用意する."""
        self._stopping = threading.Event()

    @property
    def stopping(self) -> bool:
        """``stop()`` が呼ばれたか."""
        return self._stopping.is_set()

    @abstractmethod
    def start(self) -> None:
        """取得を始める（プロセスの起動・ポートを開くなど）."""

    @abstractmethod
    def lines(self) -> Iterator[str]:
        """受信した行を順に返す（改行なし）."""

    def stop(self) -> None:
        """取得を止める. ``lines()`` は次の受信待ちの区切りで終わる."""
        self._stopping.set()
        self._close()

    @abstractmethod
    def _close(self) -> None:
        """取得元の資源（プロセス・ポート・ソケット）を閉じる."""

    def describe(self) -> str:
        """画面やログに出す接続先の説明."""
        return type(self).__name__


# @trace SPEC-TOOL-006
class ProcessSource(Source):
    """シミュレータのプロセスを起動し、標準出力を 1 行ずつ読む."""

    def __init__(self, command: Sequence[str]) -> None:
        """起動するコマンドを決める（まだ起動しない）.

        Args:
            command: 実行ファイルと引数。例: ``["build/bin/sim_inv", "--realtime", "--duration", "0"]``

        """
        super().__init__()
        self._command = list(command)
        self._proc: subprocess.Popen[str] | None = None

    @property
    def returncode(self) -> int | None:
        """プロセスの終了コード（実行中・未起動は ``None``）."""
        return None if self._proc is None else self._proc.poll()

    def start(self) -> None:
        """プロセスを起動する. 標準入力は指令（SPEC-SIM-007）を送れるように開いておく."""
        self._proc = subprocess.Popen(
            self._command,
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=subprocess.DEVNULL,
            text=True,
            encoding="utf-8",
            errors="replace",
            bufsize=1,
        )

    def lines(self) -> Iterator[str]:
        """プロセスの標準出力を 1 行ずつ返す. プロセスが終わるか止められたら終わる.

        Raises:
            RuntimeError: ``start()`` の前に呼んだとき

        """
        if self._proc is None or self._proc.stdout is None:
            raise RuntimeError("start() has not been called")
        for line in self._proc.stdout:
            if self.stopping:
                break
            yield line.rstrip("\r\n")

    def _close(self) -> None:
        """プロセスを終了させ、終わるのを待つ."""
        if self._proc is None or self._proc.poll() is not None:
            return
        self._proc.terminate()
        try:
            self._proc.wait(timeout=2.0)
        except subprocess.TimeoutExpired:
            self._proc.kill()
            self._proc.wait()

    def describe(self) -> str:
        """起動したコマンド."""
        return "process: " + " ".join(self._command)


# @trace SPEC-TOOL-006
class SerialSource(Source):
    """実機と UART でつなぎ、受信したバイト列を行に組み立てる（pyserial を使う）."""

    def __init__(self, port: str, baud: int = DEFAULT_BAUD, serial_factory: Any = None) -> None:
        """接続先を決める（まだポートを開かない）.

        Args:
            port: ポート名（Windows は ``COM3``、Linux は ``/dev/ttyACM0`` など）
            baud: 通信速度 [bps]
            serial_factory: ポートを開く関数（テスト用。既定は ``serial.Serial``）

        """
        super().__init__()
        self._port = port
        self._baud = baud
        self._factory = serial_factory
        self._serial: Any = None
        self.splitter = LineSplitter()  #: 行の組み立て（捨てた断片の数を持つ）

    def start(self) -> None:
        """ポートを開く（受信待ちは POLL_TIMEOUT_S ごとに区切る）."""
        factory = self._factory
        if factory is None:
            import serial  # pyserial. 実機につなぐときだけ読み込む

            factory = serial.Serial
        self._serial = factory(self._port, self._baud, timeout=POLL_TIMEOUT_S)

    def lines(self) -> Iterator[str]:
        """受信した行を返す. 止められるまで続ける.

        Raises:
            RuntimeError: ``start()`` の前に呼んだとき

        """
        if self._serial is None:
            raise RuntimeError("start() has not been called")
        while not self.stopping:
            chunk = self._serial.read(self._serial.in_waiting or 1)
            if chunk:
                yield from self.splitter.feed(chunk)

    def _close(self) -> None:
        """ポートを閉じる."""
        if self._serial is not None:
            self._serial.close()

    def describe(self) -> str:
        """ポートと通信速度."""
        return f"uart: {self._port} @ {self._baud} bps"


# @trace SPEC-TOOL-006
class UdpSource(Source):
    """UDP のデータグラムを受け、行に組み立てる（1 つのデータグラムに複数行が入ってもよい）."""

    def __init__(self, port: int = DEFAULT_UDP_PORT, host: str = "0.0.0.0") -> None:
        """待ち受けるアドレスを決める（まだソケットを開かない）.

        Args:
            port: ポート番号。0 なら空いているポートを OS が選ぶ（テスト用）
            host: 待ち受けるアドレス

        """
        super().__init__()
        self._addr = (host, port)
        self._bound_port = port
        self._sock: socket.socket | None = None
        self.splitter = LineSplitter()  #: 行の組み立て（捨てた断片の数を持つ）

    @property
    def port(self) -> int:
        """待ち受けるポート番号（0 を指定したときは、``start()`` の後に OS が選んだ番号）."""
        return self._bound_port

    def start(self) -> None:
        """ソケットを開いて待ち受ける."""
        sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        sock.bind(self._addr)
        sock.settimeout(POLL_TIMEOUT_S)
        self._bound_port = sock.getsockname()[1]
        self._sock = sock

    def lines(self) -> Iterator[str]:
        """受信した行を返す. 止められるまで続ける.

        Raises:
            RuntimeError: ``start()`` の前に呼んだとき

        """
        if self._sock is None:
            raise RuntimeError("start() has not been called")
        while not self.stopping:
            try:
                data = self._sock.recv(65_535)
            except TimeoutError:
                continue
            except OSError:
                if self.stopping:
                    break  # stop() でソケットを閉じた
                raise
            if not data.endswith(b"\n"):
                data += b"\n"  # データグラムの終わりは行の終わりとみなす
            yield from self.splitter.feed(data)

    def _close(self) -> None:
        """ソケットを閉じる."""
        if self._sock is not None:
            self._sock.close()

    def describe(self) -> str:
        """待ち受けているアドレス."""
        return f"udp: {self._addr[0]}:{self.port}"
