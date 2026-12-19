"""行からサンプルへの変換（samples）のコンポーネントテスト（UT-SMP-01〜07）."""

from waveform_viewer.samples import CSV_HEADER, LineSplitter, Sample, parse_line


# UT-SMP-01 シミュレータの CSV 行をサンプルに変換する
#
# - **目的**: SPEC-SIM-003 の形式の行から、時刻・状態・周波数・電圧・電流を読み取れることを確認する。
# - **技法**: 同値分割（正しい行）
# - **手順**:
#   1. "1.52,FAULT,0.00,0.00,15.700\n" を変換する
# - **期待値**:
#   - Sample(1.52, "FAULT", 0.0, 0.0, 15.7)
# - **Verifies**: SPEC-TOOL-007
def test_parses_simulator_csv_line():
    assert parse_line("1.52,FAULT,0.00,0.00,15.700\n") == Sample(1.52, "FAULT", 0.0, 0.0, 15.7)


# UT-SMP-02 bytes の行と CRLF の行も変換する
#
# - **目的**: UART・UDP から届くバイト列や、Windows の改行でも変換できることを確認する。
# - **技法**: 同値分割（bytes / CRLF）
# - **手順**:
#   1. b"0.10,RUN,0.50,2.00,0.000\r\n" を変換する
# - **期待値**:
#   - Sample(0.1, "RUN", 0.5, 2.0, 0.0)
# - **Verifies**: SPEC-TOOL-007
def test_parses_bytes_and_crlf():
    assert parse_line(b"0.10,RUN,0.50,2.00,0.000\r\n") == Sample(0.1, "RUN", 0.5, 2.0, 0.0)


# UT-SMP-03 ヘッダ行・形式の違う行・途中で切れた行は捨てる
#
# - **目的**: 壊れた行を受け取っても例外にならず、捨てて表示を続けられることを確認する。
# - **技法**: 同値分割（不正な行）
# - **手順**:
#   1. ヘッダ行、空行、項目の足りない行（途中で切れた行）、項目の多い行、不明な状態、数値でない値、
#      無限大、UTF-8 でないバイト列を変換する
# - **期待値**:
#   - すべて None
# - **Verifies**: SPEC-TOOL-007
def test_rejects_header_and_broken_lines():
    broken = [
        CSV_HEADER,
        "",
        "1.52,FAULT,0.00,0.0",
        "1.52,FAULT,0.00,0.00,15.700,9",
        "1.52,IDLE,0.00,0.00,15.700",
        "1.52,RUN,abc,0.00,15.700",
        "1.52,RUN,inf,0.00,15.700",
        b"\xff\xfe,RUN,0,0,0",
    ]
    assert [parse_line(x) for x in broken] == [None] * len(broken)


# UT-SMP-08 ベクトル制御の CSV は、始めの 5 列を読む
#
# - **目的**: ベクトル制御のシミュレータでも、今までの 3 段のグラフが出ることを確認する。
# - **技法**: 同値分割（8 列・列の不足・後ろの列が数でない）
# - **手順**:
#   1. 8 列の行、7 列の行（途中で切れた行）、8 列目が数でない行を変換する
# - **期待値**:
#   - 8 列の行は Sample(1.0, "RUN", 30.0, 42.5, 3.1)、ほかは None
# - **Verifies**: SPEC-TOOL-007 SPEC-TOOL-021
def test_parses_vector_control_row():
    line = "1.00,RUN,30.00,42.50,3.100,29.95,0.012,3.099"
    assert parse_line(line) == Sample(1.0, "RUN", 30.0, 42.5, 3.1)
    assert parse_line(line.rsplit(",", 1)[0]) is None
    assert parse_line(line + "x") is None


# UT-SMP-04 サンプルはシミュレータと同じ書式の CSV に戻せる
#
# - **目的**: 記録（REQ-TOOL-04）で、シミュレータと同じ CSV 形式に保存できることを確認する。
# - **技法**: 往復変換
# - **手順**:
#   1. "1.09,RUN,50.00,200.00,9.750" を変換し、to_csv で戻す
# - **期待値**:
#   - 元の行と一致する
# - **Verifies**: SPEC-TOOL-007
def test_sample_round_trips_to_csv():
    line = "1.09,RUN,50.00,200.00,9.750"
    sample = parse_line(line)
    assert sample is not None
    assert sample.to_csv() == line


# UT-SMP-05 断片に分かれて届いた行を組み立てる
#
# - **目的**: UART・UDP で行の途中で受信が区切られても、行を正しく組み立てられることを確認する。
# - **技法**: 同値分割（行の途中・複数行をまたぐ断片）
# - **手順**:
#   1. b"0.00,STOP,0.00,0" を与える
#   2. b".00,0.000\r\n0.01,STOP" を与える
#   3. b",0.00,0.00,0.000\n" を与える
# - **期待値**:
#   - 手順 1: 行なし
#   - 手順 2: "0.00,STOP,0.00,0.00,0.000"
#   - 手順 3: "0.01,STOP,0.00,0.00,0.000"
# - **Verifies**: SPEC-TOOL-007
def test_line_splitter_joins_fragments():
    sp = LineSplitter()
    assert sp.feed(b"0.00,STOP,0.00,0") == []
    assert sp.feed(b".00,0.000\r\n0.01,STOP") == ["0.00,STOP,0.00,0.00,0.000"]
    assert sp.feed(b",0.00,0.00,0.000\n") == ["0.01,STOP,0.00,0.00,0.000"]


# UT-SMP-06 改行が来ないまま長すぎる断片は捨てる
#
# - **目的**: ノイズなどで改行が届かなくても、組み立て途中のデータが際限なく増えないことを確認する。
# - **技法**: 境界値（最大長 16 byte）
# - **手順**:
#   1. 最大長 16 byte で作り、改行なしの 17 byte を与える
#   2. 続けて b"1.00,RUN,1,1,1\n" を与える
# - **期待値**:
#   - 手順 1: 行なし、捨てた数 = 1
#   - 手順 2: "1.00,RUN,1,1,1"（捨てた断片とつながらない）
# - **Verifies**: SPEC-TOOL-007
def test_line_splitter_discards_overlong_fragment():
    sp = LineSplitter(max_line=16)
    assert sp.feed(b"x" * 17) == []
    assert sp.discarded == 1
    assert sp.feed(b"1.00,RUN,1,1,1\n") == ["1.00,RUN,1,1,1"]


# UT-SMP-07 UTF-8 でない断片は置換文字にして渡し、変換で捨てる
#
# - **目的**: 文字化けした受信データでも組み立てが止まらないことを確認する。
# - **技法**: 異常系
# - **手順**:
#   1. b"\xff,RUN,1,1,1\n" を与え、得た行を変換する
# - **期待値**:
#   - 行は 1 つ得られ、変換結果は None
# - **Verifies**: SPEC-TOOL-007
def test_line_splitter_passes_undecodable_bytes_to_parser():
    lines = LineSplitter().feed(b"\xff,RUN,1,1,1\n")
    assert len(lines) == 1
    assert parse_line(lines[0]) is None
