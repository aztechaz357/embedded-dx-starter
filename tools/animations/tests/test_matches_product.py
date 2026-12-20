"""アニメーションが示す内容と、製品コード（C 版）がずれていないことのテスト.

定数は C のソースと比べる。記録した CSV は、ビルド済みの sim_inv があればもう一度計算して比べる。
"""

from __future__ import annotations

import os
import re
import subprocess

import pytest

from inverter_animations import model
from inverter_animations.recordings import RECORDINGS, find_sim_inv, run_recording
from inverter_animations.waveform import DATA_DIR, REPO_ROOT

C_ROOT = REPO_ROOT / "embedded-inverter-blueprint-c"


def c_value(path: str, pattern: str) -> float:
    text = (C_ROOT / path).read_text(encoding="utf-8")
    found = re.findall(pattern, text)
    assert found, f"{path} に {pattern} がない"
    return float(found[0])


def test_trip_count_is_the_same_as_the_c_source():
    pattern = r"#define OC_TRIP_COUNT (\d+)U"
    assert c_value("layers/02_middleware/include/control_vf.h", pattern) == model.OC_TRIP


def test_asp3_trip_count_is_the_same_as_the_c_source():
    pattern = r"#define PROTECT_TRIP_COUNT (\d+)U"
    assert c_value("rtos/app/periodic_tasks.c", pattern) == model.OC_TRIP_ASP3


@pytest.mark.parametrize(
    ("field", "value"),
    [
        ("v_per_hz", model.V_PER_HZ),
        ("max_voltage_v", model.MAX_VOLTAGE_V),
        ("accel_rate_hz_s", model.ACCEL_HZ_S),
        ("oc_threshold_a", model.OC_THRESHOLD_A),
    ],
)
def test_settings_are_the_same_as_the_c_source(field, value):
    assert c_value("app_main/main.c", rf"\.{field} = ([\d.]+)f") == value


@pytest.mark.parametrize("name", sorted(RECORDINGS))
def test_recorded_csv_is_what_sim_inv_outputs(name):
    exe = find_sim_inv()
    if exe is None:
        why = "sim_inv がビルドされていない（C 版の just build か Rust 版の cargo build）"
        if os.environ.get("SIM_INV_REQUIRED"):
            pytest.fail(why)
        pytest.skip(why)
    try:
        output = run_recording(exe, name)
    except OSError as e:
        pytest.skip(f"sim_inv を実行できない: {e}")
    except subprocess.CalledProcessError as e:
        pytest.fail(e.stderr)
    assert output.splitlines() == (DATA_DIR / f"{name}.csv").read_text("utf-8").splitlines()
