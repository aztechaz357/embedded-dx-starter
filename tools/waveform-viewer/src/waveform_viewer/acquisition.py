"""取得スレッド: 取得元の行をサンプルに変換してバッファに入れる（SPEC-TOOL-007、SPEC-TOOL-008）.

描画（GUI のスレッド）とは別のスレッドで動くので、描画が遅れても受信は止まらない。
"""

from __future__ import annotations

import contextlib
import threading
from dataclasses import dataclass

from waveform_viewer import commands
from waveform_viewer.buffer import SampleBuffer
from waveform_viewer.captures import CaptureStore
from waveform_viewer.parameters import CONTROL_MODE, ParameterStore
from waveform_viewer.samples import CSV_HEADER, VECTOR_CSV_HEADER, Sample, parse_line
from waveform_viewer.sources import Source
from waveform_viewer.variables import VariableStore


@dataclass(frozen=True, slots=True)
class AcquisitionStats:
    """取得の件数（画面の状態表示用）."""

    received: (
        int  #: 観測中に受信した行の数（ヘッダ行と、設定値・変数・1 ms ごとの記録の返事を除く）
    )
    accepted: int  #: サンプルに変換できた数
    rejected: int  #: 形式の違う行・途中で切れた行として捨てた数
    dropped: int  #: バッファが一杯で捨てた古いサンプルの数


# @trace SPEC-TOOL-007 SPEC-TOOL-008
class Acquisition:
    """取得元から読み続け、サンプルをバッファに入れるスレッド."""

    def __init__(
        self, source: Source, buffer: SampleBuffer, motor: Acquisition | None = None
    ) -> None:
        """取得元と書き込み先を決める（まだ始めない）.

        Args:
            source: データの取得元
            buffer: サンプルの書き込み先
            motor: 仮想評価ボードの仮想モータとの接続（ほかの接続先では None）

        """
        self.motor = motor  #: 仮想モータとの接続. 負荷トルクは、この接続の設定値として扱う
        self.source = source
        self.buffer = buffer
        self.parameters = ParameterStore()  #: 接続先の設定値と、変更の結果
        self.variables = VariableStore()  #: 接続先の変数と、選んだ変数の波形
        self.captures = CaptureStore()  #: 接続先がためた、1 ms ごとの記録
        self.error: BaseException | None = None  #: 取得中に起きた例外（なければ None）
        self.observing = (
            True  #: 波形を取り込むか. False でも接続は保ち、指令は送れる（SPEC-TOOL-036）
        )
        self._latest: Sample | None = None
        self._received = 0
        self._accepted = 0
        self._rejected = 0
        self._lock = threading.Lock()
        self._thread = threading.Thread(target=self._run, name="acquisition", daemon=True)

    @property
    def running(self) -> bool:
        """取得スレッドが動いているか."""
        return self._thread.is_alive()

    # @trace SPEC-TOOL-036
    @property
    def latest(self) -> Sample | None:
        """最後に届いたサンプル（観測を止めている間に届いたものも含む。なければ None）."""
        with self._lock:
            latest = self._latest
        if latest is not None:
            return latest
        kept = self.buffer.snapshot(1)
        return kept[0] if kept else None

    def stats(self) -> AcquisitionStats:
        """今の件数を返す.

        Returns:
            受信・変換・破棄の件数

        """
        with self._lock:
            return AcquisitionStats(
                self._received, self._accepted, self._rejected, self.buffer.dropped
            )

    # @trace SPEC-TOOL-009
    def send(self, line: str) -> None:
        """接続先に指令を 1 行送る（取得元の :meth:`~waveform_viewer.sources.Source.send` に任せる）.

        Args:
            line: 指令（改行なし）

        """
        self.source.send(line)

    def start(self) -> None:
        """取得元を開き、取得スレッドを始める.

        仮想モータにつながらなくても、波形は見られるように、理由を ``motor.error`` に残して続ける。
        """
        self.source.start()
        self._thread.start()
        if self.motor is not None:
            try:
                self.motor.start()
            except OSError as exc:
                self.motor.error = exc

    # @trace SPEC-TOOL-022
    @property
    def can_query(self) -> bool:
        """設定値と変数の一覧を頼めるか.

        ボードは、つないだ後に起動することがある。指令が捨てられないように、最初の行が届いてから頼む。
        """
        source = self.source
        if not (self.running and source.can_send):
            return False
        return source.simulation or (source.queryable and self._latest is not None)

    # @trace SPEC-TOOL-015
    def request_parameters(self) -> None:
        """設定値の一覧を頼む（対応していない接続先は返事をしない）. 送れないときは何もしない."""
        with contextlib.suppress(ConnectionError):
            self.send(commands.params())

    # @trace SPEC-TOOL-018
    def request_variables(self) -> None:
        """変数の一覧を頼む（対応していない接続先は返事をしない）. 送れないときは何もしない."""
        with contextlib.suppress(ConnectionError):
            self.send(commands.variables())

    # @trace SPEC-TOOL-042
    def _reload(self) -> None:
        """制御方式が変わったので、前の変数を捨て、設定値と変数の一覧を取り直す."""
        self.variables.reset()
        self.request_parameters()
        self.request_variables()

    def _feed_reply(self, line: str) -> bool:
        """設定値・変数・1 ms ごとの記録の返事なら読む（波形の行なら False）."""
        if line.startswith("@") and not self.observing:
            return True  # 観測を止めている間の、選んだ変数の値
        mode = self.parameters.control_mode
        if line.startswith(f"# ok set {CONTROL_MODE} ") and self.parameters.feed(line):
            if self.parameters.control_mode != mode:
                self._reload()
            return True
        return line[:1] in ("#", "@", "^") and (
            self.parameters.feed(line) or self.variables.feed(line) or self.captures.feed(line)
        )

    def stop(self, timeout: float = 2.0) -> None:
        """取得元を止め、スレッドが終わるのを待つ.

        Args:
            timeout: 待つ時間の上限 [s]

        """
        if self.motor is not None:
            self.motor.stop(timeout)
        self.source.stop()
        self.join(timeout)

    def join(self, timeout: float | None = None) -> None:
        """取得元が終わる（プロセスの終了など）まで待つ.

        Args:
            timeout: 待つ時間の上限 [s]。``None`` なら終わるまで待つ

        """
        if self._thread.is_alive():
            self._thread.join(timeout)

    def _run(self) -> None:
        """取得スレッドの本体: 行を変換してバッファに入れる. 例外は ``error`` に残して終わる."""
        try:
            for line in self.source.lines():
                if line.strip() in (CSV_HEADER, VECTOR_CSV_HEADER) or self._feed_reply(line):
                    continue
                sample = parse_line(line)
                with self._lock:
                    if sample is not None:
                        self._latest = sample
                    if self.observing:
                        self._received += 1
                        self._accepted += sample is not None
                        self._rejected += sample is None
                if sample is not None and self.observing:
                    self.buffer.append(sample)
        except Exception as exc:  # noqa: BLE001  取得元の異常は画面に出すために残す
            if not self.source.stopping:
                self.error = exc
