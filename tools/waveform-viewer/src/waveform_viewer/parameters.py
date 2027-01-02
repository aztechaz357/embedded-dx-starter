"""接続先の設定値の一覧と、変更の結果（SPEC-TOOL-015〜017。形式は SPEC-PARAM-001）.

接続先の返事（``#`` で始まる行）を :class:`ParameterStore` が読み、画面はその写しを表にするだけにする。
取得スレッドが書き込み、GUI のスレッドが読み出すので、どちらからも安全に使える。

| 返事 | 意味 |
|---|---|
| ``# param <名前> <今の値> <最小> <最大> <単位> <any か stop>`` | 設定値 1 つ |
| ``# end params`` | 一覧の終わり |
| ``# ok set <名前> <新しい値> <時刻 s>`` | 変えた |
| ``# error set <名前> <理由>`` | 断った |
"""

from __future__ import annotations

import math
import threading
from dataclasses import dataclass

from waveform_viewer.commands import CommandError

#: 設定値の表示名（一覧にない名前は、そのまま出す）
LABELS = {
    "control_mode": "制御方式",
    "v_per_hz": "V/f 比",
    "accel_rate_hz_s": "加減速レート",
    "max_voltage_v": "電圧の上限",
    "oc_threshold_a": "過電流しきい値",
    "oc_trip_count": "過電流の判定回数",
    "current_kp": "電流制御の比例ゲイン",
    "current_ki": "電流制御の積分ゲイン",
    "speed_kp": "速度制御の比例ゲイン",
    "speed_ki": "速度制御の積分ゲイン",
    "iq_max_a": "q 軸電流の上限",
    "load_nm": "負荷トルク",
    "noise_a": "電流センサのノイズ",
    "offset_a": "電流センサのずれ",
    "dc_v": "直流電圧",
    "locked": "軸の固定",
    "shorted": "端子の短絡",
    "trip_wire_off": "遮断信号の外れ",
    "adc_stuck": "電流の測定不能",
    "motor_r_ohm": "モータ: 抵抗",
    "motor_l_h": "モータ: インダクタンス",
    "motor_flux_wb": "モータ: 鎖交磁束",
    "motor_inertia_kgm2": "モータ: 慣性モーメント",
    "motor_friction_nms": "モータ: 粘性摩擦",
}
#: 制御方式の設定値の名前と、値の意味（SPEC-PARAM-013）
CONTROL_MODE = "control_mode"
CONTROL_MODES = {0.0: "V/f 制御", 1.0: "ベクトル制御"}
#: 残しておく変更の数（超えたら古い順に捨てる）
MAX_CHANGES = 200


# @trace SPEC-TOOL-015
@dataclass(frozen=True, slots=True)
class Parameter:
    """設定値 1 つ（接続先が返した内容）."""

    name: str  #: 名前（指令で使う）
    value: float  #: 今の値
    minimum: float  #: 最小
    maximum: float  #: 最大
    unit: str  #: 単位（故障のように、0 か 1 で表すものは空）
    stop_only: bool  #: True: STOP のときだけ変えられる

    @property
    def label(self) -> str:
        """画面に出す名前."""
        return LABELS.get(self.name, self.name)

    @property
    def range_text(self) -> str:
        """入力できる値の説明."""
        if not self.unit:
            return "0: 正常・1: 故障"
        return f"{self.minimum:g}〜{self.maximum:g}"

    # @trace SPEC-TOOL-017 SPEC-TOOL-035
    def parse(self, text: str) -> float:
        """入力した文字列を、この設定値の新しい値にする.

        接続先でも同じ検査をする。ここで先に調べるのは、送る前に理由を出すため。

        Args:
            text: 入力欄の文字列

        Returns:
            新しい値

        Raises:
            CommandError: 数でないか、範囲の外

        """
        try:
            value = float(text)
        except ValueError:
            raise CommandError(f"数ではありません: {text or '（空）'}") from None
        if not (math.isfinite(value) and self.minimum <= value <= self.maximum):
            raise CommandError(
                f"範囲は {self.minimum:g}〜{self.maximum:g} {self.unit} です: {text}"
            )
        if not self.unit and value not in (0.0, 1.0):
            raise CommandError(f"0 か 1 にしてください: {text}")
        return value


# @trace SPEC-TOOL-016
@dataclass(frozen=True, slots=True)
class Change:
    """反映された変更 1 つ（波形に縦線を引く）."""

    name: str  #: 設定値の名前
    time_s: float  #: 反映した時刻 [s]
    before: float | None  #: 変える前の値（一覧を受け取る前なら None）
    after: float  #: 変えた後の値

    @property
    def text(self) -> str:
        """縦線に添える文字."""

        def show(value: float) -> str:
            return CONTROL_MODES.get(value, "") if self.name == CONTROL_MODE else f"{value:g}"

        before = "" if self.before is None else show(self.before)
        return f"{LABELS.get(self.name, self.name)} {before}→{show(self.after)}"


@dataclass(frozen=True, slots=True)
class Result:
    """最後の変更の結果."""

    ok: bool  #: True: 反映された
    text: str  #: 画面に出す文字（断られたときは理由）


# @trace SPEC-TOOL-015 SPEC-TOOL-016 SPEC-TOOL-017
class ParameterStore:
    """接続先の返事から、設定値の一覧・変更の記録・結果を作る."""

    def __init__(self) -> None:
        """何も受け取っていない状態で作る."""
        self._lock = threading.Lock()
        self._pending: list[Parameter] = []
        self._params: tuple[Parameter, ...] = ()
        self._defaults: dict[tuple[float | None, str], float] = {}  # 制御方式と名前ごと
        self._changes: list[Change] = []
        self._results: dict[str, Result] = {}

    @property
    def parameters(self) -> tuple[Parameter, ...]:
        """設定値の一覧（接続先が対応していなければ空）."""
        with self._lock:
            return self._params

    @property
    def changes(self) -> tuple[Change, ...]:
        """反映された変更（古い順）."""
        with self._lock:
            return tuple(self._changes)

    def get(self, name: str) -> Parameter | None:
        """名前の合う設定値を返す（なければ None）."""
        return next((p for p in self.parameters if p.name == name), None)

    # @trace SPEC-TOOL-042
    @property
    def control_mode(self) -> float | None:
        """今の制御方式（:data:`CONTROL_MODES` の値。接続先で切り替えられなければ None）."""
        with self._lock:
            return self._mode()

    def _mode(self) -> float | None:
        """今の制御方式（ロックの中で呼ぶ）."""
        return next((p.value for p in self._params if p.name == CONTROL_MODE), None)

    def default(self, name: str) -> float | None:
        """今の制御方式で、最初に受け取った値（標準に戻すときに使う）を返す."""
        with self._lock:
            return self._defaults.get((self._mode(), name))

    def result(self, name: str) -> Result | None:
        """最後の変更の結果を返す（まだ変えていなければ None）."""
        with self._lock:
            return self._results.get(name)

    def reject(self, name: str, reason: str) -> None:
        """送る前に止めた理由を残す.

        Args:
            name: 設定値の名前
            reason: 理由

        """
        with self._lock:
            self._results[name] = Result(False, reason)

    def feed(self, line: str) -> bool:
        """受信した 1 行を読む.

        Args:
            line: 受信した行

        Returns:
            設定値の返事として読んだか（False なら、波形の行かほかの通知）

        """
        words = line.split()
        if len(words) < 3 or words[0] != "#":
            return False
        with self._lock:
            try:
                return self._read(words)
            except ValueError:  # 途中で切れた行など
                return False

    def _read(self, words: list[str]) -> bool:
        """語に分けた返事を読む（ロックの中で呼ぶ）."""
        match words[1:]:
            case ["param", name, value, low, high, unit, when]:
                unit = "" if unit == "-" else unit
                self._pending.append(
                    Parameter(name, float(value), float(low), float(high), unit, when == "stop")
                )
            case ["end", "params"]:
                self._params = tuple(self._pending)
                self._pending = []
                for p in self._params:
                    self._defaults.setdefault((self._mode(), p.name), p.value)
            case ["ok", "set", name, value, time_s]:
                before = next((p.value for p in self._params if p.name == name), None)
                change = Change(name, float(time_s), before, float(value))
                if name == CONTROL_MODE and before != change.after:
                    self._results = {}  # 前の制御方式の設定値の結果
                self._changes = [*self._changes, change][-MAX_CHANGES:]
                self._results[name] = Result(True, f"{change.after:g} に変えました")
                self._params = tuple(
                    Parameter(p.name, change.after, p.minimum, p.maximum, p.unit, p.stop_only)
                    if p.name == name
                    else p
                    for p in self._params
                )
            case ["error", "set", name, *reason]:
                self._results[name] = Result(False, " ".join(reason))
            case _:
                return False
        return True
