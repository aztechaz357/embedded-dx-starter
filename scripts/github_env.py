# /// script
# requires-python = ">=3.10"
# dependencies = []
# ///
"""Register the values in the repository-root .env as GitHub Actions settings.

    ADD_TO_PROJECT_PAT -> Actions secret   (sent to `gh` via stdin, never on the command line)
    PROJECT_URL        -> Actions variable (registered after the secret)
    METRICS_DEPLOY_KEY -> secret of the environment "daily-metrics" + writable deploy key (optional)
                          (base64 of an OpenSSH private key; the public key is derived from it)

Usage:  uv run --script scripts/github_env.py [--check | --new-key]
        (or: just github-env / just github-env-check / just github-env-new-key)
--check   only reports which values are filled in, without contacting GitHub.
--new-key creates METRICS_DEPLOY_KEY in .env, without contacting GitHub. It never replaces an existing key.
"""

from __future__ import annotations

import base64
import json
import subprocess
import sys
import tempfile
from pathlib import Path

REPO = "aztechaz357/embedded-dx-starter"
METRICS = "daily-metrics"  # name of both the environment and the deploy key
ENV = Path(__file__).resolve().parent.parent / ".env"


def read_env(path: Path) -> dict[str, str]:
    values: dict[str, str] = {}
    for line in path.read_text(encoding="utf-8").splitlines():
        line = line.strip()
        if line and not line.startswith("#") and "=" in line:
            key, value = line.split("=", 1)
            values[key.strip()] = value.strip().strip("'\"")
    return values


def gh_api(*args: str, body: dict | None = None) -> str:
    extra = ["--input", "-"] if body is not None else []
    return subprocess.run(["gh", "api", *args, *extra], input=json.dumps(body or {}).encode(),
                          stdout=subprocess.PIPE, check=True).stdout.decode()


def new_key() -> int:
    if read_env(ENV).get("METRICS_DEPLOY_KEY"):
        print("error: METRICS_DEPLOY_KEY は設定済みです。作り直すときは、先に .env の行を消してください", file=sys.stderr)
        return 1
    with tempfile.TemporaryDirectory() as tmp:
        key = Path(tmp) / "key"
        subprocess.run(["ssh-keygen", "-q", "-t", "ed25519", "-N", "", "-C", METRICS, "-f", str(key)], check=True)
        encoded = base64.b64encode(key.read_bytes()).decode()
    lines = [x for x in ENV.read_text(encoding="utf-8").splitlines() if x.strip() != "METRICS_DEPLOY_KEY="]
    ENV.write_text("\n".join([*lines, f"METRICS_DEPLOY_KEY={encoded}"]) + "\n", encoding="utf-8")
    print("METRICS_DEPLOY_KEY を .env に保存しました。just github-env で登録してください")
    return 0


def register_deploy_key(encoded: str) -> None:
    private = base64.b64decode(encoded, validate=True)
    with tempfile.TemporaryDirectory() as tmp:
        key = Path(tmp) / "key"
        key.touch(mode=0o600)
        key.write_bytes(private)
        public = subprocess.run(["ssh-keygen", "-y", "-f", str(key)],
                                stdout=subprocess.PIPE, check=True).stdout.decode()
    public = " ".join(public.split()[:2])

    # Only workflows running on main may read the secret
    env_path = f"repos/{REPO}/environments/{METRICS}"
    gh_api("-X", "PUT", env_path,
           body={"deployment_branch_policy": {"protected_branches": False, "custom_branch_policies": True}})
    policies = json.loads(gh_api(f"{env_path}/deployment-branch-policies"))["branch_policies"]
    if "main" not in [p["name"] for p in policies]:
        gh_api("-X", "POST", f"{env_path}/deployment-branch-policies", body={"name": "main"})
    subprocess.run(["gh", "secret", "set", "METRICS_DEPLOY_KEY", "--env", METRICS, "-R", REPO],
                   input=private, check=True)

    keys = json.loads(gh_api(f"repos/{REPO}/keys"))
    if not any(k["key"] == public and not k["read_only"] for k in keys):
        gh_api("-X", "POST", f"repos/{REPO}/keys", body={"title": METRICS, "key": public, "read_only": False})
    for k in keys:
        if k["title"] == METRICS and k["key"] != public:
            print(f"注意: 古い deploy key が残っています。不要なら消してください: gh repo deploy-key delete {k['id']} -R {REPO}")


def main() -> int:
    if not ENV.is_file():
        print(f"error: {ENV.name} がありません。.env.example をコピーして作成してください", file=sys.stderr)
        return 1
    if "--new-key" in sys.argv[1:]:
        return new_key()
    env = read_env(ENV)
    deploy_key = env.get("METRICS_DEPLOY_KEY", "")
    token = env.get("ADD_TO_PROJECT_PAT", "")
    url = env.get("PROJECT_URL", "")
    print(f"ADD_TO_PROJECT_PAT: {'設定済み（' + str(len(token)) + ' 文字）' if token else '未設定'}")
    print(f"PROJECT_URL       : {url or '未設定'}")
    print(f"METRICS_DEPLOY_KEY: {'設定済み' if deploy_key else '未設定（任意。毎朝の自動コミットに使う）'}")
    if "--check" in sys.argv[1:]:
        return 0 if token and url else 1
    if not token or not url:
        print("error: .env の値が空です", file=sys.stderr)
        return 1
    subprocess.run(["gh", "secret", "set", "ADD_TO_PROJECT_PAT", "-R", REPO],
                   input=token, text=True, check=True)
    subprocess.run(["gh", "variable", "set", "PROJECT_URL", "-R", REPO, "--body", url], check=True)
    if deploy_key:
        register_deploy_key(deploy_key)
    print("登録しました。確認: gh workflow run daily-metrics.yml -R " + REPO)
    return 0


if __name__ == "__main__":
    sys.exit(main())
