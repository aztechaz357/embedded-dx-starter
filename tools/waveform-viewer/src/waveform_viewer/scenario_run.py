"""テストシナリオを、仮想評価ボードかシミュレータで実行する（SPEC-TOOL-030〜032、050）.

届いた波形を 1 行ずつ見て段階を進める。画面の描き直しと関係なく進むように、専用のスレッドで動かす。
時間は、波形の時刻で数える。指令は波形を見てから送るので、起こる時刻は少し遅れる。

終わったとき・中止したとき・異常のときは、変えた条件を始める前の値に戻し、停止指令を送る。
"""

from __future__ import annotations

import contextlib
import csv
import math
import threading
import time
from collections.abc import Callable
from dataclasses import dataclass
from enum import Enum
from pathlib import Path

import numpy as np

from waveform_viewer import commands
from waveform_viewer.acquisition import Acquisition
from waveform_viewer.parameters import Change
from waveform_viewer.samples import Sample
from waveform_viewer.scenario import (
    FAILED,
    PASSED,
    TARGETS,
    Action,
    Scenario,
    ScenarioError,
    Transition,
)

#: 波形を見る間隔 [s]
STEP_S = 0.005
#: 接続先の返事（一覧・変更の受け付け）と、波形の行を待つ時間の上限 [s]
REPLY_TIMEOUT_S = 5.0
#: 1 つの段階にいられる時間の上限 [s]（条件に合わないまま、終わらなくなるのを防ぐ）
STAGE_TIMEOUT_S = 600.0
#: シミュレータの設定値が戻ったかを調べる間隔 [s]（制御周期 10 ms より十分長くする）
RESTORE_CHECK_S = 0.2
#: 変数の値を、まだ新しいとみなす時間 [s]
FRESH_S = 0.1


class Outcome(Enum):
    """実行の結果."""

    RUNNING = "実行中"
    PASSED = PASSED
    FAILED = FAILED
    ABORTED = "中止"
    ERROR = "実行できません"


@dataclass(frozen=True, slots=True)
class Step:
    """段階に入った記録 1 つ."""

    stage: str  #: 段階の名前
    time_s: float  #: 入った時刻 [s]（波形の時刻）
    label: str  #: 入ったきっかけ（矢印に書いてある文字）

    @property
    def text(self) -> str:
        """波形の縦線に添える文字."""
        return self.stage


@dataclass(frozen=True, slots=True)
class Progress:
    """今の進み具合."""

    outcome: Outcome
    steps: tuple[Step, ...] = ()
    message: str = ""  #: 実行できなかった理由

    @property
    def stage(self) -> str:
        """今の段階（始まっていなければ空）."""
        return self.steps[-1].stage if self.steps else ""


# @trace SPEC-TOOL-034
def save_steps(progress: Progress, path: str | Path) -> int:
    """段階に入った時刻と結果を CSV で保存する.

    Args:
        progress: 進み具合
        path: 保存先

    Returns:
        段階の数

    """
    with open(path, "w", encoding="utf-8", newline="") as f:
        out = csv.writer(f, lineterminator="\n")
        out.writerow(("time_s", "stage", "trigger"))
        out.writerows((f"{s.time_s:.3f}", s.stage, s.label) for s in progress.steps)
        if progress.outcome not in (Outcome.PASSED, Outcome.FAILED) or progress.message:
            out.writerow(("", progress.outcome.value, progress.message))
    return len(progress.steps)


# @trace SPEC-TOOL-050
def target_of(acquisition: Acquisition) -> str | None:
    """接続先の種類（:data:`~waveform_viewer.scenario.TARGETS` のどれか）を返す.

    Args:
        acquisition: 取得スレッド

    Returns:
        種類。シナリオを実行できない接続先か、シミュレータの設定値の一覧が届く前なら None

    """
    if acquisition.motor is not None:
        return "board"
    if not acquisition.source.simulation or not acquisition.parameters.parameters:
        return None
    return "vf" if acquisition.parameters.get("speed_kp") is None else "vector"


class _Stop(Exception):
    """実行を終える合図."""

    def __init__(self, outcome: Outcome, message: str = "") -> None:
        """結果と理由を決める."""
        super().__init__(message)
        self.outcome = outcome


# @trace SPEC-TOOL-030 SPEC-TOOL-031 SPEC-TOOL-032 SPEC-TOOL-050
class ScenarioRunner:
    """シナリオ 1 つを、初めから終わりまで 1 回実行する."""

    def __init__(self, scenario: Scenario, acquisition: Acquisition) -> None:
        """実行する相手を決める（まだ始めない）.

        Args:
            scenario: 検査を通ったシナリオ
            acquisition: 仮想評価ボードかシミュレータにつないだ取得スレッド

        Raises:
            ScenarioError: 実機など、シナリオを実行できない接続先

        """
        if acquisition.motor is None and not acquisition.source.simulation:
            raise ScenarioError(
                [
                    "シナリオは、仮想評価ボード（--virtual-board）か"
                    "シミュレータ（--sim）だけで実行できます"
                ]
            )
        self.scenario = scenario
        self._acq = acquisition
        # 条件を変える相手. シミュレータでは、波形と同じ接続の設定値を変える
        self._motor = acquisition.motor or acquisition
        self._simulator = acquisition.motor is None
        self._lock = threading.Lock()
        self._progress = Progress(Outcome.RUNNING)
        self._abort = threading.Event()
        self._thread = threading.Thread(target=self.run, name="scenario", daemon=True)
        self._seen = 0  # 見終わった波形の行の数
        self._entered_s = 0.0  # 今の段階に入った時刻
        self._last_s = -math.inf  # 最後に見た行の時刻
        self._waiting: list[tuple[Action, tuple[Change, ...], float]] = []  # 返事を待つ変更
        self._before: dict[str, float] = {}  # 変える前の条件の値

    @property
    def progress(self) -> Progress:
        """今の進み具合（どのスレッドから読んでもよい）."""
        with self._lock:
            return self._progress

    @property
    def running(self) -> bool:
        """後始末まで終わっていなければ True."""
        return self._thread.is_alive()

    def start(self) -> None:
        """専用のスレッドで実行を始める."""
        self._thread.start()

    def abort(self, timeout: float = REPLY_TIMEOUT_S) -> None:
        """中止して、後始末が終わるのを待つ.

        Args:
            timeout: 待つ時間の上限 [s]

        """
        self._abort.set()
        self.join(timeout)

    def join(self, timeout: float | None = None) -> None:
        """終わるまで待つ.

        Args:
            timeout: 待つ時間の上限 [s]。``None`` なら終わるまで待つ

        """
        if self._thread.is_alive():
            self._thread.join(timeout)

    def run(self) -> Progress:
        """初めから終わりまで実行し、条件を元に戻して、結果を返す."""
        started = False
        try:
            self._prepare()
            started = True
            self._enter(self.scenario.start, self._latest().time_s)
            while True:
                self._advance()
        except _Stop as stop:
            outcome, message = stop.outcome, str(stop)
        except ConnectionError as e:
            outcome, message = Outcome.ERROR, str(e)
        if started and not self._restore():
            outcome = Outcome.ERROR
            message = f"{message}\n条件を元に戻せませんでした".strip()
        with self._lock:
            self._progress = Progress(outcome, self._progress.steps, message)
            return self._progress

    # ---- 始める前 ----

    def _prepare(self) -> None:
        """一覧を受け取り、名前・範囲・今の状態を調べる. 何も変えずに断る."""
        if self._acq.source.scripted:
            raise _Stop(
                Outcome.ERROR,
                "標準シナリオと重ならないように、--manual を付けて起動し直してください",
            )
        self._motor.request_parameters()
        self._wait(lambda: self._motor.parameters.parameters, "変えられる条件の一覧が届きません")
        self._wait(lambda: self._acq.can_query and self._acq.buffer.total, "波形が届きません")
        targets = self.scenario.targets
        if targets and target_of(self._acq) not in targets:
            names = "か、".join(TARGETS[t] for t in targets)
            raise _Stop(Outcome.ERROR, f"このシナリオは、{names}で実行してください")
        problems = []
        for action in self.scenario.actions:
            if not action.name:
                continue
            param = self._motor.parameters.get(action.name)
            if param is None:
                problems.append(f"{action.line} 行目: 接続先にない条件です: {action.name}")
                continue
            try:
                param.parse(f"{action.value!r}")
            except commands.CommandError as e:
                problems.append(f"{action.line} 行目: {action.name}: {e}")
            if param.stop_only:  # 保護の値と上限. 終わった後に、FAULT のままでは戻せない
                problems.append(f"{action.line} 行目: シナリオからは変えられません: {action.name}")
            if self._simulator and action.duration_s > 0:
                problems.append(
                    f"{action.line} 行目: for は、仮想評価ボードだけで使えます: {action.name}"
                )
            self._before[action.name] = param.value
        problems += self._select_variables()
        state = self._latest().state
        if state != "STOP":
            how = "異常リセット" if state == "FAULT" else "停止"
            problems.append(f"{how}して、STOP になってから始めてください（今は {state}）")
        if problems:
            raise _Stop(Outcome.ERROR, "\n".join(problems))
        self._seen = self._acq.buffer.total

    def _latest(self) -> Sample:
        """最後に届いたサンプル（波形が届いた後に呼ぶ）."""
        latest = self._acq.latest
        assert latest is not None
        return latest

    def _select_variables(self) -> list[str]:
        """条件に使う変数を接続先に選ばせる（今の選択は残す）. 使えなければ理由を返す."""
        needed = self.scenario.variables
        if not needed:
            return []
        store = self._acq.variables
        self._acq.request_variables()
        with contextlib.suppress(_Stop):
            self._wait(lambda: store.variables, "")
        known = {v.name for v in store.variables}
        unknown = [n for n in needed if n not in known]
        if unknown:
            return [
                f"接続先にない変数です: {'・'.join(unknown)}（調整用のファームウェアが要ります）"
            ]
        names = tuple(dict.fromkeys((*store.selected, *needed)))
        if len(names) > store.limit:
            return [f"変数は {store.limit} 個までです。画面で選んでいる変数を減らしてください"]
        self._acq.send(commands.watch(names))
        self._wait(lambda: store.selected == names, "変数を選べません")
        return []

    def _wait(self, done: Callable[[], object], message: str) -> None:
        """条件がそろうまで待つ. 間に合わなければ実行をやめる."""
        limit = time.monotonic() + REPLY_TIMEOUT_S
        while not done():
            self._check_alive()
            if time.monotonic() > limit:
                raise _Stop(Outcome.ERROR, message)
            time.sleep(STEP_S)

    def _check_alive(self) -> None:
        """中止と切断を調べる."""
        if self._abort.is_set():
            raise _Stop(Outcome.ABORTED)
        if not self._acq.running:
            peer = "シミュレータ" if self._simulator else "評価ボード"
            raise _Stop(Outcome.ERROR, f"{peer}との接続が切れました")
        if not self._motor.running:
            raise _Stop(Outcome.ERROR, "仮想モータとの接続が切れました")

    # ---- 実行中 ----

    def _advance(self) -> None:
        """新しく届いた行を順に見て、段階を進める."""
        limit = time.monotonic() + REPLY_TIMEOUT_S
        while self._acq.buffer.total <= self._seen:
            self._check_alive()
            self._check_replies()
            if time.monotonic() > limit:
                raise _Stop(Outcome.ERROR, "波形が届かなくなりました")
            time.sleep(STEP_S)
        samples, self._seen = self._acq.buffer.since(self._seen)
        for sample in samples:
            self._check_alive()
            self._look(sample)
        self._check_replies()

    def _look(self, sample: Sample) -> None:
        """1 行を見て、合う矢印があれば進む."""
        if sample.time_s <= self._last_s:
            raise _Stop(Outcome.ERROR, "接続先がリセットされました")
        self._last_s = sample.time_s
        for transition in self.scenario.exits(self.progress.stage):
            if self._fires(transition, sample):
                self._enter(transition, sample.time_s)
                return
        if sample.time_s - self._entered_s > STAGE_TIMEOUT_S:
            raise _Stop(
                Outcome.FAILED, f"「{self.progress.stage}」が {STAGE_TIMEOUT_S:g} 秒で終わりません"
            )

    def _fires(self, transition: Transition, sample: Sample) -> bool:
        """矢印のきっかけが起きたか."""
        if transition.after_s is not None:
            return sample.time_s - self._entered_s >= transition.after_s - 1e-6
        assert transition.when is not None
        return transition.when.holds(self._value(transition.when.name, sample))

    def _value(self, name: str, sample: Sample) -> float | str | None:
        """条件に使う値. 変数は、この行の時刻までに届いた最新の値."""
        if hasattr(sample, name):
            return getattr(sample, name)
        traces = self._acq.variables.traces(sample.time_s - FRESH_S, sample.time_s)
        if name not in traces.names or len(traces.time_s) == 0:
            return None
        return float(traces.column(name)[int(np.argmax(traces.time_s))])

    def _enter(self, transition: Transition, time_s: float) -> None:
        """することを送り、次の段階に移る. 終わりの段階なら結果を決める."""
        for action in transition.actions:
            self._do(action)
        self._entered_s = time_s
        step = Step(transition.target, time_s, transition.label)
        with self._lock:
            self._progress = Progress(Outcome.RUNNING, (*self._progress.steps, step))
        if transition.target in (PASSED, FAILED):
            while self._waiting:  # 変わっていないのに合格にしない
                self._check_alive()
                self._check_replies()
                time.sleep(STEP_S)
            raise _Stop(Outcome.PASSED if transition.target == PASSED else Outcome.FAILED)

    def _do(self, action: Action) -> None:
        """することを 1 つ送る."""
        if action.command:
            self._acq.send(action.command)
            return
        before = self._motor.parameters.changes
        self._motor.send(commands.set_param(action.name, action.value, action.duration_s))
        self._waiting.append((action, before, time.monotonic() + REPLY_TIMEOUT_S))

    def _check_replies(self) -> None:
        """送った変更が受け付けられたかを調べる."""
        changes = self._motor.parameters.changes
        left = []
        for action, before, limit in self._waiting:
            if any(
                c not in before
                and c.name == action.name
                and math.isclose(c.after, action.value, rel_tol=1e-5, abs_tol=1e-9)
                for c in changes
            ):
                continue
            if time.monotonic() > limit:
                raise _Stop(
                    Outcome.ERROR, f"{action.line} 行目: {action.name} を変えられませんでした"
                )
            left.append((action, before, limit))
        self._waiting = left

    # ---- 後始末 ----

    # @trace SPEC-TOOL-031
    def _restore(self) -> bool:
        """条件を始める前の値に戻し、停止指令を送る. すべて送れたかを返す."""
        ok = True
        try:
            self._acq.send(commands.stop())
        except ConnectionError:
            ok = False
        for name, value in self._before.items():
            try:
                self._motor.send(commands.set_param(name, value))
            except ConnectionError:
                ok = False
        if ok and self._simulator and self._before:
            ok = self._confirm_restored()
        return ok and self._acq.running and self._motor.running

    def _confirm_restored(self) -> bool:
        """シミュレータの設定値が戻るまで送り直す. 戻ったかを返す.

        抵抗とインダクタンスは、片方の範囲がもう片方の値で決まるので、戻す順によっては 1 回目が断られる。
        """
        limit = time.monotonic() + REPLY_TIMEOUT_S
        while self._acq.running and time.monotonic() < limit:
            time.sleep(RESTORE_CHECK_S)
            left = {
                name: value
                for name, value in self._before.items()
                if (p := self._acq.parameters.get(name)) is None
                or not math.isclose(p.value, value, rel_tol=1e-5, abs_tol=1e-9)
            }
            if not left:
                return True
            try:
                for name, value in left.items():
                    self._acq.send(commands.set_param(name, value))
            except ConnectionError:
                return False
        return False
