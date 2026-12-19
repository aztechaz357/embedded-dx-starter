"""1 ms ごとの記録（captures）のコンポーネントテスト（UT-CPT-01〜03）."""

from __future__ import annotations

from test_acquisition import ListSource, row

from waveform_viewer import commands
from waveform_viewer.acquisition import Acquisition, AcquisitionStats
from waveform_viewer.buffer import SampleBuffer
from waveform_viewer.captures import CaptureStore

RECORD = ("# capture fault 1.002 2", "^1.001,15.20,4", "^1.002,-16.00,0", "# end capture")


# UT-CPT-01 記録を最後まで受け取ってから使う
#
# - **目的**: 受信の途中の記録を見せず、進み具合と結果を伝えることを確認する。
# - **技法**: 状態遷移テスト（対応・開始・途中・完了・拒否）
# - **手順**:
#   1. 対応の知らせと、始める指令を受け付けた返事を読ませる
#   2. 記録を 1 行ずつ読ませる
#   3. 断った返事と、やめる指令・今を記録する指令を受け付けた返事を読ませる
#   4. 指令を作る
# - **期待値**:
#   - 手順 1: 対応あり、記録中になる
#   - 手順 2: 終わりの行までは None で、進み具合が出る。終わると値がそろう
#   - 手順 3: 理由が出る。やめると記録中でなくなる。届いた記録は残る
#   - 手順 4: "capture on"
# - **Verifies**: SPEC-TOOL-023
def test_capture_is_used_after_last_row():
    store = CaptureStore()
    assert not store.supported and not store.enabled and store.message == ""
    assert store.feed("# capture 1") and store.supported
    assert store.feed("# ok capture on") and store.enabled
    for line in RECORD[:3]:
        assert store.feed(line)
        assert store.latest is None
    assert store.message == "受信中 2 / 2 行"
    assert store.feed(RECORD[3])
    capture = store.latest
    assert capture.by_fault and capture.trigger_s == 1.002
    assert list(capture.time_s) == [1.001, 1.002]
    assert list(capture.current_a) == [15.2, -16.0] and list(capture.oc_count) == [4, 0]
    assert store.message == "FAULT: 1.002 s（2 行）"

    assert store.feed("# error capture 前の記録を送り終わるまで待ってください")
    assert store.message == "前の記録を送り終わるまで待ってください"
    assert store.feed("# ok capture now") and "待っています" in store.message
    assert store.feed("# ok capture off") and not store.enabled
    assert store.latest is capture
    assert commands.capture("on") == "capture on"


# UT-CPT-02 途中で切れた記録と、壊れた行を使わない
#
# - **目的**: 行の抜けた記録を正しい波形と見間違えず、前の記録が残ることを確認する。
# - **技法**: エラー推測（行の不足・見出しなし・0 行・数でない値・値の数の違い）
# - **手順**:
#   1. 正しい記録を読ませてから、行が 1 つ足りない記録と、0 行の記録を読ませる
#   2. 見出しのない行と終わりの行、値の壊れた行と見出しを読ませる
# - **期待値**:
#   - 手順 1: 前の記録のまま。行が足りないと伝える
#   - 手順 2: 壊れた行は False で、記録は変わらない
# - **Verifies**: SPEC-TOOL-023
def test_broken_capture_is_not_used():
    store = CaptureStore()
    for line in RECORD:
        store.feed(line)
    first = store.latest
    for line in ("# capture now 2.000 2", "^2.000,1.00,0", "# end capture"):
        assert store.feed(line)
    assert store.latest is first and "1 / 2 行" in store.message
    assert store.feed("# capture now 2.000 0") and store.feed("# end capture")
    assert store.latest is first

    assert not store.feed("^1.0,2.0,0")  # 見出しの前
    assert store.feed("# end capture") and store.latest is first
    for line in ("# capture now x 2", "# capture now 1.0 2.5", "# capture 2", "# x", "1,2,3", ""):
        assert not store.feed(line), line
    assert store.feed("# capture now 1.000 2")
    for line in ("^1.0,2.0", "^1.0,x,0", "^1.0,2.0,0,0", "^"):
        assert not store.feed(line), line


# UT-CPT-03 波形の行に混ざった記録を、取得スレッドが分ける
#
# - **目的**: 記録の行が、波形の行として数えられたり、捨てた行に入ったりしないことを確認する。
# - **技法**: 同値分割（波形の行・記録の行）
# - **手順**:
#   1. 波形の行の間に、対応の知らせと記録の行を挟んで、最後まで取得する
# - **期待値**:
#   - 波形は 2 行で、捨てた行は 0。記録は 2 行
# - **Verifies**: SPEC-TOOL-023
def test_acquisition_separates_capture_rows():
    acq = Acquisition(ListSource([row(0), "# capture 1", *RECORD, row(1)]), SampleBuffer())
    acq.start()
    acq.join(5.0)
    assert acq.stats() == AcquisitionStats(received=2, accepted=2, rejected=0, dropped=0)
    assert acq.captures.supported and len(acq.captures.latest.time_s) == 2
