# /// script
# requires-python = ">=3.10"
# dependencies = []
# ///
"""Register the values in the repository-root .env as GitHub Actions settings.

    ADD_TO_PROJECT_PAT -> Actions secret   (sent to `gh` via stdin, never on the command line)
    PROJECT_URL        -> Actions variable (registered after the secret)

Usage:  uv run --script scripts/github_env.py [--check]     (or: just github-env / just github-env-check)
--check only reports which values are filled in, without contacting GitHub.
"""

from __future__ import annotations

import subprocess
import sys
from pathlib import Path

REPO = "aztechaz357/embedded-dx-starter"
ENV = Path(__file__).resolve().parent.parent / ".env"


def read_env(path: Path) -> dict[str, str]:
    values: dict[str, str] = {}
    for line in path.read_text(encoding="utf-8").splitlines():
        line = line.strip()
        if line and not line.startswith("#") and "=" in line:
            key, value = line.split("=", 1)
            values[key.strip()] = value.strip().strip("'\"")
    return values


def main() -> int:
    if not ENV.is_file():
        print(f"error: {ENV.name} がありません。.env.example をコピーして作成してください", file=sys.stderr)
        return 1
    env = read_env(ENV)
    token = env.get("ADD_TO_PROJECT_PAT", "")
    url = env.get("PROJECT_URL", "")
    print(f"ADD_TO_PROJECT_PAT: {'設定済み（' + str(len(token)) + ' 文字）' if token else '未設定'}")
    print(f"PROJECT_URL       : {url or '未設定'}")
    if "--check" in sys.argv[1:]:
        return 0 if token and url else 1
    if not token or not url:
        print("error: .env の値が空です", file=sys.stderr)
        return 1
    subprocess.run(["gh", "secret", "set", "ADD_TO_PROJECT_PAT", "-R", REPO],
                   input=token, text=True, check=True)
    subprocess.run(["gh", "variable", "set", "PROJECT_URL", "-R", REPO, "--body", url], check=True)
    print("登録しました。確認: gh workflow run daily-metrics.yml -R " + REPO)
    return 0


if __name__ == "__main__":
    sys.exit(main())
