"""UML の状態遷移図で描いたテストシナリオを読み、検査する（SPEC-TOOL-029、050、051）.

Mermaid の ``stateDiagram-v2`` の文字を読む。1 つの状態がシナリオの 1 段階になる。

| 書き方 | 意味 |
|---|---|
| ``[*] --> 加速 : run 50`` | 始めの段階と、始めにすること |
| ``A --> B : after 1.0 s / load_nm = 5`` | A に入って 1.0 秒後に、負荷トルクを 5 にして B へ移る |
| ``A --> B : when freq_hz >= 50`` | 波形の値が条件に合ったら B へ移る |
| ``noise_a = 3 for 0.2 s`` | 0.2 秒だけ変えて、元に戻す |
| ``合格 --> [*]``・``不合格 --> [*]`` | 終わりの段階と、結果 |

することは ``,`` で区切って並べる。矢印を複数書いたときは、先に書いたものから調べる。

注釈（``%%``）の中の次の 3 つは、シナリオの説明として読む。どれも省ける。

| 書き方 | 意味 |
|---|---|
| ``%% 題名: 単位ステップ応答`` | 画面のテンプレートの一覧に出す名前 |
| ``%% 接続先: vf, vector, board`` | 実行できる接続先 |
| ``%% 表示: speed_hz, iq_ref_a`` | 実行するときに波形に出す変数 |
"""

from __future__ import annotations

import math
import operator
import re
from collections.abc import Callable, Iterable
from dataclasses import dataclass, field
from pathlib import Path

from waveform_viewer import commands

#: 終わりの段階の名前
PASSED = "合格"
FAILED = "不合格"
#: 図の始まりと終わりの印
MARK = "[*]"
#: いつも波形に出ている値（これ以外は、接続先の変数の一覧から選ぶ）
WAVE_VALUES = ("freq_hz", "voltage_v", "current_a")
STATES = ("STOP", "RUN", "FAULT")
#: 接続先の種類と、画面に出す名前
TARGETS = {
    "vf": "シミュレータの V/f 制御（--control vf）",
    "vector": "シミュレータのベクトル制御（--control vector）",
    "board": "仮想評価ボード（--virtual-board）",
}
#: 時間を決めた変更の範囲 [s]（MotorConsole.cs と同じ）
MIN_DURATION_S = 0.001
MAX_DURATION_S = 60.0

_OPERATORS: dict[str, Callable[[object, object], bool]] = {
    ">=": operator.ge,
    "<=": operator.le,
    "==": operator.eq,
    "!=": operator.ne,
    ">": operator.gt,
    "<": operator.lt,
}
_NUMBER = r"[-+]?(?:\d+\.?\d*|\.\d+)(?:[eE][-+]?\d+)?"
_ARROW = re.compile(r"(\[\*\]|[^\s:\[\]{}<>]+)\s*-->\s*(\[\*\]|[^\s:\[\]{}<>]+)\s*(?::\s*(.*))?$")
_AFTER = re.compile(rf"after\s+({_NUMBER})\s*s$")
_WHEN = re.compile(r"when\s+(\w+)\s*(>=|<=|==|!=|>|<)\s*(\S+)$")
_NOTE = re.compile(r"(題名|接続先|表示)\s*[:：]\s*(.*)$")
_RUN = re.compile(rf"run\s+({_NUMBER})$")
_SET = re.compile(rf"(\w+)\s*=\s*({_NUMBER})(?:\s+for\s+({_NUMBER})\s*s)?$")


class ScenarioError(ValueError):
    """シナリオを実行できない. ``problems`` に理由をすべて持つ."""

    def __init__(self, problems: Iterable[str]) -> None:
        """理由を並べる.

        Args:
            problems: 理由（行の番号つき）

        """
        self.problems = tuple(problems)
        super().__init__("\n".join(self.problems))


@dataclass(frozen=True, slots=True)
class Condition:
    """波形の値の条件."""

    name: str  #: 値の名前（state か、変数の名前）
    symbol: str  #: 比べ方
    value: float | str  #: 比べる値

    def holds(self, actual: float | str | None) -> bool:
        """条件に合うか（値がまだ届いていなければ、合わない）.

        Args:
            actual: 今の値

        """
        if actual is None or (isinstance(actual, float) and math.isnan(actual)):
            return False
        return _OPERATORS[self.symbol](actual, self.value)


@dataclass(frozen=True, slots=True)
class Action:
    """すること 1 つ. ``name`` があれば接続先の条件、なければ運転の指令."""

    line: int  #: 書いてある行の番号
    command: str = ""  #: 運転の指令
    name: str = ""  #: 条件の名前（仮想モータの条件か、シミュレータの設定値）
    value: float = 0.0  #: 新しい値
    duration_s: float = 0.0  #: 元に戻すまでの時間 [s]（0 なら戻さない）


@dataclass(frozen=True, slots=True)
class Transition:
    """矢印 1 本."""

    line: int  #: 書いてある行の番号
    source: str  #: 今の段階
    target: str  #: 次の段階
    label: str  #: 書いてあるとおりの文字
    after_s: float | None = None  #: この段階に入ってからの時間 [s]
    when: Condition | None = None  #: 波形の値の条件
    actions: tuple[Action, ...] = ()  #: 移るときにすること


# @trace SPEC-TOOL-029
@dataclass(frozen=True, slots=True)
class Scenario:
    """検査を通ったシナリオ."""

    name: str  #: 画面に出す名前（ファイル名）
    start: Transition  #: 始めの矢印
    transitions: tuple[Transition, ...]  #: 段階の間の矢印（書いた順）
    stages: tuple[str, ...] = field(default=())  #: 段階の名前（出てくる順）
    title: str = ""  #: 題名（書いてなければ空）
    targets: tuple[str, ...] = ()  #: 実行できる接続先の種類（書いてなければ空で、どこでも試せる）
    shown: tuple[str, ...] = ()  #: 実行するときに波形に出す変数
    note: str = ""  #: 始めの矢印より前に書いた説明

    def exits(self, stage: str) -> tuple[Transition, ...]:
        """段階から出る矢印を、書いた順に返す.

        Args:
            stage: 段階の名前

        """
        return tuple(t for t in self.transitions if t.source == stage)

    @property
    def actions(self) -> tuple[Action, ...]:
        """すること（始めの矢印の分を含む）."""
        return tuple(a for t in (self.start, *self.transitions) for a in t.actions)

    @property
    def variables(self) -> tuple[str, ...]:
        """条件に使う値と波形に出す値のうち、接続先に選んで伝える変数."""
        names = (
            *(t.when.name for t in self.transitions if t.when is not None),
            *self.shown,
        )
        return tuple(dict.fromkeys(n for n in names if n not in (*WAVE_VALUES, "state")))


def load(path: str | Path) -> Scenario:
    """ファイルを読む.

    Args:
        path: シナリオのファイル（UTF-8）

    Returns:
        検査を通ったシナリオ

    Raises:
        ScenarioError: 読めないか、書き方が正しくない

    """
    try:
        text = Path(path).read_text(encoding="utf-8-sig")
    except (OSError, UnicodeDecodeError) as e:
        raise ScenarioError([f"読み込めません: {path}（{e}）"]) from e
    return parse(text, Path(path).name)


# @trace SPEC-TOOL-029
def parse(text: str, name: str = "scenario") -> Scenario:
    """文字を読み、書き方と段階のつながりを検査する.

    Args:
        text: Mermaid の状態遷移図
        name: 画面に出す名前

    Returns:
        検査を通ったシナリオ

    Raises:
        ScenarioError: 正しくない（見つかった理由をすべて持つ）

    """
    problems: list[str] = []
    arrows: list[Transition] = []
    header = False
    notes: dict[str, tuple[str, ...]] = {}
    remarks: list[str] = []
    for number, raw in enumerate(text.splitlines(), start=1):
        line = raw.strip()
        if not line:
            continue
        if line.startswith("%%"):
            remark = line.lstrip("%").strip()
            if match := _NOTE.match(remark):
                try:
                    notes[match[1]] = _note(match[1], match[2])
                except commands.CommandError as e:
                    problems.append(f"{number} 行目: {e}")
            elif remark and not arrows:
                remarks.append(remark)
            continue
        if not header:
            header = True
            if line not in ("stateDiagram-v2", "stateDiagram"):
                problems.append(f"{number} 行目: 始めの行は stateDiagram-v2 にしてください: {line}")
            continue
        if line.startswith("direction "):
            continue
        match = _ARROW.match(line)
        if match is None:
            problems.append(
                f"{number} 行目: 「段階 --> 段階 : きっかけ / すること」の形ではありません: {line}"
            )
            continue
        try:
            arrows.append(_transition(number, match[1], match[2], (match[3] or "").strip()))
        except commands.CommandError as e:
            problems.append(f"{number} 行目: {e}")
    if not problems:
        problems = _check_flow(arrows)
    if problems:
        raise ScenarioError(problems)
    starts = [t for t in arrows if t.source == MARK]
    inner = tuple(t for t in arrows if MARK not in (t.source, t.target))
    stages = dict.fromkeys(s for t in arrows for s in (t.source, t.target) if s != MARK)
    return Scenario(
        name,
        starts[0],
        inner,
        tuple(stages),
        title="".join(notes.get("題名", ())),
        targets=notes.get("接続先", ()),
        shown=notes.get("表示", ()),
        note="\n".join(remarks),
    )


# @trace SPEC-TOOL-051
def _note(key: str, text: str) -> tuple[str, ...]:
    """題名・接続先・表示を読む（題名は 1 つの文字、ほかは ``,`` で区切る）."""
    if key == "題名":
        return (text,)
    words = tuple(dict.fromkeys(w.strip() for w in text.split(",")))
    if key == "接続先":
        wrong = [w for w in words if w not in TARGETS]
        if wrong:
            raise commands.CommandError(
                f"接続先は {'・'.join(TARGETS)} から選んでください: {wrong[0] or '（空）'}"
            )
    elif any(not re.fullmatch(r"\w+", w) for w in words):
        raise commands.CommandError(f"表示には、変数の名前を , で区切って書いてください: {text}")
    return words


def _transition(line: int, source: str, target: str, label: str) -> Transition:
    """矢印 1 本を読む."""
    if target == MARK:
        if source not in (PASSED, FAILED) or label:
            raise commands.CommandError(
                f"終わりの矢印は「{PASSED} --> [*]」か「{FAILED} --> [*]」にしてください"
            )
        return Transition(line, source, target, label)
    if source in (PASSED, FAILED):
        raise commands.CommandError(f"{source} からは [*] にだけ移れます")
    if source == MARK:  # 始めの矢印には、きっかけがない
        return Transition(line, source, target, label, actions=_actions(line, label))
    trigger, slash, rest = (part.strip() for part in label.partition("/"))
    if slash and not rest:
        raise commands.CommandError("「/」の後に、することを書いてください")
    actions = _actions(line, rest)
    if match := _AFTER.match(trigger):
        return Transition(
            line,
            source,
            target,
            label,
            after_s=_number(match[1], 0.0, 600.0, "時間", "s"),
            actions=actions,
        )
    if match := _WHEN.match(trigger):
        condition = _condition(match[1], match[2], match[3])
        return Transition(line, source, target, label, when=condition, actions=actions)
    raise commands.CommandError(
        f"きっかけは「after 1.0 s」か「when freq_hz >= 50」の形にしてください: {trigger or '（空）'}"
    )


def _condition(name: str, symbol: str, text: str) -> Condition:
    """条件を読む."""
    if name == "state":
        if symbol not in ("==", "!=") or text not in STATES:
            raise commands.CommandError(
                f"state は「state == FAULT」の形で、{'・'.join(STATES)} と比べてください"
            )
        return Condition(name, symbol, text)
    if not re.fullmatch(_NUMBER, text):
        raise commands.CommandError(f"数ではありません: {text}")
    return Condition(name, symbol, float(text))


def _actions(line: int, text: str) -> tuple[Action, ...]:
    """することを読む（空なら何もしない）."""
    return tuple(_action(line, part.strip()) for part in text.split(",")) if text else ()


def _action(line: int, text: str) -> Action:
    """することを 1 つ読む."""
    if text in ("stop", "reset"):
        return Action(line, command=text)
    if match := _RUN.match(text):
        return Action(line, command=commands.run(float(match[1])))
    if match := _SET.match(text):
        duration = 0.0
        if match[3] is not None:
            duration = _number(match[3], MIN_DURATION_S, MAX_DURATION_S, "時間", "s")
        return Action(line, name=match[1], value=float(match[2]), duration_s=duration)
    raise commands.CommandError(
        f"することは run <Hz>・stop・reset・<名前> = <値>（for <秒> s）です: {text or '（空）'}"
    )


def _number(text: str, low: float, high: float, what: str, unit: str) -> float:
    """範囲を調べて数にする."""
    value = float(text)
    if not low <= value <= high:
        raise commands.CommandError(f"{what}は {low:g}〜{high:g} {unit} です: {text}")
    return value


def _check_flow(arrows: list[Transition]) -> list[str]:
    """段階のつながりを検査し、見つかった理由を返す."""
    starts = [t for t in arrows if t.source == MARK]
    if len(starts) != 1:
        return [f"始めの矢印「[*] --> 段階」は 1 本にしてください（今は {len(starts)} 本）"]
    following: dict[str, list[str]] = {}
    for t in arrows:
        following.setdefault(t.source, []).append(t.target)
        following.setdefault(t.target, [])
    reached = _reach(MARK, {**following, MARK: [starts[0].target]})
    problems = []
    for stage in following:
        if stage == MARK:
            continue
        if stage not in reached and stage not in (PASSED, FAILED):  # 使わない終わりは、あってもよい
            problems.append(f"「{stage}」には、始めからたどり着けません")
        elif stage in reached and MARK not in _reach(stage, {**following, MARK: []}):
            problems.append(f"「{stage}」から、終わり（{PASSED}・{FAILED} --> [*]）に進めません")
    return problems


def _reach(start: str, following: dict[str, list[str]]) -> set[str]:
    """矢印をたどって着ける段階（始めの段階を含む）を返す."""
    found, waiting = {start}, [start]
    while waiting:
        for target in following[waiting.pop()]:
            if target not in found:
                found.add(target)
                waiting.append(target)
    return found
