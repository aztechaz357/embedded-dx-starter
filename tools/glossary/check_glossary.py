# /// script
# requires-python = ">=3.11"
# dependencies = []
# ///
"""文書で使う英字の略語が、用語集（GLOSSARY.md）で定義されているかを調べる.

使い方: uv run --script tools/glossary/check_glossary.py

調べるのは、大文字で始まり、大文字か数字をもう 1 つ以上含む語（UART・ASP3・CMake など）。
コード（`...` と ``` の中）・リンク先・生成した文書は調べない。日本語の用語は調べられない。
"""

from __future__ import annotations

import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
GLOSSARY = "GLOSSARY.md"
GENERATED = ("spec/generated/", "embedded-inverter-blueprint-c/docs/metrics/")

WORD = re.compile(r"(?<![A-Za-z0-9_/-])[A-Z][A-Za-z]*[A-Z0-9][A-Za-z0-9]*(?![A-Za-z0-9_/-])")
# 番号だけが違う名前。意味は用語集の本文で説明している
NUMBERED = re.compile(r"P[A-C]\d+|[ARTV]\d+")


def prose(text: str) -> str:
    """コードとリンク先を除いた文を返す."""
    for pattern in (r"```.*?```", r"`[^`\n]*`", r"<[^>\n]*>", r"\]\([^)\n]*\)", r"https?://\S+"):
        text = re.sub(pattern, " ", text, flags=re.DOTALL)
    return text


def defined_words(glossary: str) -> set[str]:
    """用語集の表の 1 列目にある英字の語を返す."""
    words: set[str] = set()
    for line in glossary.splitlines():
        if line.startswith("| "):
            words.update(re.findall(r"[A-Za-z][A-Za-z0-9]*", line.split("|")[1]))
    return words


def main() -> int:
    """定義のない語を表示し、あれば 1 を返す."""
    defined = defined_words((ROOT / GLOSSARY).read_text(encoding="utf-8"))
    files = subprocess.run(
        ["git", "ls-files", "--cached", "--others", "--exclude-standard", "*.md"],
        cwd=ROOT, check=True, capture_output=True, text=True, encoding="utf-8",
    ).stdout.splitlines()
    missing: dict[str, list[str]] = {}
    checked = 0
    for name in files:
        if name.startswith(GENERATED) or not (ROOT / name).exists():
            continue
        checked += 1
        for word in set(WORD.findall(prose((ROOT / name).read_text(encoding="utf-8")))):
            if word not in defined and not NUMBERED.fullmatch(word):
                missing.setdefault(word, []).append(name)
    for word, names in sorted(missing.items()):
        print(f"{word}: 用語集に定義がない（{', '.join(sorted(names))}）")
    if missing:
        return 1
    print(f"OK: {checked} 件の文書の略語は、すべて用語集にある")
    return 0


if __name__ == "__main__":
    sys.exit(main())
