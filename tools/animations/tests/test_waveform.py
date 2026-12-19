"""シミュレーション結果（CSV）の読み込みと、時刻を指定した値の取り出しのテスト."""

from __future__ import annotations

import pytest

from inverter_animations.waveform import DATA_DIR, Waveform, load_csv

CSV = """time_s,state,freq_hz,voltage_v,current_a
0.00,STOP,0.00,0.00,0.000
0.01,RUN,0.50,2.00,0.000
0.02,RUN,1.00,4.00,0.040
0.03,FAULT,0.00,0.00,0.080
"""


@pytest.fixture
def wave(tmp_path) -> Waveform:
    path = tmp_path / "w.csv"
    path.write_text(CSV, encoding="utf-8")
    return load_csv(path)


def test_load_csv_reads_columns(wave):
    assert wave.states == ["STOP", "RUN", "RUN", "FAULT"]
    assert wave.column("freq_hz") == pytest.approx([0.0, 0.5, 1.0, 0.0])
    assert wave.end_s == pytest.approx(0.03)


def test_value_at_interpolates_between_rows(wave):
    assert wave.at("voltage_v", 0.015) == pytest.approx(3.0)


def test_value_at_clamps_outside_of_the_record(wave):
    assert wave.at("current_a", -1.0) == pytest.approx(0.0)
    assert wave.at("current_a", 9.0) == pytest.approx(0.08)


def test_state_holds_until_the_next_row(wave):
    assert wave.state_at(0.0) == "STOP"
    assert wave.state_at(0.019) == "RUN"
    assert wave.state_at(0.03) == "FAULT"
    assert wave.state_at(9.0) == "FAULT"


def test_first_time_of_state(wave):
    assert wave.first_time("FAULT") == pytest.approx(0.03)
    with pytest.raises(ValueError, match="NONE"):
        wave.first_time("NONE")


def test_empty_csv_is_an_error(tmp_path):
    path = tmp_path / "empty.csv"
    path.write_text("time_s,state\n", encoding="utf-8")
    with pytest.raises(ValueError, match="empty.csv"):
        load_csv(path)


def test_recorded_overload_trips_and_momentary_does_not():
    assert "FAULT" in load_csv(DATA_DIR / "vf-overload.csv").states
    assert "FAULT" not in load_csv(DATA_DIR / "vf-momentary.csv").states
