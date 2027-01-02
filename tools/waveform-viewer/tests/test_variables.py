"""変数の一覧と波形（variables）のコンポーネントテスト（UT-VAR-01〜07）."""

from __future__ import annotations

import math

from test_acquisition import ListSource, row

from waveform_viewer import commands
from waveform_viewer.acquisition import Acquisition, AcquisitionStats
from waveform_viewer.buffer import SampleBuffer
from waveform_viewer.variables import Kind, Variable, VariableStore, save_traces


def selected(names: str, capacity: int = 100) -> VariableStore:
    """変数を選んだ後の状態を作る."""
    store = VariableStore(capacity)
    assert store.feed(f"# ok watch {names}")
    return store


# UT-VAR-01 変数の一覧と、選択の結果を読む
#
# - **目的**: 一覧が最後の行まで届いてから使われ、断られた理由が残ることを確認する。
# - **技法**: 状態遷移テスト（途中・完了・拒否・成功）
# - **手順**:
#   1. "# end vars" の手前まで読ませ、次に "# end vars" を読ませる
#   2. 選択を断った返事、続けて受け付けた返事を読ませる
#   3. 指令を作る
# - **期待値**:
#   - 手順 1: 途中は空、最後に 2 件。単位 "-" は空になる
#   - 手順 2: 理由が残り、受け付けられると消える
#   - 手順 3: "vars"、"watch a,b"、"watch off"
# - **Verifies**: SPEC-TOOL-018
def test_reads_list_and_selection():
    store = VariableStore()
    assert store.feed("# var target_hz Hz") and store.feed("# var run_cmd -")
    assert store.variables == ()
    assert store.feed("# end vars")
    assert store.variables == (Variable("target_hz", "Hz"), Variable("run_cmd", ""))
    assert store.variables[0].label == "目標周波数" and Variable("x", "").label == "x"
    assert store.feed("# error watch この名前の変数はありません: x")
    assert store.error == "この名前の変数はありません: x" and store.selected == ()
    assert store.feed("# ok watch target_hz,run_cmd")
    assert store.error == "" and store.selected == ("target_hz", "run_cmd")
    assert commands.variables() == "vars"
    assert commands.watch(["a", "b"]) == "watch a,b" and commands.watch([]) == "watch off"


# UT-VAR-02 値の行を、選んだ変数の波形にする
#
# - **目的**: 時刻の範囲で切り出せ、壊れた行が混ざらないことを確認する。
# - **技法**: 境界値分析（範囲の両端）、同値分割（数でない・数の不足・余分・選択なし）
# - **手順**:
#   1. a と b を選び、0.00〜0.05 s の値を読ませ、0.01〜0.03 s を取り出す
#   2. 壊れた行と、ほかの行を読ませる
#   3. 4 行しか入らない入れ物に 6 行を読ませる
# - **期待値**:
#   - 手順 1: 0.01・0.02・0.03 s の 3 行。範囲に何もなければ 0 行
#   - 手順 2: どれも False で、行は増えない
#   - 手順 3: 新しい 4 行が残る
# - **Verifies**: SPEC-TOOL-018 SPEC-TOOL-019
def test_rows_become_traces():
    store = selected("a,b")
    for k in range(6):
        assert store.feed(f"@0.0{k},{k}.0,{-k}.5")
    part = store.traces(0.01, 0.03)
    assert part.names == ("a", "b")
    assert list(part.time_s) == [0.01, 0.02, 0.03]
    assert list(part.column("a")) == [1, 2, 3] and list(part.column("b")) == [-1.5, -2.5, -3.5]
    assert len(store.traces(1.0, 2.0).time_s) == 0
    for line in ("@0.06,1", "@0.06,1,2,3", "@0.06,x,2", "@", "# hello world", "0.06,RUN,1,2,3"):
        assert not store.feed(line), line
    assert len(store.traces(0.0, 9.0).time_s) == 6
    assert not VariableStore().feed("@0.06")

    small = selected("a", capacity=4)
    for k in range(6):
        small.feed(f"@0.0{k},{k}")
    assert list(small.traces(0.0, 9.0).column("a")) == [2, 3, 4, 5]


# UT-VAR-03 選び直しても、続けて選んだ変数の波形は残る
#
# - **目的**: 変数を 1 つ足しただけで、見ていた波形が消えないことを確認する。
# - **技法**: 状態遷移テスト（足す・減らす・全部入れ替える）
# - **手順**:
#   1. a を選んで 1 行、b,a に選び直して 1 行を読ませ、CSV に保存する
#   2. 同じ選択をもう一度受け取る
#   3. c だけにする
# - **期待値**:
#   - 手順 1: a は 2 行とも値があり、b の 1 行目は NaN（CSV では空）
#   - 手順 2: 変わらない
#   - 手順 3: 0 行になる
# - **Verifies**: SPEC-TOOL-019 SPEC-TOOL-020
def test_reselect_keeps_history(tmp_path):
    store = selected("a")
    store.feed("@0.00,1")
    store.feed("# ok watch b,a")
    store.feed("@0.01,5,2")
    traces = store.traces(0.0, 1.0)
    assert list(traces.column("a")) == [1, 2]
    assert math.isnan(traces.column("b")[0]) and traces.column("b")[1] == 5
    path = tmp_path / "v.csv"
    assert save_traces(traces, path) == 2
    assert path.read_bytes() == b"time_s,b,a\n0.00,,1.0000\n0.01,5.0000,2.0000\n"
    store.feed("# ok watch b,a")
    assert len(store.traces(0.0, 1.0).time_s) == 2
    store.feed("# ok watch c")
    assert len(store.traces(0.0, 1.0).time_s) == 0


# UT-VAR-04 変数の行は、波形の件数に数えない
#
# - **目的**: 変数を選んでも「破棄」が増えず、途中で切れた行だけが数えられることを確認する。
# - **技法**: 同値分割（波形の行・変数の行・切れた行の混在）
# - **手順**:
#   1. 波形 2 行の間に、選択の返事・値の行・途中で切れた行を入れて取得する
# - **期待値**:
#   - 件数: received = 3、accepted = 2、rejected = 1。変数の波形は 1 行
# - **Verifies**: SPEC-TOOL-007 SPEC-TOOL-018
def test_rows_are_not_counted_as_samples():
    lines = [row(0), "# ok watch a,b", "@0.00,1,2", "@0.01,1", row(1)]
    acq = Acquisition(ListSource(lines), SampleBuffer())
    acq.start()
    acq.join(2.0)
    assert acq.stats() == AcquisitionStats(received=3, accepted=2, rejected=1, dropped=0)
    assert len(acq.variables.traces(0.0, 1.0).time_s) == 1
    acq.request_variables()  # 送れない取得元では何もしない


# UT-VAR-06 同時に選べる数は、接続先が返した数にする
#
# - **目的**: 通信の遅い接続先（評価ボード）で、送れる量を超えて選ばないことを確認する。
# - **技法**: 同値分割（数を返す・返さない・壊れた行・ツールの上限を超える）
# - **手順**:
#   1. "# max 4" のある一覧、ない一覧、"# max 99" のある一覧の順に読ませる
#   2. 一覧の途中で limit を調べる。数でない行も読ませる
# - **期待値**:
#   - 手順 1: 4、8、32（ツールが保持できる数）
#   - 手順 2: 一覧の最後の行まで、前の値のまま。数でない行は False
# - **Verifies**: SPEC-TOOL-022
def test_limit_comes_from_peer():
    store = VariableStore()
    assert store.limit == 8
    assert store.feed("# var freq_hz Hz") and store.feed("# max 4")
    assert store.limit == 8
    store.feed("# end vars")
    assert store.limit == 4
    assert not store.feed("# max many")
    store.feed("# end vars")
    assert store.limit == 8
    store.feed("# max 99")
    store.feed("# end vars")
    assert store.limit == 32


# UT-VAR-05 選べる間隔と、1 ms ごとの行
#
# - **目的**: 接続先が選べる間隔を返したときだけ選べ、1 ms ごとの時刻が保存した CSV でも区別できることを確認する。
# - **技法**: 状態遷移テスト（一覧 → 成功 → 拒否）、同値分割（間隔を返さない接続先・壊れた行）
# - **手順**:
#   1. 間隔 10 と 1 を含む一覧、1 を受け付けた返事、断った返事の順に読ませる
#   2. 0.010〜0.012 s の 3 行を読ませて保存する
#   3. 間隔のない一覧を読ませ直す。間隔が数でない行も読ませる
# - **期待値**:
#   - 手順 1: 選べる間隔は (10, 1)、今の間隔は 10 → 1 のまま。断った理由が残る
#   - 手順 2: 時刻は小数点以下 3 桁
#   - 手順 3: 選べる間隔は空になる。数でない行は False
#   - 指令は "period 1"
# - **Verifies**: SPEC-TOOL-020 SPEC-TOOL-021
def test_periods_and_millisecond_rows(tmp_path):
    store = VariableStore()
    for line in ("# var iq_a A", "# period 10", "# period 1", "# end vars"):
        assert store.feed(line)
    assert store.periods == (10, 1) and store.period_ms == 10
    assert store.feed("# ok period 1") and store.period_ms == 1
    assert store.feed("# error period 理由") and store.error == "理由" and store.period_ms == 1
    store.feed("# ok watch iq_a")
    for ms in (10, 11, 12):
        store.feed(f"@0.0{ms},{ms}")
    path = tmp_path / "v.csv"
    assert save_traces(store.traces(0.0, 1.0), path) == 3
    assert path.read_bytes() == b"time_s,iq_a\n0.010,10.0000\n0.011,11.0000\n0.012,12.0000\n"
    store.feed("# var a A")
    store.feed("# end vars")
    assert store.periods == ()
    assert not store.feed("# period fast") and not store.feed("# ok period fast")
    assert commands.period(1) == "period 1"


# UT-VAR-07 信号の種類を読み、32 個を同時に受け取る
#
# - **目的**: ディジタル・アナログ・変数を見分けられ、シミュレータのすべての信号を一度に観測できることを確認する。
# - **技法**: 同値分割（3 つの種類・種類なし・知らない種類）、境界値分析（同時に選べる数の上限の 32 個）
# - **手順**:
#   1. 3 つの種類、種類なし、知らない種類の変数を 1 つずつ読ませる
#   2. 32 個を選んだ返事と、32 個の値の行を読ませる
#   3. そのうち 1 個だけに選び直す
# - **期待値**:
#   - 手順 1: 種類が付き、種類なしは「変数」になる。知らない種類の行は False
#   - 手順 2: どの値も、選んだ順に読める
#   - 手順 3: 続けて選んだ変数の値は残る
# - **Verifies**: SPEC-TOOL-018 SPEC-TOOL-019
def test_reads_kinds_and_many_signals():
    store = VariableStore()
    for line in ("gate_on - digital", "iu_a A analog", "vq_v V variable", "old Hz"):
        assert store.feed(f"# var {line}")
    assert not store.feed("# var x A unknown")
    store.feed("# end vars")
    kinds = [v.kind for v in store.variables]
    assert kinds == [Kind.DIGITAL, Kind.ANALOG, Kind.VARIABLE, Kind.VARIABLE]
    assert store.variables[0] == Variable("gate_on", "", Kind.DIGITAL)

    names = [f"s{i}" for i in range(32)]
    store.feed("# ok watch " + ",".join(names))
    assert store.feed("@0.00," + ",".join(str(i) for i in range(32)))
    traces = store.traces(0.0, 1.0)
    assert [traces.column(n)[0] for n in names] == list(range(32))
    store.feed("# ok watch s31")
    assert list(store.traces(0.0, 1.0).column("s31")) == [31]
