import pytest

import esm_reader
import lights


def test_attenuation_follows_the_default_settings():
    constant, linear, quadratic = lights.attenuation(200.0)
    # Morrowind.ini defaults: linear only, method 1 (value / radius); see lights.py for the source lines
    assert constant == 0.0 and quadratic == 0.0
    assert linear == pytest.approx(lights.LINEAR_VALUE / 200.0)


def test_zero_radius_falls_back_to_the_small_constant():
    assert lights.attenuation(0.0) == (0.0, 0.01, 0.0)


def test_intensity_falls_with_distance_and_ends_at_the_light_radius():
    near = lights.intensity_at(200.0, 50.0)
    far = lights.intensity_at(200.0, 150.0)
    assert near > far > 0.0
    assert lights.intensity_at(200.0, 200.0 * lights.CUTOFF_RADIUS_FACTOR + 1.0) == 0.0


def test_intensity_values_by_hand():
    # radius 300: linear = 3/300 = 0.01. d = 30 -> 1/0.3 clamps to 1; d = 150 -> 1/1.5; d = 0 -> 1.
    assert lights.intensity_at(300.0, 0.0) == 1.0
    assert lights.intensity_at(300.0, 30.0) == 1.0
    assert lights.intensity_at(300.0, 150.0) == pytest.approx(1.0 / 1.5)
    # d = radius: the smooth cutoff is still 1; d = 2 * radius: 0
    assert lights.intensity_at(300.0, 300.0) == pytest.approx(1.0 / 3.0)
    assert lights.intensity_at(300.0, 600.0) == pytest.approx(0.0)
    # d = 1.5 * radius: x = 0.5, quickstep = 1 - (1 - 0.25)^2 = 0.4375, linear part 1/4.5
    assert lights.intensity_at(300.0, 450.0) == pytest.approx((1.0 / 4.5) * (1.0 - 0.4375))


def test_steady_light_does_not_change():
    assert lights.brightness(0, 0.0, 0.0) == lights.brightness(0, 3.7, 0.5) == 1.0


def test_flicker_and_pulse_stay_in_range_and_change_over_time():
    for flag in ("flicker", "flicker_slow", "pulse", "pulse_slow"):
        bit = esm_reader.LIGHT_FLAGS[flag]
        values = [lights.brightness(bit, t / 10.0, 0.25) for t in range(100)]
        assert min(values) >= 0.0 and max(values) <= lights.MAX_BRIGHTNESS
        assert max(values) - min(values) > 0.05


def test_brightness_is_deterministic_and_phase_seeds_the_sequence():
    bit = esm_reader.LIGHT_FLAGS["flicker"]
    assert lights.brightness(bit, 4.2, 0.3) == lights.brightness(bit, 4.2, 0.3)
    assert lights.brightness(bit, 4.2, 0.3) != lights.brightness(bit, 4.2, 0.8)


def test_later_flags_override_earlier_ones_like_openmw():
    both = esm_reader.LIGHT_FLAGS["flicker"] | esm_reader.LIGHT_FLAGS["pulse_slow"]
    slow = esm_reader.LIGHT_FLAGS["pulse_slow"]
    assert lights.brightness(both, 2.0, 0.1) == lights.brightness(slow, 2.0, 0.1)


def test_other_flags_do_not_make_a_light_flicker():
    flags = esm_reader.LIGHT_FLAGS["negative"] | esm_reader.LIGHT_FLAGS["off_by_default"]
    assert lights.brightness(flags, 5.0, 0.4) == 1.0


def test_incremental_stepping_matches_the_replay_exactly():
    for flag in ("flicker", "flicker_slow", "pulse", "pulse_slow"):
        bit = esm_reader.LIGHT_FLAGS[flag]
        stepper = lights.LightFlicker(bit, 0.4)
        for t in [0.0, 0.01, 0.07, 0.5, 0.51, 1.3, 2.0, 2.0, 7.9, 30.0, 100.0]:
            assert stepper.advance(t) == lights.brightness(bit, t, 0.4)
        # time never runs backwards
        assert stepper.advance(1.0) == lights.brightness(bit, 100.0, 0.4)


def test_pulse_uses_project_curve_with_phase_and_slow_period():
    # Hand-authored acceptance points of the generic intensity curve: fast pulse period 1 s,
    # slow pulse period 2 s, phase shifts the curve.
    assert lights.brightness(lights.PULSE, 0.0, 0.0) == pytest.approx(1.0)
    assert lights.brightness(lights.PULSE, 0.25, 0.0) == pytest.approx(0.8)
    assert lights.brightness(lights.PULSE, 0.5, 0.0) == pytest.approx(0.6)
    assert lights.brightness(lights.PULSE, 1.0, 0.0) == pytest.approx(1.0)
    assert lights.brightness(lights.PULSE_SLOW, 1.0, 0.0) == pytest.approx(0.6)
    assert lights.brightness(lights.PULSE_SLOW, 2.0, 0.0) == pytest.approx(1.0)
    assert lights.brightness(lights.PULSE, 0.0, 0.25) == pytest.approx(0.8)
