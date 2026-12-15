"""記録と再生（recording）のテスト（UT-REC-01〜06、ST-TOOL-03）."""

from __future__ import annotations

import subprocess
import time
from pathlib import Path

import pytest
from test_display import scenario

from waveform_viewer.__main__ import build_parser, main, make_source
from waveform_viewer.acquisition import Acquisition, AcquisitionStats
from waveform_viewer.buffer import SampleBuffer
from waveform_viewer.recording import FileSource, save_csv
from waveform_viewer.samples import CSV_HEADER, Sample

#: sim_inv と同じ書式の CSV（形式の違う行を 1 行含む）
SIM_TEXT = (
    CSV_HEADER + "\n"
    "0.00,STOP,0.00,0.00,0.000\n"
    "0.01,STOP,0.00,0.00,0.000\n"
    "0.02,RUN,0.40,4.62,0.231\n"
    "0.03,RUN,0.80,9.24,-0.104\n"
    "0.04,FAULT,0.00,0.00,15.250\n"
)


def replay(path: Path, speed: float = 0.0) -> Acquisition:
    """記録を最後まで再生し、終わった取得スレッドを返す."""
    acq = Acquisition(FileSource(path, speed), SampleBuffer())
    acq.start()
    acq.join(10.0)
    assert not acq.running
    return acq


# UT-REC-01 保存した CSV を読み込むと同じサンプルに戻る
#
# - **目的**: 表示中のデータを SPEC-SIM-003 の CSV 形式で保存し、読み込んで元どおりに再生できることを確認する。
# - **技法**: 往復（保存 → 読み込み）
# - **手順**:
#   1. 標準シナリオに似た 301 件（STOP・RUN・FAULT を含む）を保存する
#   2. 保存したファイルを一括（速さ 0）で再生する
# - **期待値**:
#   - 手順 1: 戻り値は 301。1 行目はヘッダ、改行は LF、行は 302 行
#   - 手順 2: 301 件すべてを変換し、捨てた行はない。バッファのサンプルは保存したものと同じ
# - **Verifies**: SPEC-TOOL-011
def test_saved_csv_replays_to_same_samples(tmp_path):
    samples = scenario(301)
    path = tmp_path / "wave.csv"
    assert save_csv(samples, path) == 301
    data = path.read_bytes()
    assert data.startswith((CSV_HEADER + "\n").encode())
    assert b"\r\n" not in data
    assert data.count(b"\n") == 302
    acq = replay(path)
    assert acq.stats() == AcquisitionStats(received=301, accepted=301, rejected=0, dropped=0)
    assert acq.buffer.snapshot() == samples


# UT-REC-02 sim_inv の出力を読み込んで保存し直すと、同じバイト列になる
#
# - **目的**: 既存の CSV 形式（sim_inv の出力）を読み込めて、保存の書式がシミュレータと一致することを確認する。
# - **技法**: 往復（読み込み → 保存）、異常系（形式の違う行）
# - **手順**:
#   1. sim_inv と同じ書式の 5 行に、形式の違う行を 1 行混ぜたファイルを一括で再生する
#   2. バッファ全体を保存する
# - **期待値**:
#   - 手順 1: 5 件を変換し、1 行を捨てる（再生は止まらない）
#   - 手順 2: 形式の違う行を除いた元の内容と、1 バイトも変わらない
# - **Verifies**: SPEC-TOOL-011 SPEC-TOOL-007
def test_sim_format_round_trip_is_byte_identical(tmp_path):
    src = tmp_path / "sim.csv"
    lines = SIM_TEXT.splitlines(keepends=True)
    src.write_text("".join(lines[:3]) + "0.015,RU\n" + "".join(lines[3:]), newline="\n")
    acq = replay(src)
    assert acq.stats() == AcquisitionStats(received=6, accepted=5, rejected=1, dropped=0)
    out = tmp_path / "out.csv"
    save_csv(acq.buffer.snapshot(), out)
    assert out.read_text(encoding="utf-8") == SIM_TEXT


# UT-REC-03 サンプルの時刻に合わせて再生する
#
# - **目的**: 記録を、記録したときの速さ（またはその倍率）で再生できることを確認する。
# - **技法**: 同値分割（速さ ×1・×2・一括）、境界値（負の速さ）
# - **手順**:
#   1. 0.00〜0.30 s の 31 件を速さ 1、2、0 で再生し、かかった時間を測る
#   2. 速さ −1 で作る
# - **期待値**:
#   - 速さ 1 は 0.3 s 以上、速さ 2 は 0.15 s 以上かかり、どれも 31 件をすべて受け取る
#   - 速さ 0 は待たない（速さ 1 より短い）
#   - 手順 2: ValueError
# - **Verifies**: SPEC-TOOL-011
def test_replays_at_sample_time(tmp_path):
    path = tmp_path / "wave.csv"
    save_csv(scenario(31), path)
    elapsed = {}
    for speed in (1.0, 2.0, 0.0):
        t0 = time.monotonic()
        acq = replay(path, speed)
        elapsed[speed] = time.monotonic() - t0
        assert len(acq.buffer) == 31
    assert elapsed[1.0] >= 0.3 - 0.02
    assert elapsed[2.0] >= 0.15 - 0.02
    assert elapsed[0.0] < elapsed[1.0]
    with pytest.raises(ValueError):
        FileSource(path, -1.0)


# UT-REC-04 再生の途中で止められる
#
# - **目的**: 長い記録を再生している途中でも、止めればすぐに終わる（画面を閉じたときや別の記録を読み込んだとき）ことを確認する。
# - **技法**: 状態遷移（再生中 → 停止）
# - **手順**:
#   1. 100 s 分（10,001 件）の記録を速さ 1 で再生し、0.2 s 後に止める
# - **期待値**:
#   - 1 s 以内にスレッドが終わる
#   - 受け取ったのは一部だけ（10,001 件より少ない）。異常は残らない
# - **Verifies**: SPEC-TOOL-011
def test_stops_in_the_middle_of_replay(tmp_path):
    path = tmp_path / "long.csv"
    save_csv(scenario(10_001), path)
    acq = Acquisition(FileSource(path, 1.0), SampleBuffer())
    acq.start()
    time.sleep(0.2)
    t0 = time.monotonic()
    acq.stop(timeout=2.0)
    assert time.monotonic() - t0 < 1.0
    assert not acq.running
    assert 0 < len(acq.buffer) < 10_001
    assert acq.error is None


# UT-REC-05 再生の取得元は指令を送れず、ファイルがなければ開けない
#
# - **目的**: 記録の再生中は操作パネルを無効にし、開けないファイルを異常として示せることを確認する。
# - **技法**: 異常系（存在しないファイル、開始前の読み出し）
# - **手順**:
#   1. 存在するファイルで取得元を作り、送れるか・シミュレータか・説明を調べる
#   2. 開始前に lines() を読む
#   3. 存在しないファイルで start() する
# - **期待値**:
#   - 手順 1: 送れない・シミュレータでない。説明はファイル名と速さ（×2、一括）
#   - 手順 2: RuntimeError
#   - 手順 3: OSError
# - **Verifies**: SPEC-TOOL-011 SPEC-TOOL-010
def test_file_source_cannot_send_and_reports_missing_file(tmp_path):
    path = tmp_path / "wave.csv"
    save_csv([Sample(0.0, "STOP", 0.0, 0.0, 0.0)], path)
    src = FileSource(path, 2.0)
    assert not src.can_send
    assert not src.simulation
    assert src.describe() == f"file: {path} (×2)"
    assert FileSource(path, 0.0).describe().endswith("(一括)")
    with pytest.raises(RuntimeError):
        next(iter(src.lines()))
    with pytest.raises(OSError):
        FileSource(tmp_path / "missing.csv").start()


# UT-REC-06 起動オプションで記録を再生する
#
# - **目的**: --file と --speed で記録を選んで再生でき、誤った指定を起動時に止めることを確認する。
# - **技法**: 同値分割（正しい指定・負の速さ・数でない速さ・存在しないファイル）
# - **手順**:
#   1. --file wave.csv --speed 0.5 で取得元を作る
#   2. --speed -1、--speed x、存在しないファイルで起動する
#   3. --file wave.csv --speed 0 --headless で最後まで再生する
# - **期待値**:
#   - 手順 1: FileSource（速さ 0.5）。--speed を省くと 1
#   - 手順 2: どれも終了コード 2（SystemExit）
#   - 手順 3: 終了コード 0
# - **Verifies**: SPEC-TOOL-011 SPEC-TOOL-006
def test_command_line_replays_recording(tmp_path):
    path = tmp_path / "wave.csv"
    save_csv(scenario(11), path)
    src = make_source(build_parser().parse_args(["--file", str(path), "--speed", "0.5"]))
    assert isinstance(src, FileSource)
    assert src.speed == 0.5
    assert build_parser().parse_args(["--file", str(path)]).speed == 1.0
    for argv in (
        ["--file", str(path), "--speed", "-1"],
        ["--file", str(path), "--speed", "x"],
        ["--file", str(tmp_path / "missing.csv")],
    ):
        with pytest.raises(SystemExit) as e:
            main(argv)
        assert e.value.code == 2
    assert main(["--file", str(path), "--speed", "0", "--headless"]) == 0


# ST-TOOL-03 ビルド済みの sim_inv の出力を読み込み、そのまま保存し直す
#
# - **目的**: 本物のシミュレータの CSV（標準シナリオ 2.5 s）を読み込んで再生でき、保存した CSV が元と一致することを確認する。
# - **技法**: 結合（実際の sim_inv）、往復
# - **手順**:
#   1. sim_inv を一括モードで実行し、標準出力を CSV ファイルにする
#   2. そのファイルを一括で再生し、バッファ全体を保存する
# - **期待値**:
#   - 251 件すべてを変換し、捨てた行はない
#   - 保存した CSV は sim_inv の出力と 1 バイトも変わらない
# - **Verifies**: SPEC-TOOL-011
def test_round_trips_built_sim_inv_output(sim_inv, tmp_path):
    out = subprocess.run([str(sim_inv)], capture_output=True, check=True, timeout=30).stdout
    src = tmp_path / "sim.csv"
    src.write_bytes(out)
    acq = replay(src)
    assert acq.stats() == AcquisitionStats(received=251, accepted=251, rejected=0, dropped=0)
    saved = tmp_path / "saved.csv"
    save_csv(acq.buffer.snapshot(), saved)
    assert saved.read_bytes() == out
