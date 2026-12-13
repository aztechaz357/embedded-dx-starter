# /// script
# requires-python = ">=3.10"
# dependencies = [
#     "matplotlib>=3.8",
# ]
# ///
"""Plot the inverter simulation waveform (CSV from `sim_inv`) to a PNG.

Usage:
    uv run scripts/plot_waveform.py build/sim.csv -o docs/metrics/waveform.png
    ./build/bin/sim_inv | uv run scripts/plot_waveform.py

CSV columns: time_s,state,freq_hz,voltage_v,current_a
"""

from __future__ import annotations

import argparse
import csv
import io
import sys
from pathlib import Path

import matplotlib

matplotlib.use("Agg")  # headless (CI / WSL without display)
import matplotlib.pyplot as plt  # noqa: E402
from matplotlib.patches import Patch  # noqa: E402

DEFAULT_OUTPUT = Path("docs/metrics/waveform.png")
OC_THRESHOLD_A = 15.0
REQUIRED_COLUMNS = ("time_s", "state", "freq_hz", "voltage_v", "current_a")


def read_rows(source: str | None) -> list[dict[str, str]]:
    """Read CSV rows from a file path, or from stdin when source is None / '-'."""
    if source in (None, "-"):
        text = sys.stdin.read()
    else:
        text = Path(source).read_text(encoding="utf-8")
    rows = list(csv.DictReader(io.StringIO(text)))
    if not rows:
        raise SystemExit("error: no CSV rows found")
    missing = [c for c in REQUIRED_COLUMNS if c not in rows[0]]
    if missing:
        raise SystemExit(f"error: missing CSV columns: {', '.join(missing)}")
    return rows


def fault_intervals(t: list[float], state: list[str], dt: float) -> list[tuple[float, float]]:
    """Return [start, end) time intervals where state == FAULT."""
    intervals: list[tuple[float, float]] = []
    start: float | None = None
    for ti, si in zip(t, state):
        if si == "FAULT" and start is None:
            start = ti
        elif si != "FAULT" and start is not None:
            intervals.append((start, ti))
            start = None
    if start is not None:
        intervals.append((start, t[-1] + dt))
    return intervals


def plot(rows: list[dict[str, str]], output: Path, threshold_a: float) -> None:
    t = [float(r["time_s"]) for r in rows]
    state = [r["state"].strip() for r in rows]
    freq = [float(r["freq_hz"]) for r in rows]
    volt = [float(r["voltage_v"]) for r in rows]
    curr = [float(r["current_a"]) for r in rows]
    dt = (t[1] - t[0]) if len(t) > 1 else 0.01
    faults = fault_intervals(t, state, dt)

    fig, (ax_f, ax_i) = plt.subplots(2, 1, figsize=(10, 7), sharex=True,
                                     gridspec_kw={"height_ratios": [1, 1]})
    fig.suptitle("Inverter simulation: V/f run and overcurrent trip", fontsize=13)

    # --- Top: frequency and voltage (twin axes) ---
    l_freq, = ax_f.plot(t, freq, color="tab:blue", lw=1.8, label="Frequency [Hz]")
    ax_f.set_ylabel("Frequency [Hz]", color="tab:blue")
    ax_f.tick_params(axis="y", labelcolor="tab:blue")
    ax_f.set_ylim(bottom=0, top=max(max(freq), 1.0) * 1.15)
    ax_v = ax_f.twinx()
    l_volt, = ax_v.plot(t, volt, color="tab:orange", lw=1.8, ls="--", label="Voltage [V]")
    ax_v.set_ylabel("Voltage [V]", color="tab:orange")
    ax_v.tick_params(axis="y", labelcolor="tab:orange")
    # 周波数と電圧が V/f 比で完全に重ならないよう、電圧軸の余白を大きく取る
    ax_v.set_ylim(bottom=0, top=max(max(volt), 1.0) * 1.6)
    ax_f.grid(True, alpha=0.3)
    ax_f.set_title("Frequency and output voltage", fontsize=11)

    # --- Bottom: current with OC threshold ---
    l_curr, = ax_i.plot(t, curr, color="tab:green", lw=1.8, label="Current [A]")
    l_th = ax_i.axhline(threshold_a, color="red", ls="--", lw=1.4,
                        label=f"OC trip threshold ({threshold_a:g} A)")
    ax_i.axhline(-threshold_a, color="red", ls="--", lw=1.0, alpha=0.5)
    ax_i.set_ylabel("Current [A]")
    ax_i.set_xlabel("Time [s]")
    ax_i.set_ylim(bottom=min(0.0, min(curr)) - 1.0,
                  top=max(max(curr), threshold_a) * 1.2)
    ax_i.grid(True, alpha=0.3)
    ax_i.set_title("Output current and overcurrent protection", fontsize=11)

    # --- FAULT shading on both panels ---
    for start, end in faults:
        for ax in (ax_f, ax_i):
            ax.axvspan(start, end, color="red", alpha=0.12, lw=0)
    fault_patch = Patch(facecolor="red", alpha=0.12, label="FAULT (gate shutdown)")

    top_handles = [l_freq, l_volt] + ([fault_patch] if faults else [])
    ax_f.legend(handles=top_handles, loc="upper left", fontsize=9)
    bottom_handles = [l_curr, l_th] + ([fault_patch] if faults else [])
    ax_i.legend(handles=bottom_handles, loc="upper left", fontsize=9)

    if faults:
        trip_t = faults[0][0]
        trip_i = curr[t.index(trip_t)]
        ax_i.annotate(f"Trip @ {trip_t:.2f} s\n{trip_i:.1f} A",
                      xy=(trip_t, trip_i), xytext=(trip_t + 0.25, trip_i - 4.0),
                      arrowprops={"arrowstyle": "->", "color": "black"}, fontsize=9)

    ax_i.set_xlim(t[0], t[-1])
    fig.tight_layout()
    output.parent.mkdir(parents=True, exist_ok=True)
    fig.savefig(output, dpi=150)
    plt.close(fig)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("csv", nargs="?", default=None,
                        help="CSV file from sim_inv (default: read stdin)")
    parser.add_argument("-o", "--output", type=Path, default=DEFAULT_OUTPUT,
                        help=f"output PNG path (default: {DEFAULT_OUTPUT})")
    parser.add_argument("--threshold", type=float, default=OC_THRESHOLD_A,
                        help=f"overcurrent trip threshold [A] (default: {OC_THRESHOLD_A})")
    args = parser.parse_args()

    rows = read_rows(args.csv)
    plot(rows, args.output, args.threshold)
    print(f"wrote {args.output} ({len(rows)} samples)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
