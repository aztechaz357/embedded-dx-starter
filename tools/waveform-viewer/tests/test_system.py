"""システムテスト（ST-CLI-01〜03）: 起動コマンドからツール全体を動かす. 接続先は決めた行を出す擬似シミュレータか記録."""

from __future__ import annotations

import io
import sys

import pytest
from conftest import fake_sim
from test_acquisition import row
from test_display import scenario

from waveform_viewer.__main__ import build_parser, main, make_source
from waveform_viewer.recording import FileSource, save_csv
from waveform_viewer.samples import CSV_HEADER
from waveform_viewer.sources import ProcessSource


# ST-CLI-01 シミュレータを最後まで受信して件数を表示する
#
# - **目的**: コマンドラインから取得を実行し、件数と最新のサンプルを表示して正常終了することを確認する。
# - **技法**: 結合（擬似シミュレータ）
# - **手順**:
#   1. 取得元を擬似シミュレータ（ヘッダ ＋ 3 行）に差し替えて main を実行する
# - **期待値**:
#   - 終了コード = 0
#   - 標準エラーに "accepted=3" と最新のサンプル "0.02,RUN,50.00,200.00,10.000" が出る
# - **Verifies**: SPEC-TOOL-006
def test_main_prints_stats(monkeypatch, capsys):
    monkeypatch.setattr(
        "waveform_viewer.__main__.make_source",
        lambda args: ProcessSource(fake_sim([CSV_HEADER, row(0), row(1), row(2)])),
    )
    assert main(["--sim", "sim_inv", "--headless"]) == 0
    err = capsys.readouterr().err
    assert "accepted=3" in err
    assert "latest=0.02,RUN,50.00,200.00,10.000" in err


# ST-CLI-02 日本語を表せない文字コードの出力でも起動できる
#
# - **目的**: 英語版 Windows（cp1252）のコンソールや、その文字コードへのリダイレクトでも、日本語のヘルプや件数の表示で落ちないことを確認する（CI の Windows で見つかった不具合）。
# - **技法**: 異常系（日本語を表せない文字コード）
# - **手順**:
#   1. 標準出力・標準エラーを cp1252（表せない文字は例外）に差し替えて、--help で起動する
# - **期待値**:
#   - 終了コード 0 で終わる（UnicodeEncodeError にならない）
#   - 英字の部分（"usage: waveform-viewer"）はそのまま出て、日本語は "?" に置き換わる
# - **Verifies**: SPEC-TOOL-013
def test_help_survives_non_japanese_console(monkeypatch):
    out = io.TextIOWrapper(io.BytesIO(), encoding="cp1252", errors="strict")
    err = io.TextIOWrapper(io.BytesIO(), encoding="cp1252", errors="strict")
    monkeypatch.setattr(sys, "stdout", out)
    monkeypatch.setattr(sys, "stderr", err)
    with pytest.raises(SystemExit) as e:
        main(["--help"])
    assert e.value.code == 0
    out.flush()
    text = out.buffer.getvalue().decode("cp1252")
    assert "usage: waveform-viewer" in text
    assert "?" in text


# ST-CLI-03 起動オプションで記録を再生する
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
