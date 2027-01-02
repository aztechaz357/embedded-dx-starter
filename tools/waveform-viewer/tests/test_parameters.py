"""設定値の一覧と変更の結果（parameters）のコンポーネントテスト（UT-PRM-01〜06）."""

from __future__ import annotations

import pytest

from waveform_viewer import commands
from waveform_viewer.acquisition import Acquisition, AcquisitionStats
from waveform_viewer.buffer import SampleBuffer
from waveform_viewer.parameters import MAX_CHANGES, Change, Parameter, ParameterStore, Result

#: sim_inv（C 版）の params の返事の例
REPLY = [
    "# param accel_rate_hz_s 50 1 200 Hz/s any",
    "# param oc_threshold_a 15 1 15 A stop",
    "# end params",
]


def loaded() -> ParameterStore:
    """一覧を受け取った後の状態を作る."""
    store = ParameterStore()
    for line in REPLY:
        assert store.feed(line)
    return store


# UT-PRM-01 一覧は、最後の行まで届いてから使う
#
# - **目的**: 届いている途中の一覧で、表の行が減ったり増えたりしないことを確認する。
# - **技法**: 状態遷移テスト（受信前・途中・完了・2 回目の途中）
# - **手順**:
#   1. "# end params" の手前まで読ませる
#   2. "# end params" を読ませる
#   3. 値の変わった 2 回目の一覧を、途中まで読ませる
# - **期待値**:
#   - 手順 1: 一覧は空
#   - 手順 2: 2 件が順に並び、名前・今の値・範囲・単位・STOP だけかどうかが合う
#   - 手順 3: 1 回目の一覧のまま
# - **Verifies**: SPEC-TOOL-015
def test_list_is_replaced_only_when_complete():
    store = ParameterStore()
    for line in REPLY[:-1]:
        assert store.feed(line)
    assert store.parameters == ()
    assert store.feed(REPLY[-1])
    expected = (
        Parameter("accel_rate_hz_s", 50, 1, 200, "Hz/s", False),
        Parameter("oc_threshold_a", 15, 1, 15, "A", True),
    )
    assert store.parameters == expected
    store.feed("# param accel_rate_hz_s 80 1 200 Hz/s any")
    assert store.parameters == expected
    assert [p.label for p in expected] == ["加減速レート", "過電流しきい値"]
    assert Parameter("new_one", 1, 0, 2, "V", False).label == "new_one"


# UT-PRM-02 変更の結果を、今の値と変更の記録に反映する
#
# - **目的**: 変えた値・時刻と、断られた理由が画面に出せることを確認する。
# - **技法**: 同値分割（成功・拒否・一覧を受け取る前の成功）
# - **手順**:
#   1. 一覧の後に、accel_rate_hz_s を 100 にした返事と、oc_threshold_a を断った返事を読ませる
#   2. 一覧のない状態で、成功の返事を読ませる
#   3. 変更を MAX_CHANGES + 1 回読ませる
# - **期待値**:
#   - 手順 1: 今の値は 100、最初の値は 50、変更の記録は 1.23 s の 50→100 だけ。理由は空白も含めてそのまま
#   - 手順 2: 変える前の値は None で、縦線の文字は "加減速レート →100"
#   - 手順 3: 新しい順に MAX_CHANGES 件だけ残る
# - **Verifies**: SPEC-TOOL-016 SPEC-TOOL-017
def test_results_update_value_and_history():
    store = loaded()
    assert store.result("accel_rate_hz_s") is None
    assert store.feed("# ok set accel_rate_hz_s 100 1.23")
    assert store.feed("# error set oc_threshold_a STOP のときだけ変えられます（今は RUN）")
    param = store.get("accel_rate_hz_s")
    assert param is not None and param.value == 100
    assert store.default("accel_rate_hz_s") == 50
    assert store.changes == (Change("accel_rate_hz_s", 1.23, 50, 100),)
    assert store.changes[0].text == "加減速レート 50→100"
    assert store.result("accel_rate_hz_s") == Result(True, "100 に変えました")
    assert store.result("oc_threshold_a") == Result(
        False, "STOP のときだけ変えられます（今は RUN）"
    )

    empty = ParameterStore()
    assert empty.feed("# ok set accel_rate_hz_s 100 1.23")
    assert empty.changes[0].text == "加減速レート →100"
    assert empty.get("accel_rate_hz_s") is None and empty.default("accel_rate_hz_s") is None

    for i in range(MAX_CHANGES + 1):
        store.feed(f"# ok set accel_rate_hz_s 100 {i + 2}")
    assert len(store.changes) == MAX_CHANGES
    assert store.changes[0].time_s == 3


# UT-PRM-03 設定値の返事でない行と、壊れた返事は読まない
#
# - **目的**: 波形の行やほかの通知を横取りせず、途中で切れた返事で値が変わらないことを確認する。
# - **技法**: 同値分割（波形の行・ほかの通知・数でない値・語の不足）
# - **手順**:
#   1. 一覧の後に、それぞれの行を読ませる
# - **期待値**:
#   - どれも False で、一覧と変更の記録は変わらない
# - **Verifies**: SPEC-TOOL-007 SPEC-TOOL-015
def test_ignores_other_lines():
    store = loaded()
    before = store.parameters
    for line in (
        "0.01,RUN,50.00,200.00,10.000",
        "",
        "# hello",
        "# reset by watchdog",
        "# param accel_rate_hz_s x 1 200 Hz/s any",
        "# param accel_rate_hz_s 50 1",
        "# ok set accel_rate_hz_s 1e 2",
        "# error params この指令に値はいりません",
    ):
        assert not store.feed(line), line
        assert store.parameters == before and store.changes == ()


# UT-PRM-04 入力した値を、送る前に調べて指令にする
#
# - **目的**: 誤った入力の理由をすぐに出し、正しい値だけを送ることを確認する。
# - **技法**: 境界値分析（範囲の両端とその外）と同値分割（数でない・NaN・空）
# - **手順**:
#   1. 1〜200 の設定値に "1"、"200"、"0.9"、"201"、"nan"、"inf"、"abc"、"" を渡す
#   2. 読めた値で指令を作る
# - **期待値**:
#   - 1 と 200 だけを受け付け、ほかは範囲か「数ではありません」の理由を出す
#   - 指令は "set accel_rate_hz_s 200.0"、一覧を頼む指令は "params"
# - **Verifies**: SPEC-TOOL-015 SPEC-TOOL-017
def test_checks_input_before_sending():
    param = loaded().parameters[0]
    assert param.parse("1") == 1
    assert param.parse("200") == 200
    for text in ("0.9", "201", "nan", "inf"):
        with pytest.raises(commands.CommandError, match="範囲は 1〜200 Hz/s です"):
            param.parse(text)
    for text in ("abc", ""):
        with pytest.raises(commands.CommandError, match="数ではありません"):
            param.parse(text)
    store = loaded()
    store.reject(param.name, "理由")
    assert store.result(param.name) == Result(False, "理由")
    assert commands.set_param(param.name, param.parse("200")) == "set accel_rate_hz_s 200.0"
    assert commands.params() == "params"


# UT-PRM-05 設定値の返事は、波形の件数に数えない
#
# - **目的**: 設定値を使っても、画面の「破棄」の件数が増えないことを確認する。
# - **技法**: 同値分割（波形の行・設定値の返事・ほかの通知の混在）
# - **手順**:
#   1. 波形 2 行の間に、一覧の返事と、読めない通知 1 行を入れて取得する
# - **期待値**:
#   - 件数: received = 3、accepted = 2、rejected = 1（読めない通知だけ）
#   - 一覧は 2 件
# - **Verifies**: SPEC-TOOL-007 SPEC-TOOL-015
def test_replies_are_not_counted_as_samples():
    from test_acquisition import ListSource, row

    acq = Acquisition(ListSource([row(0), *REPLY, "# hello", row(1)]), SampleBuffer())
    acq.start()
    acq.join(2.0)
    assert acq.stats() == AcquisitionStats(received=3, accepted=2, rejected=1, dropped=0)
    assert len(acq.parameters.parameters) == 2
    acq.request_parameters()  # 送れない取得元では何もしない


# UT-PRM-06 故障は、0 と 1 だけを受け付ける
#
# - **目的**: 0.5 のような意味のない値を、送る前に断ることを確認する。
# - **技法**: 同値分割（0・1・間の値・範囲の外）
# - **手順**:
#   1. 単位が "-" の設定値を読み、"0"、"1"、"0.5"、"2" を渡す
# - **期待値**:
#   - 単位は空になる。0 と 1 だけを受け付け、その意味を範囲の欄に出す
# - **Verifies**: SPEC-TOOL-035
def test_fault_accepts_only_zero_and_one():
    store = ParameterStore()
    store.feed("# param locked 0 0 1 - any")
    store.feed("# end params")
    param = store.get("locked")
    assert param.range_text == "0: 正常・1: 故障"
    assert param.unit == "" and param.parse("0") == 0 and param.parse("1") == 1
    for text in ("0.5", "2"):
        with pytest.raises(commands.CommandError):
            param.parse(text)


# UT-PRM-07 制御方式を切り替えると、標準の値と変更の記録を制御方式ごとに扱う
#
# - **目的**: 同じ名前の設定値（モータの抵抗など）を、別の制御方式の値に戻さないことを確認する。
# - **技法**: 状態遷移（V/f 制御 → ベクトル制御 → V/f 制御）
# - **手順**:
#   1. 制御方式のない一覧を読む
#   2. V/f 制御の一覧（モータの抵抗 20）を読み、抵抗を 10 に変える
#   3. ベクトル制御に切り替え、その一覧（抵抗 0.5）を読む
#   4. V/f 制御に戻し、一覧（抵抗 10）を読む
# - **期待値**:
#   - 手順 1: 制御方式は None
#   - 手順 3: 標準の値は 0.5 で、前の変更の結果は残らない。変更の文は「制御方式 V/f 制御→ベクトル制御」
#   - 手順 4: 標準の値は 20
# - **Verifies**: SPEC-TOOL-042
def test_defaults_are_kept_for_each_control_mode():
    store = ParameterStore()

    def read(mode: int, ohm: float) -> None:
        store.feed(f"# param control_mode {mode} 0 1 - stop")
        store.feed(f"# param motor_r_ohm {ohm} 0.1 50 Ω any")
        store.feed("# end params")

    store.feed("# param motor_r_ohm 20 0.1 50 Ω any")
    store.feed("# end params")
    assert store.control_mode is None
    read(0, 20)
    store.feed("# ok set motor_r_ohm 10 1.00")
    assert store.result("motor_r_ohm").ok
    store.feed("# ok set control_mode 1 2.00")
    read(1, 0.5)
    assert store.control_mode == 1 and store.default("motor_r_ohm") == 0.5
    assert store.result("motor_r_ohm") is None
    assert store.changes[-1].text == "制御方式 V/f 制御→ベクトル制御"
    store.feed("# ok set control_mode 0 3.00")
    read(0, 10)
    assert store.control_mode == 0 and store.default("motor_r_ohm") == 20
