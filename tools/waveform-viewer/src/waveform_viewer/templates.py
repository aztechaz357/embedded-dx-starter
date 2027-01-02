"""よくある動かし方のテンプレート（SPEC-TOOL-051）.

テンプレートは、``scenarios`` フォルダに置いたテストシナリオ（Mermaid の状態遷移図）。ファイルを足すと、画面の一覧に出る。
"""

from __future__ import annotations

from dataclasses import dataclass
from functools import cache
from pathlib import Path

from waveform_viewer.scenario import TARGETS, ScenarioError, load


@dataclass(frozen=True, slots=True)
class Template:
    """テンプレート 1 つ."""

    path: Path  #: シナリオのファイル
    title: str  #: 一覧に出す名前
    targets: tuple[str, ...]  #: 実行できる接続先の種類
    note: str  #: 説明

    @property
    def name(self) -> str:
        """起動オプションで使う名前（拡張子のないファイル名）."""
        return self.path.stem


def folder() -> Path:
    """テンプレートを置いたフォルダ（配布物ではパッケージの中、開発中はリポジトリの scenarios）."""
    installed = Path(__file__).with_name("scenarios")
    return installed if installed.is_dir() else Path(__file__).resolve().parents[2] / "scenarios"


# @trace SPEC-TOOL-051
@cache
def templates() -> tuple[Template, ...]:
    """すべてのテンプレート（ファイル名の順）."""
    found = []
    for path in sorted(folder().glob("*.mmd")):
        try:
            s = load(path)
        except ScenarioError:  # 開いたときに理由が出るように、どの接続先の一覧にも出す
            found.append(Template(path, f"{path.stem}（書き方の誤り）", tuple(TARGETS), ""))
        else:
            found.append(Template(path, s.title or path.stem, s.targets, s.note))
    return tuple(found)


# @trace SPEC-TOOL-051
def find(text: str) -> Path:
    """起動オプションの文字列を、シナリオのファイルにする.

    Args:
        text: ファイルの場所か、テンプレートの名前

    Returns:
        ファイルの場所（テンプレートの名前でなければ、そのまま返す）

    """
    path = Path(text)
    if not path.is_file():
        path = next((t.path for t in templates() if t.name == text), path)
    return path
