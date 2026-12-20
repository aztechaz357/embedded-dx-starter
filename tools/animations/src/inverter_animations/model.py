"""図を描くための計算. 製品コードと同じ値・同じ式を使う（tests/test_matches_product.py で確かめる）."""

from __future__ import annotations

import math
from collections.abc import Iterable, Sequence

import numpy as np

V_PER_HZ = 4.0
MAX_VOLTAGE_V = 200.0
ACCEL_HZ_S = 50.0
OC_THRESHOLD_A = 15.0
#: 過電流がこの回数続いたらトリップする（OC_TRIP_COUNT）
OC_TRIP = 3
#: ASP3 を使うファームウェアの回数（1 ms ごとの判定。PROTECT_TRIP_COUNT）
OC_TRIP_ASP3 = 5


def vf_voltage(freq_hz: float) -> float:
    """V/f 一定制御の出力電圧（vf_calc_voltage）."""
    return min(max(V_PER_HZ * freq_hz, 0.0), MAX_VOLTAGE_V)


def overcurrent_counts(currents: Iterable[float], threshold_a: float, trip: int) -> list[int]:
    """過電流が続いた周期の数（oc_filter_update）. 1 回でも正常なら 0 に戻り、trip で止まる."""
    counts = []
    count = 0
    for current in currents:
        count = min(count + 1, trip) if abs(current) > threshold_a else 0
        counts.append(count)
    return counts


def dq_to_phases(d: float, q: float, theta: float) -> tuple[float, float, float]:
    """回転座標（d・q）の値を三相（U・V・W）の値に直す（vec_inv_park → vec_inv_clarke）."""
    alpha = d * math.cos(theta) - q * math.sin(theta)
    beta = d * math.sin(theta) + q * math.cos(theta)
    half, part = 0.5 * alpha, math.sqrt(3) / 2 * beta
    return alpha, -half + part, -half - part


def phases_to_dq(u: float, v: float, w: float, theta: float) -> tuple[float, float]:
    """三相の値を回転座標の値に直す（vec_clarke → vec_park）."""
    alpha = (2 * u - v - w) / 3
    beta = (v - w) / math.sqrt(3)
    return (
        alpha * math.cos(theta) + beta * math.sin(theta),
        beta * math.cos(theta) - alpha * math.sin(theta),
    )


def integrate_angle(times: Sequence[float], freqs_hz: Sequence[float]) -> np.ndarray:
    """周波数を積分した回転角 [rad]（台形則。最初の時刻を 0 とする）."""
    t, f = np.asarray(times, float), np.asarray(freqs_hz, float)
    steps = np.diff(t) * (f[1:] + f[:-1]) / 2
    return 2 * math.pi * np.concatenate([[0.0], np.cumsum(steps)])
