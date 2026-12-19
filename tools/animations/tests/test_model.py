"""図を描くための計算（過電流の数え方・座標変換・回転角）のテスト."""

from __future__ import annotations

import math

import numpy as np
import pytest

from inverter_animations import model
from inverter_animations.waveform import DATA_DIR, load_csv


def test_overcurrent_counts_reset_when_current_returns():
    counts = model.overcurrent_counts([10, 16, 17, 14, 16, 17, 18, 19], threshold_a=15, trip=3)
    assert counts == [0, 1, 2, 0, 1, 2, 3, 3]


def test_current_equal_to_threshold_is_not_overcurrent():
    assert model.overcurrent_counts([15.0, -15.0], threshold_a=15, trip=3) == [0, 0]


def test_negative_current_is_judged_by_magnitude():
    assert model.overcurrent_counts([-16.0], threshold_a=15, trip=3) == [1]


@pytest.mark.parametrize("name", ["vf-overload", "vf-momentary"])
def test_counts_explain_the_recorded_state(name):
    """数え方が 3 に届いた時刻と、sim_inv が FAULT になった時刻が一致する."""
    wave = load_csv(DATA_DIR / f"{name}.csv")
    counts = model.overcurrent_counts(wave.column("current_a"), model.OC_THRESHOLD_A, model.OC_TRIP)
    reached = counts.index(model.OC_TRIP) if model.OC_TRIP in counts else None
    faulted = wave.states.index("FAULT") if "FAULT" in wave.states else None
    assert reached == faulted


def test_recorded_voltage_follows_the_vf_line():
    wave = load_csv(DATA_DIR / "vf-overload.csv")
    for f, v in zip(wave.column("freq_hz"), wave.column("voltage_v"), strict=True):
        assert model.vf_voltage(f) == pytest.approx(v, abs=0.03)


@pytest.mark.parametrize("theta", [0.0, 0.7, math.pi, 5.0])
def test_dq_to_phases_and_back(theta):
    u, v, w = model.dq_to_phases(0.3, 1.9, theta)
    assert u + v + w == pytest.approx(0.0, abs=1e-12)
    assert model.phases_to_dq(u, v, w, theta) == pytest.approx((0.3, 1.9))


def test_dq_to_phases_at_angle_zero():
    """θ = 0 では d 軸が U 相の軸と重なる."""
    assert model.dq_to_phases(1.0, 0.0, 0.0) == pytest.approx((1.0, -0.5, -0.5))


def test_integrate_angle_is_area_under_frequency():
    angle = model.integrate_angle([0.0, 1.0, 2.0], [0.0, 1.0, 1.0])
    assert angle == pytest.approx([0.0, math.pi, 3 * math.pi])
    assert isinstance(angle, np.ndarray)
