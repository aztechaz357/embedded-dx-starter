# /// script
# requires-python = ">=3.10"
# dependencies = [
#     "matplotlib>=3.8",
#     "pyyaml>=6.0",
#     "requests>=2.31",
# ]
# ///
"""Collect GitHub Projects v2 status counts and draw 4 project-metrics charts.

Usage:
    uv run scripts/generate_charts.py             # fetch today's snapshot, then draw
    uv run scripts/generate_charts.py --offline   # draw from metrics/history.csv only

Environment (online mode):
    GH_TOKEN     token that can read the project (classic PAT: `project` / `read:project`);
                 falls back to ADD_TO_PROJECT_PAT
    PROJECT_URL  https://github.com/users/<login>/projects/<n>
                 or https://github.com/orgs/<org>/projects/<n>
Unset variables are also read from the repository-root .env (see .env.example), so
local runs pick up the same token that is registered as the Actions secret.
If either is missing (or PROJECT_URL is still a placeholder) the script falls back to
offline mode with a warning, so the daily workflow keeps working before setup.

Outputs:
    docs/metrics/{burndown,burnup,cfd,fever}.png   (150 dpi, English labels)
    docs/metrics/item-progress.{md,html}           per-parent-issue plan/actual table
    README.md / ../README.md                       table injected between item-progress markers
Online mode also updates metrics/history.csv, metrics/items.json and metrics/item_history.csv.
"""

from __future__ import annotations

import argparse
import csv
import datetime as dt
import os
import re
import sys
from dataclasses import dataclass
from pathlib import Path

import matplotlib

matplotlib.use("Agg")  # headless (CI / WSL)
import matplotlib.dates as mdates  # noqa: E402
import matplotlib.pyplot as plt  # noqa: E402
import yaml  # noqa: E402

import item_progress as ip  # noqa: E402  (scripts/item_progress.py)

ROOT = Path(__file__).resolve().parent.parent
REPO_ENV = ROOT.parent / ".env"
DEFAULT_CONFIG = ROOT / "metrics" / "config.yaml"
DEFAULT_HISTORY = ROOT / "metrics" / "history.csv"
DEFAULT_OUTDIR = ROOT / "docs" / "metrics"
ITEMS_JSON = ROOT / "metrics" / "items.json"
ITEM_HISTORY = ROOT / "metrics" / "item_history.csv"
JST = dt.timezone(dt.timedelta(hours=9))
COLUMNS = ["date", "todo", "in_progress", "in_review", "done", "total_scope"]
STATUS_KEYS = ["todo", "in_progress", "in_review", "done"]
DPI = 150
FEVER_Y_MIN = -50.0  # [%] 固定。先行が大きいと黄・赤の領域が潰れるため、これより下の点は下端に描く

COLORS = {
    "todo": "#9aa5b1",
    "in_progress": "#f0a202",
    "in_review": "#7b61ff",
    "done": "#2e9e5b",
    "scope": "#d1495b",
    "ideal": "#6c757d",
    "actual": "#1f6feb",
}


# --------------------------------------------------------------------------- config / data


@dataclass
class Config:
    start_date: dt.date
    target_date: dt.date
    buffer_days: float
    status_mapping: dict[str, list[str]]
    green_yellow: tuple[float, float]  # (intercept, slope)
    yellow_red: tuple[float, float]
    item_fields: dict[str, str]
    japan_holidays: bool
    extra_holidays: list[str]
    readme_targets: list[str]

    @property
    def planned_days(self) -> int:
        return (self.target_date - self.start_date).days


def _to_date(value: object) -> dt.date:
    if isinstance(value, dt.datetime):
        return value.date()
    if isinstance(value, dt.date):
        return value
    return dt.date.fromisoformat(str(value))


def load_config(path: Path) -> Config:
    raw = yaml.safe_load(path.read_text(encoding="utf-8")) or {}
    try:
        start = _to_date(raw["start_date"])
        target = _to_date(raw["target_date"])
        buffer_days = float(raw["project_buffer_days"])
    except KeyError as exc:
        raise SystemExit(f"error: {path}: missing key {exc}") from None
    if target <= start:
        raise SystemExit("error: target_date must be after start_date")
    if buffer_days <= 0:
        raise SystemExit("error: project_buffer_days must be > 0")

    mapping = raw.get("status_mapping") or {}
    status_mapping = {
        key: [str(s) for s in mapping.get(key, [default])]
        for key, default in zip(STATUS_KEYS, ["Todo", "In Progress", "In Review", "Done"])
    }
    zones = raw.get("fever_zones") or {}
    gy = zones.get("green_yellow", {"intercept": 20, "slope": 0.5})
    yr = zones.get("yellow_red", {"intercept": 40, "slope": 0.6})
    items = raw.get("item_progress") or {}
    item_fields = {"status": "Status", "estimate": "見積 (人日)", "start_date": "開始日",
                   "due_date": "完了予定日", "action": "Action", **(items.get("fields") or {})}
    return Config(
        start_date=start,
        target_date=target,
        buffer_days=buffer_days,
        status_mapping=status_mapping,
        green_yellow=(float(gy["intercept"]), float(gy["slope"])),
        yellow_red=(float(yr["intercept"]), float(yr["slope"])),
        item_fields=item_fields,
        japan_holidays=bool(items.get("japan_holidays", True)),
        extra_holidays=[str(d) for d in (items.get("extra_holidays") or [])],
        readme_targets=[str(t) for t in (items.get("readme_targets") or ["README.md"])],
    )


def read_history(path: Path) -> list[dict]:
    if not path.exists():
        return []
    rows = []
    with path.open(encoding="utf-8", newline="") as f:
        for r in csv.DictReader(f):
            if not r.get("date"):
                continue
            rows.append({"date": dt.date.fromisoformat(r["date"].strip()),
                         **{k: int(r[k]) for k in COLUMNS[1:]}})
    rows.sort(key=lambda r: r["date"])
    return rows


def write_history(path: Path, rows: list[dict]) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    with path.open("w", encoding="utf-8", newline="\n") as f:
        w = csv.writer(f, lineterminator="\n")
        w.writerow(COLUMNS)
        for r in sorted(rows, key=lambda r: r["date"]):
            w.writerow([r["date"].isoformat()] + [r[k] for k in COLUMNS[1:]])


def upsert(rows: list[dict], snapshot: dict) -> list[dict]:
    """Replace the row of the same date, or append."""
    kept = [r for r in rows if r["date"] != snapshot["date"]]
    return sorted(kept + [snapshot], key=lambda r: r["date"])


# --------------------------------------------------------------------------- GitHub API

PROJECT_URL_RE = re.compile(r"https://github\.com/(users|orgs)/([^/]+)/projects/(\d+)")

ITEMS_QUERY = """
query($login: String!, $number: Int!, $cursor: String) {
  %s(login: $login) {
    projectV2(number: $number) {
      title
      items(first: 100, after: $cursor) {
        pageInfo { hasNextPage endCursor }
        nodes {
          type
          isArchived
          content {
            ... on Issue {
              number title state url
              repository { nameWithOwner }
              assignees(first: 10) { nodes { login } }
              parent { number repository { nameWithOwner } }
            }
            ... on PullRequest { number title state url }
          }
          fieldValues(first: 50) {
            nodes {
              ... on ProjectV2ItemFieldNumberValue { number field { ... on ProjectV2FieldCommon { name } } }
              ... on ProjectV2ItemFieldSingleSelectValue { name field { ... on ProjectV2FieldCommon { name } } }
              ... on ProjectV2ItemFieldDateValue { date field { ... on ProjectV2FieldCommon { name } } }
              ... on ProjectV2ItemFieldTextValue { text field { ... on ProjectV2FieldCommon { name } } }
              ... on ProjectV2ItemFieldIterationValue { title field { ... on ProjectV2FieldCommon { name } } }
            }
          }
        }
      }
    }
  }
}
"""


def parse_project_url(url: str) -> tuple[str, str, int] | None:
    # 末尾の /views/1 や ?query が付いた URL も受け付ける
    m = PROJECT_URL_RE.match(url.strip())
    if not m:
        return None
    owner_type = "user" if m.group(1) == "users" else "organization"
    return owner_type, m.group(2), int(m.group(3))


def fetch_items(token: str, project_url: str) -> list[dict]:
    """Project の全アイテム（アーカイブ済みを除く）を {type, content, values} の形で取得する。"""
    import requests  # imported lazily: not needed in --offline mode

    parsed = parse_project_url(project_url)
    if parsed is None:
        raise SystemExit(f"error: cannot parse PROJECT_URL: {project_url}")
    owner_type, login, number = parsed

    out: list[dict] = []
    cursor = None
    title = "?"
    while True:
        resp = requests.post(
            "https://api.github.com/graphql",
            json={"query": ITEMS_QUERY % owner_type,
                  "variables": {"login": login, "number": number, "cursor": cursor}},
            headers={"Authorization": f"Bearer {token}"},
            timeout=30,
        )
        resp.raise_for_status()
        payload = resp.json()
        if payload.get("errors"):
            raise SystemExit(f"error: GraphQL: {payload['errors']}")
        project = (payload["data"].get(owner_type) or {}).get("projectV2")
        if project is None:
            raise SystemExit(f"error: project not found or not accessible: {project_url}")
        title = project["title"]
        page = project["items"]
        for node in page["nodes"]:
            if node.get("isArchived"):
                continue
            values = {}
            for v in (node.get("fieldValues") or {}).get("nodes") or []:
                name = ((v or {}).get("field") or {}).get("name")
                if name:
                    values[name] = next((v[k] for k in ("number", "name", "date", "text", "title")
                                         if k in v), None)
            out.append({"type": node.get("type"), "content": node.get("content") or {},
                        "values": values})
        if not page["pageInfo"]["hasNextPage"]:
            break
        cursor = page["pageInfo"]["endCursor"]
    print(f"fetched '{title}': {len(out)} items")
    return out


def status_counts(items: list[dict], cfg: Config) -> dict[str, int]:
    """ステータス列ごとの件数。ステータス未設定・未知のステータスは todo として数える。"""
    lookup = {name.casefold(): key for key, names in cfg.status_mapping.items() for name in names}
    status_field = cfg.item_fields["status"]
    counts = dict.fromkeys(STATUS_KEYS, 0)
    unknown: dict[str, int] = {}
    for it in items:
        status = it["values"].get(status_field)
        key = lookup.get(status.casefold()) if isinstance(status, str) else "todo"
        if key is None:
            unknown[status] = unknown.get(status, 0) + 1
            key = "todo"
        counts[key] += 1
    if unknown:
        print(f"warning: unmapped statuses counted as todo: {unknown} "
              "(edit status_mapping in metrics/config.yaml)", file=sys.stderr)
    return counts


# --------------------------------------------------------------------------- metrics


def remaining(r: dict) -> int:
    return r["total_scope"] - r["done"]


def progress_pct(r: dict) -> float:
    return 100.0 * r["done"] / r["total_scope"] if r["total_scope"] else 0.0


def buffer_consumption_pct(r: dict, cfg: Config) -> float:
    """Delay [days] relative to the linear plan, as % of the project buffer.

    elapsed  = days since start_date (snapshot is taken in the morning)
    expected = progress * planned_days  (days the plan needed to reach this progress)
    delay    = elapsed - expected
    """
    elapsed = (r["date"] - cfg.start_date).days
    expected = progress_pct(r) / 100.0 * cfg.planned_days
    return (elapsed - expected) / cfg.buffer_days * 100.0


def zone_of(x: float, y: float, cfg: Config) -> str:
    gy = cfg.green_yellow[0] + cfg.green_yellow[1] * x
    yr = cfg.yellow_red[0] + cfg.yellow_red[1] * x
    return "GREEN" if y < gy else ("YELLOW" if y < yr else "RED")


# --------------------------------------------------------------------------- charts


def _date_axis(ax, cfg: Config, rows: list[dict]) -> None:
    left = min(cfg.start_date, rows[0]["date"])
    right = max(cfg.target_date, rows[-1]["date"]) + dt.timedelta(days=1)
    ax.set_xlim(left, right)
    ax.xaxis.set_major_locator(mdates.AutoDateLocator(minticks=5, maxticks=12))
    ax.xaxis.set_major_formatter(mdates.DateFormatter("%m/%d"))
    ax.axvline(cfg.target_date, color="black", ls=":", lw=1.0)
    ax.text(cfg.target_date, ax.get_ylim()[1], " target", va="top", ha="left", fontsize=8)
    ax.grid(True, alpha=0.3)
    ax.set_xlabel("Date")


def _save(fig, path: Path) -> None:
    fig.tight_layout()
    fig.savefig(path, dpi=DPI)
    plt.close(fig)
    print(f"wrote {path.relative_to(ROOT) if path.is_relative_to(ROOT) else path}")


def plot_burndown(rows: list[dict], cfg: Config, out: Path) -> None:
    dates = [r["date"] for r in rows]
    rem = [remaining(r) for r in rows]
    initial = rows[0]["total_scope"]

    fig, ax = plt.subplots(figsize=(8, 4.8))
    ax.plot([cfg.start_date, cfg.target_date], [initial, 0], color=COLORS["ideal"], ls="--",
            lw=1.5, label="Ideal")
    ax.plot(dates, rem, color=COLORS["actual"], marker="o", ms=4, lw=2,
            label="Remaining (scope - done)")
    ax.set_ylim(0, max(max(rem), initial) * 1.15)
    ax.set_ylabel("Remaining items")
    ax.set_title("Burndown chart")
    _date_axis(ax, cfg, rows)
    ax.annotate(f"{rem[-1]} left", xy=(dates[-1], rem[-1]), xytext=(8, 8),
                textcoords="offset points", fontsize=9)
    ax.legend(loc="upper right", fontsize=9)
    _save(fig, out)


def plot_burnup(rows: list[dict], cfg: Config, out: Path) -> None:
    dates = [r["date"] for r in rows]
    done = [r["done"] for r in rows]
    scope = [r["total_scope"] for r in rows]

    fig, ax = plt.subplots(figsize=(8, 4.8))
    ax.step(dates, scope, where="post", color=COLORS["scope"], lw=2, label="Total scope")
    ax.plot(dates, done, color=COLORS["done"], marker="o", ms=4, lw=2, label="Done")
    ax.set_ylim(0, max(scope) * 1.2)
    ax.set_ylabel("Items")
    ax.set_title("Burnup chart")
    _date_axis(ax, cfg, rows)
    ax.legend(loc="upper left", fontsize=9)
    _save(fig, out)


def plot_cfd(rows: list[dict], cfg: Config, out: Path) -> None:
    dates = [r["date"] for r in rows]
    fig, ax = plt.subplots(figsize=(8, 4.8))
    # stacked from the bottom: Done -> In Review -> In Progress -> Todo
    ax.stackplot(
        dates,
        [r["done"] for r in rows],
        [r["in_review"] for r in rows],
        [r["in_progress"] for r in rows],
        [r["todo"] for r in rows],
        labels=["Done", "In Review", "In Progress", "Todo"],
        colors=[COLORS["done"], COLORS["in_review"], COLORS["in_progress"], COLORS["todo"]],
        alpha=0.85,
    )
    ax.set_ylim(0, max(r["total_scope"] for r in rows) * 1.15)
    ax.set_ylabel("Items")
    ax.set_title("Cumulative flow diagram")
    _date_axis(ax, cfg, rows)
    handles, labels = ax.get_legend_handles_labels()
    ax.legend(handles[::-1], labels[::-1], loc="upper left", fontsize=9)  # Todo on top
    _save(fig, out)


def plot_fever(rows: list[dict], cfg: Config, out: Path) -> None:
    xs = [progress_pct(r) for r in rows]
    ys = [buffer_consumption_pct(r, cfg) for r in rows]
    y_top = max(120.0, max(ys) + 15.0)
    y_bottom = FEVER_Y_MIN
    shown = [max(y, y_bottom) for y in ys]  # 判定とラベルには元の値 ys を使う
    below = [(x, y_bottom) for x, y in zip(xs, ys) if y < y_bottom]

    fig, ax = plt.subplots(figsize=(8, 5.6))
    grid = [i for i in range(0, 101)]
    gy = [cfg.green_yellow[0] + cfg.green_yellow[1] * x for x in grid]
    yr = [cfg.yellow_red[0] + cfg.yellow_red[1] * x for x in grid]
    ax.fill_between(grid, y_bottom, gy, color="#2e9e5b", alpha=0.22, lw=0, label="Safe")
    ax.fill_between(grid, gy, yr, color="#f2c14e", alpha=0.30, lw=0, label="Caution")
    ax.fill_between(grid, yr, y_top, color="#d1495b", alpha=0.22, lw=0, label="Danger")
    ax.axhline(100, color="#d1495b", ls=":", lw=1)
    ax.text(99, 100, "buffer exhausted", va="bottom", ha="right", fontsize=8, color="#a11d2d")

    # clip_on=False: 下端・右端の点が枠で半分に切れないようにする
    ax.plot(xs, shown, color="black", lw=1.5, marker="o", ms=4, zorder=3, clip_on=False,
            label="Daily trajectory")
    if below:
        ax.plot(*zip(*below), color="black", ls="none", marker="v", ms=8, zorder=3, clip_on=False,
                label=f"Ahead of plan (below {y_bottom:g}%)")
    ax.plot(xs[-1], shown[-1], marker="v" if ys[-1] < y_bottom else "o", ms=12, mfc="white",
            mec="black", mew=2, zorder=4, clip_on=False)
    zone = zone_of(xs[-1], ys[-1], cfg)
    ax.annotate(f"{rows[-1]['date']:%m/%d}: {zone}\nprogress {xs[-1]:.0f}%, "
                f"buffer {ys[-1]:.0f}%",
                xy=(xs[-1], shown[-1]), xytext=(-12 if xs[-1] > 60 else 12, -38 if shown[-1] > 80 else 14),
                ha="right" if xs[-1] > 60 else "left", textcoords="offset points", fontsize=9,
                bbox={"boxstyle": "round", "fc": "white", "ec": "gray", "alpha": 0.9})

    ax.set_xlim(0, 100)
    ax.set_ylim(y_bottom, y_top)
    ax.set_xlabel("Progress (done / total scope) [%]")
    ax.set_ylabel(f"Buffer consumption (delay / {cfg.buffer_days:g} days) [%]")
    ax.set_title("Fever chart (buffer management)")
    ax.grid(True, alpha=0.3)
    ax.legend(loc="upper left", fontsize=9)
    _save(fig, out)


# --------------------------------------------------------------------------- main


def today_jst() -> dt.date:
    return dt.datetime.now(JST).date()


def write_item_table(cfg: Config, today: dt.date, outdir: Path) -> None:
    """アイテム別の進捗表を Markdown / HTML に書き出し、README のマーカー間に埋め込む。"""
    snap = ip.load_items(ITEMS_JSON)
    if isinstance(snap, list):  # 旧形式（リストのみ）にも対応
        snap = {"demo": False, "items": snap}
    cal = ip.Calendar(cfg.japan_holidays, cfg.extra_holidays)
    rows = ip.compute_rows(snap.get("items") or [], ip.load_item_history(ITEM_HISTORY), cal, today)
    demo = bool(snap.get("demo"))

    md = ip.render_markdown(rows, today, demo)
    outdir.mkdir(parents=True, exist_ok=True)
    (outdir / "item-progress.md").write_text(
        "# アイテム別の進捗（計画・実績・次に必要な伸び）\n\n" + md + "\n", encoding="utf-8",
        newline="\n")
    (outdir / "item-progress.html").write_text(ip.render_html(rows, today, demo), encoding="utf-8",
                                               newline="\n")
    injected = [t for t in cfg.readme_targets if ip.inject_readme((ROOT / t).resolve(), md)]
    print(f"wrote item progress table ({len(rows)} items"
          + (", demo" if demo else "") + f"); README updated: {', '.join(injected) or 'none'}")


def load_dotenv(path: Path) -> None:
    """Set KEY=VALUE pairs from *path* without overriding variables already set."""
    if not path.is_file():
        return
    for line in path.read_text(encoding="utf-8").splitlines():
        line = line.strip()
        if not line or line.startswith("#") or "=" not in line:
            continue
        key, value = line.split("=", 1)
        key, value = key.strip(), value.strip().strip("'\"")
        if key and value and not os.environ.get(key):
            os.environ[key] = value


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--offline", action="store_true",
                        help="skip the GitHub API and draw from history.csv only")
    parser.add_argument("--date", type=dt.date.fromisoformat, default=None,
                        help="snapshot date YYYY-MM-DD (default: today in JST)")
    parser.add_argument("--config", type=Path, default=DEFAULT_CONFIG)
    parser.add_argument("--history", type=Path, default=DEFAULT_HISTORY)
    parser.add_argument("--outdir", type=Path, default=DEFAULT_OUTDIR)
    args = parser.parse_args()

    cfg = load_config(args.config)
    rows = read_history(args.history)
    today = args.date or today_jst()

    if not args.offline:
        load_dotenv(REPO_ENV)
        token = (os.environ.get("GH_TOKEN", "").strip()
                 or os.environ.get("ADD_TO_PROJECT_PAT", "").strip())
        url = os.environ.get("PROJECT_URL", "").strip()
        if not token or not url or parse_project_url(url) is None:
            print("warning: GH_TOKEN / PROJECT_URL not configured; running in offline mode",
                  file=sys.stderr)
        else:
            items = fetch_items(token, url)
            counts = status_counts(items, cfg)
            snapshot = {"date": today, **counts, "total_scope": sum(counts.values())}
            rows = upsert(rows, snapshot)
            write_history(args.history, rows)
            print(f"updated {args.history.name}: {snapshot['date']} {counts}")

            parents = ip.build_items(items, cfg.item_fields, cfg.status_mapping["done"])
            ip.save_items(ITEMS_JSON, {"demo": False, "items": parents})
            ip.save_item_history(ITEM_HISTORY, ip.load_item_history(ITEM_HISTORY), today, parents)
            print(f"updated {ITEMS_JSON.name} / {ITEM_HISTORY.name}: {len(parents)} parent issues")

    write_item_table(cfg, today, args.outdir)

    rows = [r for r in rows if r["total_scope"] > 0]
    if not rows:
        print("warning: no data in history.csv; nothing to draw", file=sys.stderr)
        return 0

    args.outdir.mkdir(parents=True, exist_ok=True)
    plot_burndown(rows, cfg, args.outdir / "burndown.png")
    plot_burnup(rows, cfg, args.outdir / "burnup.png")
    plot_cfd(rows, cfg, args.outdir / "cfd.png")
    plot_fever(rows, cfg, args.outdir / "fever.png")
    last = rows[-1]
    print(f"latest {last['date']}: progress {progress_pct(last):.1f}%, "
          f"buffer {buffer_consumption_pct(last, cfg):.1f}% "
          f"-> {zone_of(progress_pct(last), buffer_consumption_pct(last, cfg), cfg)}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
