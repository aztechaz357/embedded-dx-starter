"""テストシナリオの読み取り（scenario）と実行（scenario_run）のコンポーネントテスト（UT-SCN-01〜13）."""

from __future__ import annotations

import queue
import time
from collections.abc import Iterator
from pathlib import Path

import pytest

from waveform_viewer import scenario_run, templates
from waveform_viewer.__main__ import build_parser, main, make_source
from waveform_viewer.acquisition import Acquisition
from waveform_viewer.buffer import SampleBuffer
from waveform_viewer.scenario import TARGETS, Scenario, ScenarioError, load, parse
from waveform_viewer.scenario_run import Outcome, ScenarioRunner, target_of
from waveform_viewer.sources import Source

EXAMPLES = Path(__file__).resolve().parents[1] / "scenarios"
END = """
    合格 --> [*]
    不合格 --> [*]
"""
OVERLOAD = (
    """stateDiagram-v2
    %% 過負荷で止まる
    [*] --> 加速 : run 50
    加速 --> 過負荷 : when freq_hz >= 50 / load_nm = 20, noise_a = 1 for 0.05 s
    過負荷 --> 合格 : when state == FAULT
    過負荷 --> 不合格 : after 0.5 s
"""
    + END
)


def scenario(*arrows: str) -> Scenario:
    """矢印と、終わりの 2 本からシナリオを作る."""
    return parse("stateDiagram-v2\n" + "\n".join(arrows) + END)


class FakeBoard(Source):
    """評価ボードの代わり: 10 ms ごとの行を、実時間の約 10 倍の速さで返す.

    運転すると 1 行に 5 Hz ずつ加速する。負荷が 15 N·m を超えると FAULT になる。
    """

    queryable = True

    def __init__(self) -> None:
        """止まっている状態で作る."""
        super().__init__()
        self.sent: list[str] = []
        self.motor = FakeMotor()
        self.state = "STOP"
        self.freq = self.target = 0.0
        self.time_s = 0.0
        self.selected: tuple[str, ...] = ()
        self.replies: queue.Queue[str] = queue.Queue()

    def start(self) -> None:
        """開く資源はない."""

    @property
    def can_send(self) -> bool:
        """止めるまで送れる."""
        return not self.stopping

    def send(self, line: str) -> None:
        """指令を記録して反映する."""
        if self.stopping:
            raise ConnectionError("closed")
        self.sent.append(line)
        match line.split():
            case ["run", freq] if self.state != "FAULT":
                self.state, self.target = "RUN", float(freq)
            case ["stop"] if self.state == "RUN":
                self.state, self.freq = "STOP", 0.0
            case ["vars"]:
                for reply in ("# var target_hz Hz", "# max 4", "# end vars"):
                    self.replies.put(reply)
            case ["watch", names]:
                self.selected = tuple(names.split(","))
                self.replies.put(f"# ok watch {names}")

    def lines(self) -> Iterator[str]:
        """止めるまで、返事と波形の行を返す."""
        while not self.stopping:
            while not self.replies.empty():
                yield self.replies.get()
            if self.state == "RUN":
                self.freq = min(self.freq + 5.0, self.target)
                if self.motor.values["load_nm"] > 15:
                    self.state, self.freq = "FAULT", 0.0
            self.time_s = round(self.time_s + 0.01, 2)
            yield f"{self.time_s:.2f},{self.state},{self.freq:.2f},0.00,0.000"
            if self.selected:
                yield f"@{self.time_s:.3f},{self.target}"
            time.sleep(0.001)

    def _close(self) -> None:
        """閉じる資源はない."""


class FakeMotor(Source):
    """仮想モータの窓口の代わり. ``silent`` にすると、変更に返事をしない."""

    simulation = True

    def __init__(self) -> None:
        """起動したときの値で作る."""
        super().__init__()
        self.values = {"load_nm": 0.0, "noise_a": 0.0}
        self.sent: list[str] = []
        self.silent = False
        self.replies: queue.Queue[str] = queue.Queue()

    def start(self) -> None:
        """開く資源はない."""

    @property
    def can_send(self) -> bool:
        """止めるまで送れる."""
        return not self.stopping

    def send(self, line: str) -> None:
        """条件を変えて返事をする."""
        if self.stopping:
            raise ConnectionError("closed")
        if line == "params":
            for name, value in self.values.items():
                self.replies.put(f"# param {name} {value} 0 30 N·m any")
            self.replies.put("# end params")
            return
        self.sent.append(line)
        if not self.silent:
            _, name, value, *_ = line.split()
            self.values[name] = float(value)
            self.replies.put(f"# ok set {name} {value} {len(self.sent)}")

    def lines(self) -> Iterator[str]:
        """止めるまで、返事を返す."""
        while not self.stopping:
            try:
                yield self.replies.get(timeout=0.01)
            except queue.Empty:
                continue

    def _close(self) -> None:
        """閉じる資源はない."""


class FakeSim(FakeBoard):
    """シミュレータの代わり: 波形と同じ接続で、設定値を変える.

    抵抗は、インダクタンスの 100 倍までしか受け付けない（sim_inv の V/f 制御と同じ）。
    """

    simulation = True

    def __init__(self) -> None:
        """起動したときの値で作る."""
        super().__init__()
        self.values = {"motor_r_ohm": 20.0, "motor_l_h": 0.5, "oc_threshold_a": 15.0}
        self.stubborn = False  #: True なら、設定値の変更をすべて断る

    def send(self, line: str) -> None:
        """設定値の指令に返事をし、ほかは評価ボードの代わりと同じに扱う."""
        super().send(line)
        match line.split():
            case ["params"]:
                for name, value in self.values.items():
                    when = "stop" if name == "oc_threshold_a" else "any"
                    self.replies.put(f"# param {name} {value:g} 0.1 1000 X {when}")
                self.replies.put("# end params")
            case ["set", name, text]:
                new = {**self.values, name: float(text)}
                if self.stubborn or new["motor_r_ohm"] > 100 * new["motor_l_h"]:
                    self.replies.put(f"# error set {name} 範囲の外です")
                    return
                self.values = new
                self.replies.put(f"# ok set {name} {float(text):g} {self.time_s:.2f}")


@pytest.fixture
def sim() -> Iterator[tuple[FakeSim, Acquisition]]:
    """つないだシミュレータの代わり."""
    source = FakeSim()
    acq = Acquisition(source, SampleBuffer())
    acq.start()
    yield source, acq
    acq.stop()


@pytest.fixture
def board() -> Iterator[tuple[FakeBoard, Acquisition]]:
    """つないだ評価ボードの代わり."""
    source = FakeBoard()
    acq = Acquisition(source, SampleBuffer(), Acquisition(source.motor, SampleBuffer()))
    acq.start()
    yield source, acq
    acq.stop()


# UT-SCN-01 状態遷移図を読む
#
# - **目的**: 書いたとおりの段階・きっかけ・することになることを確認する。
# - **技法**: 同値分割（時間・値の条件・状態の条件・運転の指令・条件の変更・時間を決めた変更）
# - **手順**:
#   1. すべての書き方を含む図を読む
#   2. 置いてある例をすべて読む
# - **期待値**:
#   - 手順 1: 段階は出てくる順。注釈・向きの指定・空の行は読み飛ばす。変数は、波形にいつも出ている値と state を除いて 1 つずつ
#   - 手順 2: どれも検査を通る
# - **Verifies**: SPEC-TOOL-029
def test_reads_state_diagram():
    s = scenario(
        "direction LR",
        "%% 注釈",
        "",
        "[*] --> a : run 50, load_nm = 2",
        "a --> b : after 1.5 s / stop , reset",
        "a --> 不合格 : when oc_count > 2",
        "b --> 合格 : when state != FAULT / noise_a = 3 for 0.2 s",
        "b --> 不合格 : when oc_count < -1e-1",
    )
    assert s.stages == ("a", "b", "不合格", "合格")
    run, load_action = s.start.actions
    assert run.command == "run 50" and (load_action.name, load_action.value) == ("load_nm", 2.0)
    first, second = s.exits("a")
    assert first.after_s == 1.5 and [x.command for x in first.actions] == ["stop", "reset"]
    assert second.when.holds(3.0) and not second.when.holds(2.0)
    assert not second.when.holds(None) and not second.when.holds(float("nan"))
    noise = s.exits("b")[0]
    assert noise.when.holds("RUN") and not noise.when.holds("FAULT")
    assert noise.actions[0].duration_s == 0.2 and noise.line == 8
    assert s.variables == ("oc_count",) and len(s.actions) == 5
    examples = sorted(EXAMPLES.glob("*.mmd"))
    assert len(examples) >= 2 and all(load(p).name == p.name for p in examples)


#: 1 か所だけ誤った図と、理由に入る文字
WRONG = [
    (["[*] --> a", "a -> 合格 : after 1 s"], "形ではありません"),
    (["[*] --> a", "note right of a"], "形ではありません"),
    (["[*] --> a", "a --> 合格"], "きっかけ"),
    (["[*] --> a", "a --> 合格 : after 1"], "きっかけ"),
    (["[*] --> a", "a --> 合格 : after 601 s"], "0〜600"),
    (["[*] --> a", "a --> 合格 : after 1 s /"], "することを"),
    (["[*] --> a", "a --> 合格 : when freq_hz >= x"], "数ではありません"),
    (["[*] --> a", "a --> 合格 : when state >= RUN"], "state == FAULT"),
    (["[*] --> a", "a --> 合格 : when state == IDLE"], "state == FAULT"),
    (["[*] --> a : go", "a --> 合格 : after 1 s"], "run <Hz>"),
    (["[*] --> a : run 50,", "a --> 合格 : after 1 s"], "（空）"),
    (["[*] --> a : run 500", "a --> 合格 : after 1 s"], "400"),
    (["[*] --> a : noise_a = 1 for 0 s", "a --> 合格 : after 1 s"], "0.001〜60"),
    (["[*] --> a : noise_a = 1 for 61 s", "a --> 合格 : after 1 s"], "0.001〜60"),
    (["a --> 合格 : after 1 s"], "今は 0 本"),
    (["[*] --> a", "[*] --> 合格", "a --> 合格 : after 1 s"], "今は 2 本"),
    (["[*] --> a", "a --> 合格 : after 1 s", "b --> 合格 : after 1 s"], "たどり着けません"),
    (["[*] --> a", "a --> b : after 1 s", "b --> a : after 1 s"], "終わり"),
    (["[*] --> a", "a --> [*]"], "終わりの矢印"),
    (["[*] --> a", "a --> 合格 : after 1 s", "合格 --> a : after 1 s"], "[*] にだけ"),
]


# UT-SCN-02 正しくない図を、理由を付けて断る
#
# - **目的**: 打ち間違えたシナリオを、途中まで実行しないことを確認する。
# - **技法**: エラー推測（書き方・範囲・始まりと終わり・つながり）、境界値分析（時間）
# - **手順**:
#   1. 1 か所だけ誤った図を、誤りの種類ごとに読む
# - **期待値**:
#   - すべて断り、理由に誤りの内容が入る
# - **Verifies**: SPEC-TOOL-029
@pytest.mark.parametrize(("arrows", "reason"), WRONG)
def test_rejects_wrong_diagram(arrows, reason):
    with pytest.raises(ScenarioError) as e:
        scenario(*arrows)
    assert reason in str(e.value)


# UT-SCN-09 誤りをまとめて出し、読めないファイルも断る
#
# - **目的**: 誤りを 1 つずつ直しながら何度も試さなくて済むことを確認する。
# - **技法**: エラー推測（複数の誤り・ないファイル・文字でないファイル）
# - **手順**:
#   1. 2 か所が誤った図を読む
#   2. ないファイルと、文字でないファイルを読む
# - **期待値**:
#   - 手順 1: 2 つとも、行の番号と一緒に出る
#   - 手順 2: 読み込めないと伝える
# - **Verifies**: SPEC-TOOL-029
def test_reports_all_problems(tmp_path):
    with pytest.raises(ScenarioError) as e:
        parse("graph TD\n[*] --> a\na --> b : soon")
    assert len(e.value.problems) == 2
    assert "1 行目" in e.value.problems[0] and "3 行目" in e.value.problems[1]
    with pytest.raises(ScenarioError, match="読み込めません"):
        load(tmp_path / "none.mmd")
    (tmp_path / "x.mmd").write_bytes(b"\xff\xfe\x00")
    with pytest.raises(ScenarioError, match="読み込めません"):
        load(tmp_path / "x.mmd")


# UT-SCN-03 段階を進めて合格にし、条件を元に戻す
#
# - **目的**: 描いた順に指令が送られ、終わった後に負荷が残らないことを確認する。
# - **技法**: 状態遷移テスト（加速 → 過負荷 → 合格）
# - **手順**:
#   1. 負荷を 1 N·m にしてから、50 Hz で負荷を 20 N·m にして FAULT を待つシナリオを実行する
# - **期待値**:
#   - 結果は合格。段階は 3 つで、時刻は増え続け、50 Hz になった行の時刻で過負荷に移る
#   - 仮想モータには、描いた変更の後に、始める前の値（負荷 1、ノイズ 0）を送る。最後に停止指令を送る
# - **Verifies**: SPEC-TOOL-030 SPEC-TOOL-031
def test_runs_to_pass_and_restores(board):
    source, acq = board
    source.motor.values["load_nm"] = 1.0
    runner = ScenarioRunner(parse(OVERLOAD), acq)
    assert runner.progress.stage == ""
    runner.start()
    runner.join(10.0)
    progress = runner.progress
    assert not runner.running and progress.outcome is Outcome.PASSED, progress.message
    assert [s.stage for s in progress.steps] == ["加速", "過負荷", "合格"]
    reached = next(s.time_s for s in acq.buffer.snapshot() if s.freq_hz == 50.0)
    assert progress.steps[1].time_s == reached < progress.steps[2].time_s
    assert source.motor.sent == [
        "set load_nm 20.0",
        "set noise_a 1.0 for 0.05",
        "set load_nm 1.0",
        "set noise_a 0.0",
    ]
    assert source.sent == ["run 50", "stop"]


# UT-SCN-04 時間で移り、先に書いた矢印を選ぶ
#
# - **目的**: 時間の数え方と、2 つのきっかけが同時に起きたときの選び方を確認する。
# - **技法**: 境界値分析（時間）、デシジョンテーブル（同時に成り立つ矢印）
# - **手順**:
#   1. 0.1 s 待って次へ移り、さらに 0.1 s で、合格と不合格の両方が成り立つシナリオを、書く順を替えて 2 回実行する
# - **期待値**:
#   - 移る時刻の差は 0.1 s。先に書いたほうの結果になる
# - **Verifies**: SPEC-TOOL-030
@pytest.mark.parametrize("order", [("合格", "不合格"), ("不合格", "合格")])
def test_first_arrow_wins(board, order):
    _, acq = board
    arrows = [f"b --> {stage} : after 0.1 s" for stage in order]
    runner = ScenarioRunner(scenario("[*] --> a", "a --> b : after 0.1 s", *arrows), acq)
    progress = runner.run()
    assert progress.outcome.value == progress.stage == order[0]
    start, middle, end = (s.time_s for s in progress.steps)
    assert middle - start == pytest.approx(0.1) and end - middle == pytest.approx(0.1)


# UT-SCN-05 始める前の検査で断ったら、何も変えない
#
# - **目的**: 実行できないシナリオで、モータが動き出さないことを確認する。
# - **技法**: 異常系（ない条件・範囲の外・ない変数・運転中・実機）
# - **手順**:
#   1. ない条件・範囲の外の値・ない変数をすべて含むシナリオを実行する
#   2. 運転中に、正しいシナリオを実行する
#   3. 仮想モータとの接続がない接続先で作る
# - **期待値**:
#   - 手順 1: 理由が 3 つ出る。運転の指令も、条件の変更も送らない
#   - 手順 2: 断る
#   - 手順 3: 作れない
# - **Verifies**: SPEC-TOOL-030 SPEC-TOOL-031
def test_refuses_before_start(board):
    source, acq = board
    wrong = scenario(
        "[*] --> a : run 50, speed = 1, load_nm = 31", "a --> 合格 : when unknown_a > 1"
    )
    progress = ScenarioRunner(wrong, acq).run()
    assert progress.outcome is Outcome.ERROR and not progress.steps
    assert [w in progress.message for w in ("speed", "0〜30", "unknown_a")] == [True] * 3
    assert source.sent == ["vars"] and not source.motor.sent

    source.send("run 10")
    time.sleep(0.1)
    progress = ScenarioRunner(parse(OVERLOAD), acq).run()
    assert progress.outcome is Outcome.ERROR and "STOP" in progress.message
    assert not source.motor.sent

    with pytest.raises(ScenarioError, match="仮想評価ボード"):
        ScenarioRunner(parse(OVERLOAD), Acquisition(FakeBoard(), SampleBuffer()))


# UT-SCN-06 接続先の変数を条件に使う
#
# - **目的**: いつも出ている 3 つの値のほかも、条件に使えることを確認する。
# - **技法**: 状態遷移テスト、境界値分析（選べる数）
# - **手順**:
#   1. target_hz が 30 以上になったら合格にするシナリオを実行する
#   2. 選べる数が 0 の接続先で、同じシナリオを実行する
# - **期待値**:
#   - 手順 1: 変数を選ぶ指令を送り、合格になる
#   - 手順 2: 数の上限を伝えて断る
# - **Verifies**: SPEC-TOOL-030
def test_uses_variable_of_board(board, monkeypatch):
    source, acq = board
    arrows = ("[*] --> a : run 30", "a --> 合格 : when target_hz >= 30", "a --> 不合格 : after 1 s")
    progress = ScenarioRunner(scenario(*arrows), acq).run()
    assert progress.outcome is Outcome.PASSED, progress.message
    assert source.sent == ["vars", "watch target_hz", "run 30", "stop"]

    monkeypatch.setattr(type(acq.variables), "limit", property(lambda _: 0))
    time.sleep(0.1)
    progress = ScenarioRunner(scenario(*arrows), acq).run()
    assert progress.outcome is Outcome.ERROR and "0 個まで" in progress.message


# UT-SCN-07 異常のときは合格にせず、できるだけ元に戻す
#
# - **目的**: 外乱が起きていないのに合格になることと、モータが回り続けることがないのを確認する。
# - **技法**: 異常系（返事なし・終わらない段階・中止・リセット・切断）
# - **手順**:
#   1. 変更に返事をしない仮想モータで、すぐ合格に移るシナリオを実行する
#   2. 終わらない段階で、時間の上限を超える
#   3. 実行中に中止する
#   4. 実行中に、評価ボードの時刻が戻る
#   5. 実行中に、仮想モータとの接続が切れる。次に、評価ボードとの接続も切れる
# - **期待値**:
#   - 手順 1: 実行できない（変えられなかった条件の名前が出る）
#   - 手順 2: 不合格。手順 3: 中止。手順 4: 実行できない
#   - 手順 1〜4: 停止指令と、始める前の値を送る
#   - 手順 5: 実行できない。元に戻せなかったことを伝える。評価ボードには停止指令を送る
# - **Verifies**: SPEC-TOOL-030 SPEC-TOOL-031
def test_failure_is_not_passed(board, monkeypatch):
    source, acq = board
    monkeypatch.setattr(scenario_run, "REPLY_TIMEOUT_S", 0.5)
    endless = scenario("[*] --> a : run 50, load_nm = 2", "a --> 合格 : when freq_hz > 60")

    def restored() -> bool:
        return source.sent[-1] == "stop" and source.motor.sent[-1] == "set load_nm 0.0"

    source.motor.silent = True
    quick = scenario("[*] --> a : load_nm = 2", "a --> 合格 : after 0 s")
    progress = ScenarioRunner(quick, acq).run()
    assert progress.outcome is Outcome.ERROR and "load_nm を変えられません" in progress.message
    assert restored()
    source.motor.silent = False
    source.motor.values["load_nm"] = 0.0

    monkeypatch.setattr(scenario_run, "STAGE_TIMEOUT_S", 0.2)
    progress = ScenarioRunner(endless, acq).run()
    assert progress.outcome is Outcome.FAILED and "終わりません" in progress.message and restored()
    monkeypatch.undo()

    def started() -> ScenarioRunner:
        time.sleep(0.1)
        runner = ScenarioRunner(endless, acq)
        runner.start()
        limit = time.monotonic() + 5.0
        while runner.progress.stage != "a" and time.monotonic() < limit:
            time.sleep(0.005)
        assert runner.progress.stage == "a", runner.progress.message
        return runner

    runner = started()
    runner.abort()
    assert runner.progress.outcome is Outcome.ABORTED and restored()

    runner = started()
    time.sleep(0.05)
    source.time_s = 0.0
    runner.join(5.0)
    assert runner.progress.outcome is Outcome.ERROR and restored()
    assert "リセット" in runner.progress.message

    runner = started()
    acq.motor.stop()
    runner.join(5.0)
    assert runner.progress.outcome is Outcome.ERROR and source.sent[-1] == "stop"
    assert "仮想モータとの接続が切れました" in runner.progress.message
    assert "元に戻せませんでした" in runner.progress.message


# UT-SCN-10 評価ボードとの接続が切れたら、実行をやめる
#
# - **目的**: 波形が届かないまま待ち続けないことを確認する。
# - **技法**: 異常系（実行中の切断）
# - **手順**:
#   1. 終わらないシナリオを実行し、評価ボードとの接続を切る
# - **期待値**:
#   - 実行できない結果になり、接続が切れたと伝える
# - **Verifies**: SPEC-TOOL-030 SPEC-TOOL-031
def test_board_disconnection_is_error(board):
    source, acq = board
    runner = ScenarioRunner(scenario("[*] --> a", "a --> 合格 : when freq_hz > 60"), acq)
    runner.start()
    time.sleep(0.1)
    acq.source.stop()
    runner.join(5.0)
    assert runner.progress.outcome is Outcome.ERROR
    assert "評価ボードとの接続が切れました" in runner.progress.message


# UT-SCN-08 画面を開かずに実行し、終了コードで合否を返す
#
# - **目的**: 自動テストから合否を判断できることを確認する。
# - **技法**: デシジョンテーブル（合格・不合格・つながらない・書き方の誤り・実機）
# - **手順**:
#   1. --virtual-board --headless --scenario で、合格になるシナリオと、不合格になるシナリオを実行する
#   2. つながらない接続先で実行する
#   3. 書き方の誤ったシナリオと、--serial で起動する
# - **期待値**:
#   - 手順 1: 終了コードは 0 と 1。段階の時刻と名前、結果が出る
#   - 手順 2: 1
#   - 手順 3: どれも 2 で、つながずに終わる
# - **Verifies**: SPEC-TOOL-031 SPEC-TOOL-032
def test_headless_scenario_returns_result(tmp_path, monkeypatch, capsys):
    def connect(monkeypatch) -> None:
        source = FakeBoard()
        monkeypatch.setattr("waveform_viewer.__main__.make_source", lambda _: source)
        motor = Acquisition(source.motor, SampleBuffer())
        monkeypatch.setattr("waveform_viewer.__main__.make_motor", lambda _: motor)

    path = tmp_path / "s.mmd"
    path.write_text(OVERLOAD, encoding="utf-8")
    options = ["--virtual-board", "--headless", "--scenario", str(path)]
    connect(monkeypatch)
    assert main(options) == 0
    out = capsys.readouterr().out
    assert "過負荷（when freq_hz >= 50" in out and "結果: 合格" in out

    connect(monkeypatch)
    path.write_text(OVERLOAD.replace("load_nm = 20", "load_nm = 5"), encoding="utf-8")
    assert main(options) == 1
    assert "結果: 不合格" in capsys.readouterr().out

    def refuse(_: object) -> None:
        raise OSError("refused")

    monkeypatch.setattr(FakeBoard, "start", refuse)
    connect(monkeypatch)
    assert main(options) == 1 and "refused" in capsys.readouterr().err

    with pytest.raises(SystemExit) as e:
        main(["--serial", "COM99", *options[1:]])
    assert e.value.code == 2
    path.write_text("graph TD", encoding="utf-8")
    with pytest.raises(SystemExit) as e:
        main(options)
    assert e.value.code == 2 and "1 行目" in capsys.readouterr().err


# UT-SCN-11 題名・接続先・表示・説明を読む
#
# - **目的**: テンプレートの一覧に出す内容と、波形に出す変数を、図と同じファイルに書けることを確認する。
# - **技法**: 同値分割（書いてある・書いてない）、エラー推測（ない接続先・名前でない文字）
# - **手順**:
#   1. 題名・接続先・表示と、始めの矢印の前と後に注釈を書いた図を読む
#   2. 何も書いていない図を読む
#   3. ない接続先と、空白を含む変数の名前を書いた図を読む
# - **期待値**:
#   - 手順 1: 書いたとおりに読む。表示の変数は、条件に使う変数の後に並び、重ならない。説明は、始めの矢印の前の注釈だけ
#   - 手順 2: 題名・接続先・表示・説明は空
#   - 手順 3: 2 つとも、行の番号と理由を付けて断る
# - **Verifies**: SPEC-TOOL-051
def test_reads_notes():
    s = scenario(
        "%% 題名: 応答を見る",
        "%% 接続先: vf, board",
        "%% 表示: oc_count, target_hz, freq_hz",
        "%% 説明の 1 行目",
        "%% 2 行目",
        "[*] --> a",
        "%% 途中の注釈",
        "a --> 合格 : when target_hz > 1",
    )
    assert (s.title, s.targets) == ("応答を見る", ("vf", "board"))
    assert s.note == "説明の 1 行目\n2 行目"
    assert s.variables == ("target_hz", "oc_count")
    plain = scenario("[*] --> a", "a --> 合格 : after 1 s")
    assert (plain.title, plain.targets, plain.shown, plain.note) == ("", (), (), "")
    with pytest.raises(ScenarioError) as e:
        scenario("%% 接続先: uart", "%% 表示: a b", "[*] --> a", "a --> 合格 : after 1 s")
    assert "2 行目" in e.value.problems[0] and "uart" in e.value.problems[0]
    assert "3 行目" in e.value.problems[1]


# UT-SCN-12 シミュレータで実行し、設定値を元に戻す
#
# - **目的**: 評価ボードがなくても試せることと、終わった後に設定値が残らないことを確認する。
# - **技法**: 状態遷移テスト、異常系（保護の値・時間を決めた変更・違う接続先・標準シナリオ・戻せない）
# - **手順**:
#   1. インダクタンスを 2 H、抵抗を 200 Ω に変えて合格になるシナリオを実行する（戻す順によっては、1 回目が断られる）
#   2. 過電流しきい値の変更と、時間を決めた変更を含むシナリオを実行する
#   3. ベクトル制御用のシナリオを実行する
#   4. 標準シナリオで動いているシミュレータで実行する
#   5. 実行中に、設定値の変更を断るようになる
# - **期待値**:
#   - 手順 1: 合格。停止指令を送り、2 つの設定値は 0.5 H と 20 Ω に戻る
#   - 手順 2〜4: 理由を出して断り、運転の指令も、設定値の変更も送らない
#   - 手順 5: 実行できない結果になり、元に戻せなかったことを伝える
# - **Verifies**: SPEC-TOOL-050
def test_runs_on_simulator(sim, monkeypatch):
    source, acq = sim
    assert target_of(acq) is None  # 設定値の一覧が届く前
    change = scenario(
        "%% 接続先: vf",
        "[*] --> a : motor_l_h = 2, motor_r_ohm = 200, run 50",
        "a --> 合格 : when freq_hz >= 50",
    )
    standard = dict(source.values)
    progress = ScenarioRunner(change, acq).run()
    assert progress.outcome is Outcome.PASSED, progress.message
    assert target_of(acq) == "vf" and source.values == standard
    assert "set motor_r_ohm 200.0" in source.sent and "stop" in source.sent

    def refused(*arrows: str) -> str:
        source.sent.clear()
        time.sleep(0.05)
        progress = ScenarioRunner(scenario(*arrows), acq).run()
        assert progress.outcome is Outcome.ERROR and not progress.steps
        assert not [x for x in source.sent if x.startswith(("run", "set"))]
        return progress.message

    end = "a --> 合格 : after 1 s"
    text = refused("[*] --> a : oc_threshold_a = 10, motor_r_ohm = 9 for 1 s, run 5", end)
    assert "変えられません: oc_threshold_a" in text and "for は" in text
    assert "--control vector" in refused("%% 接続先: vector", "[*] --> a : run 5", end)
    source.scripted = True
    assert "--manual" in refused("[*] --> a : run 5", end)
    source.scripted = False

    monkeypatch.setattr(scenario_run, "REPLY_TIMEOUT_S", 0.5)
    runner = ScenarioRunner(
        scenario("[*] --> a : motor_r_ohm = 9", "a --> 合格 : when freq_hz > 60"), acq
    )
    runner.start()
    limit = time.monotonic() + 5.0
    while source.values["motor_r_ohm"] != 9.0 and time.monotonic() < limit:
        time.sleep(0.005)
    time.sleep(0.05)
    source.stubborn = True
    runner.abort(5.0)
    assert runner.progress.outcome is Outcome.ERROR
    assert "元に戻せませんでした" in runner.progress.message


# UT-SCN-13 テンプレートを並べ、名前で開く
#
# - **目的**: 置いてあるテンプレートが、どれも一覧に出せることと、誤ったファイルを足してもツールが動くことを確認する。
# - **技法**: 同値分割（名前・ファイル）、エラー推測（書き方の誤り）
# - **手順**:
#   1. 置いてあるテンプレートをすべて読む
#   2. 名前・ファイルの場所・どちらでもない文字から、ファイルを探す
#   3. --sim と --scenario で、取得元を作る。--scenario なしでも作る
#   4. 書き方の誤ったファイルだけを置いたフォルダを読む
# - **期待値**:
#   - 手順 1: どれも題名・接続先・説明があり、3 種類の接続先のすべてに 2 つ以上ある。題名は重ならない
#   - 手順 2: 名前はテンプレートの場所になり、ほかはそのまま返る
#   - 手順 3: --scenario があれば --manual で起動し、標準シナリオと重ならない。なければ、標準シナリオで動く
#   - 手順 4: どの接続先の一覧にも、誤りがあると分かる名前で出る
# - **Verifies**: SPEC-TOOL-050 SPEC-TOOL-051
def test_lists_templates(tmp_path, monkeypatch):
    found = templates.templates()
    assert all(t.targets and t.note and t.title != t.name for t in found)
    assert len({t.title for t in found}) == len(found)
    for target in TARGETS:
        assert len([t for t in found if target in t.targets]) >= 2

    path = templates.find("step_response")
    assert path.is_file() and path.name == "step_response.mmd"
    assert templates.find(str(path)) == path and templates.find("none") == Path("none")

    options = ["--sim", "sim_inv"]
    source = make_source(build_parser().parse_args([*options, "--scenario", "x"]))
    assert "--manual" in source._command and not source.scripted
    source = make_source(build_parser().parse_args(options))
    assert "--manual" not in source._command and source.scripted

    (tmp_path / "broken.mmd").write_text("graph TD", encoding="utf-8")
    monkeypatch.setattr(templates, "folder", lambda: tmp_path)
    (broken,) = templates.templates.__wrapped__()
    assert "誤り" in broken.title and broken.targets == tuple(TARGETS)
