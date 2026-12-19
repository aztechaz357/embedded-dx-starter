"""サンプルのリングバッファ（buffer）のコンポーネントテスト（UT-BUF-01〜05）."""

import threading

import pytest

from waveform_viewer.buffer import DEFAULT_CAPACITY, SampleBuffer
from waveform_viewer.samples import Sample


def make(i: int) -> Sample:
    """時刻 i × 10 ms のサンプルを作る（テスト用）."""
    return Sample(i * 0.01, "RUN", 50.0, 200.0, 10.0)


# UT-BUF-01 既定の容量は 600 s 分（60,000 サンプル）
#
# - **目的**: 100 Hz の受信で tool_buffer_length_s（600 s）分を保持できることを確認する。
# - **技法**: 仕様値の確認
# - **手順**:
#   1. 既定の容量でバッファを作る
# - **期待値**:
#   - capacity = 60,000
# - **Verifies**: SPEC-TOOL-008
def test_default_capacity_holds_600_seconds():
    assert DEFAULT_CAPACITY == 60_000
    assert SampleBuffer().capacity == 60_000


# UT-BUF-02 一杯になったら古い順に捨て、その件数を数える
#
# - **目的**: 容量を超えたときだけ古いサンプルを捨て、捨てた件数を画面に出せることを確認する。
# - **技法**: 境界値（容量 3 に 5 件）
# - **手順**:
#   1. 容量 3 のバッファに 0〜4 番のサンプルを追加する
# - **期待値**:
#   - 保持 = 2〜4 番（古い順）
#   - total = 5、dropped = 2
# - **Verifies**: SPEC-TOOL-008
def test_drops_oldest_when_full_and_counts():
    buf = SampleBuffer(capacity=3)
    for i in range(5):
        buf.append(make(i))
    assert buf.snapshot() == [make(2), make(3), make(4)]
    assert (len(buf), buf.total, buf.dropped) == (3, 5, 2)


# UT-BUF-03 新しい方から指定した件数だけ写しを返す
#
# - **目的**: 描画で表示幅の分だけ取り出せ、写しはその後の追加の影響を受けないことを確認する。
# - **技法**: 境界値（0 件・全件超え）
# - **手順**:
#   1. 5 件追加し、last_n = 2、0、10 で写しを取る
#   2. 写しを取った後に 1 件追加する
# - **期待値**:
#   - last_n = 2 → 3・4 番、0 → 空、10 → 全 5 件
#   - 手順 2 の後も、取った写しは変わらない
# - **Verifies**: SPEC-TOOL-008
def test_snapshot_returns_independent_copy():
    buf = SampleBuffer(capacity=10)
    for i in range(5):
        buf.append(make(i))
    last2 = buf.snapshot(2)
    assert last2 == [make(3), make(4)]
    assert buf.snapshot(0) == []
    assert len(buf.snapshot(10)) == 5
    buf.append(make(5))
    assert last2 == [make(3), make(4)]


# UT-BUF-04 書き込みと読み出しを別スレッドで同時に行っても取りこぼさない
#
# - **目的**: 取得スレッドの書き込み中に描画スレッドが読み出しても、サンプルが欠けたり順序が崩れたりしないことを確認する。
# - **技法**: 並行性テスト
# - **手順**:
#   1. 書き込みスレッドで 20,000 件を追加する間、読み出しスレッドで写しを取り続ける
# - **期待値**:
#   - total = 20,000、dropped = 0
#   - 最後の写しは 0〜19,999 番が順に並ぶ
#   - 途中の写しも、時刻が単調増加している
# - **Verifies**: SPEC-TOOL-008
def test_concurrent_append_and_snapshot_lose_nothing():
    n = 20_000
    buf = SampleBuffer(capacity=n)
    done = threading.Event()
    ordered = True

    def reader() -> None:
        nonlocal ordered
        while not done.is_set():
            snap = buf.snapshot()
            if any(a.time_s >= b.time_s for a, b in zip(snap, snap[1:], strict=False)):
                ordered = False

    t = threading.Thread(target=reader)
    t.start()
    for i in range(n):
        buf.append(make(i))
    done.set()
    t.join()
    assert (buf.total, buf.dropped) == (n, 0)
    assert buf.snapshot() == [make(i) for i in range(n)]
    assert ordered


# UT-BUF-05 容量 0 は作れず、clear で件数も消える
#
# - **目的**: 誤った容量を早く検出し、再生の前などにバッファを空にできることを確認する。
# - **技法**: 異常系・状態のリセット
# - **手順**:
#   1. 容量 0 で作る
#   2. 容量 1 に 2 件追加してから clear する
# - **期待値**:
#   - 手順 1: ValueError
#   - 手順 2: 保持 0 件、total = 0、dropped = 0
# - **Verifies**: SPEC-TOOL-008
def test_rejects_zero_capacity_and_clear_resets_counts():
    with pytest.raises(ValueError):
        SampleBuffer(capacity=0)
    buf = SampleBuffer(capacity=1)
    buf.append(make(0))
    buf.append(make(1))
    buf.clear()
    assert (len(buf), buf.total, buf.dropped) == (0, 0, 0)
