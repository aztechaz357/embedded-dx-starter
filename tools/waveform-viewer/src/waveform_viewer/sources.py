"""データの取得元（SPEC-TOOL-006）.

取得元は共通のインタフェース :class:`Source`（開始・停止・行の受け取り）を持ち、次の 3 種類を用意する。

- :class:`ProcessSource`: シミュレータ（C 版・Rust 版の ``sim_inv --realtime``）を起動し、標準出力を読む
- :class:`SerialSource`: 実機と UART でつなぐ（既定 115200 bps）
- :class:`UdpSource`: UDP のデータグラムを受ける（既定ポート 50000）

どれも 1 行 = 1 サンプルの CSV（SPEC-SIM-003）を受け取る前提で、行への変換は :mod:`waveform_viewer.samples` が行う。

指令（SPEC-SIM-007、:mod:`waveform_viewer.commands`）は :meth:`Source.send` で接続先に送る
（シミュレータは標準入力、UART はそのポート、UDP は最後にデータを送ってきた相手）。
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
#: 仮想評価ボード（tools/virtual-board の just run）の、UART と仮想モータの窓口のポート番号
BOARD_UART_PORT = 3456
BOARD_MOTOR_PORT = 3457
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

    #: True: シミュレーションの条件（負荷抵抗）を変えられる（シミュレータにつないでいる）
    simulation = False
    #: True: 設定値と変数の一覧を頼んでみる（対応していない接続先は断るか、返事をしない）
    queryable = False
    #: True: 接続先が自分の標準シナリオで動く（テストシナリオの指令と重なる）
    scripted = False

    def __init__(self) -> None:
        """停止の合図と、送信のロックを用意する."""
        self._stopping = threading.Event()
        self._send_lock = threading.Lock()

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

    @property
    def can_send(self) -> bool:
        """今、指令を送れるか（開いていて、送り先が分かっている）."""
        return False

    # @trace SPEC-TOOL-009
    def send(self, line: str) -> None:
        """指令を 1 行送る（改行はここで付ける）. 別のスレッドから呼んでよい.

        Args:
            line: 指令（改行なし）

        Raises:
            ConnectionError: 送れない（未接続・送り先が分からない・接続先が閉じた）

        """
        if not self.can_send:
            raise ConnectionError(f"指令を送れません: {self.describe()}")
        data = (line.strip() + "\n").encode("utf-8")
        with self._send_lock:
            try:
                self._write(data)
            except OSError as e:
                raise ConnectionError(f"指令を送れません: {e}") from e

    def _write(self, data: bytes) -> None:
        """指令のバイト列を送る（送れる取得元だけが実装する）.

        Args:
            data: 送るバイト列（改行付き）

        Raises:
            NotImplementedError: 送れない取得元

        """
        raise NotImplementedError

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
    """シミュレータのプロセスを起動し、標準出力を 1 行ずつ読む. 指令は標準入力に書く."""

    simulation = True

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

    @property
    def can_send(self) -> bool:
        """プロセスが動いていれば送れる."""
        return self._proc is not None and self._proc.stdin is not None and self._proc.poll() is None

    def _write(self, data: bytes) -> None:
        """標準入力に書いてすぐ流す.

        Args:
            data: 送るバイト列（改行付き）

        """
        assert self._proc is not None and self._proc.stdin is not None
        self._proc.stdin.write(data.decode("utf-8"))
        self._proc.stdin.flush()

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

    queryable = True  # 調整用のファームウェアなら答える

    def __init__(self, port: str, baud: int = DEFAULT_BAUD, serial_factory: Any = None) -> None:
        """接続先を決める（まだポートを開かない）.

        Args:
            port: ポート名（Windows は ``COM3``、Linux は ``/dev/ttyACM0`` など）。
                仮想評価ボードには ``socket://localhost:3456`` でつなぐ
            baud: 通信速度 [bps]
            serial_factory: ポートを開く関数（テスト用。既定は ``serial.serial_for_url``）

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

            factory = serial.serial_for_url  # ポート名のほか、socket://host:port も開ける
        self._serial = factory(self._port, self._baud, timeout=POLL_TIMEOUT_S)

    @property
    def can_send(self) -> bool:
        """ポートが開いていれば送れる."""
        return self._serial is not None and not self.stopping

    def _write(self, data: bytes) -> None:
        """ポートに書く.

        Args:
            data: 送るバイト列（改行付き）

        """
        self._serial.write(data)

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


# @trace SPEC-TOOL-025 SPEC-TOOL-027
class MotorSource(SerialSource):
    """仮想評価ボードの仮想モータの窓口（TCP）. 波形の行はなく、条件の読み出しと変更だけに答える."""

    simulation = True  # ファームウェアの起動を待たずに、つないですぐ頼める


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
        self._peer: tuple[str, int] | None = None  # 最後にデータを送ってきた相手（指令の送り先）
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
                data, self._peer = self._sock.recvfrom(65_535)
            except TimeoutError:
                continue
            except OSError:
                if self.stopping:
                    break  # stop() でソケットを閉じた
                raise
            if not data.endswith(b"\n"):
                data += b"\n"  # データグラムの終わりは行の終わりとみなす
            yield from self.splitter.feed(data)

    @property
    def can_send(self) -> bool:
        """データを受け取った後なら、その相手に送れる."""
        return self._sock is not None and self._peer is not None and not self.stopping

    def _write(self, data: bytes) -> None:
        """最後にデータを送ってきた相手にデータグラムで送る.

        Args:
            data: 送るバイト列（改行付き）

        """
        assert self._sock is not None and self._peer is not None
        self._sock.sendto(data, self._peer)

    def _close(self) -> None:
        """ソケットを閉じる."""
        if self._sock is not None:
            self._sock.close()

    def describe(self) -> str:
        """待ち受けているアドレス."""
        return f"udp: {self._addr[0]}:{self.port}"
