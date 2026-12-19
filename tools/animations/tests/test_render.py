"""書き出しのコマンド・公開ページ・全シーンの組み立てのテスト."""

from __future__ import annotations

from pathlib import Path

import pytest

from inverter_animations.__main__ import build_page, parse_args
from inverter_animations.catalog import CATALOG


def test_unknown_name_is_rejected(capsys):
    with pytest.raises(SystemExit):
        parse_args(["no-such-animation"])
    assert "control-cycle" in capsys.readouterr().err


def test_default_is_all_animations():
    assert parse_args([]).names == []


def test_page_shows_every_animation():
    page = build_page()
    for name, entry in CATALOG.items():
        assert f'src="{name}.mp4' in page
        assert entry.title in page
    assert "<!-- animations -->" not in page


@pytest.mark.parametrize("name", CATALOG)
def test_scene_runs_to_the_end(name: str, tmp_path: Path):
    """動画を書かずに最後まで進める（説明文のはみ出しや、記録にない列の参照を見つける）."""
    from manim import tempconfig

    # 絵は見ないので、1 秒 2 コマの低画質にして速く終わらせる
    settings = {
        "quality": "low_quality",
        "frame_rate": 2,
        "dry_run": True,
        "media_dir": str(tmp_path),
        "progress_bar": "none",
    }
    with tempconfig(settings):
        scene = CATALOG[name].load()()
        scene.render()
    assert scene.renderer.time > 10
