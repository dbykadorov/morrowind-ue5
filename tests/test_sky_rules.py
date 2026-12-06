"""Sky geometry rules against values worked out by hand from the brief (OpenMW 0.48.0, skyutil.cpp)."""
import math

import pytest

import sky_rules


def test_vertex_alpha_atmosphere():
    for index in (0, 2):
        assert sky_rules.vertex_alpha("atmosphere", index) == pytest.approx(1.0)
    for index in (1, 17):
        assert sky_rules.vertex_alpha("atmosphere", index) == pytest.approx(0.0)


def test_vertex_alpha_clouds():
    assert sky_rules.vertex_alpha("clouds", 0) == pytest.approx(1.0)
    assert sky_rules.vertex_alpha("clouds", 32) == pytest.approx(1.0)
    for index in (33, 48):
        assert sky_rules.vertex_alpha("clouds", index) == pytest.approx(0.25098)
    for index in (49, 64):
        assert sky_rules.vertex_alpha("clouds", index) == pytest.approx(0.0)
    assert sky_rules.vertex_alpha("clouds", 65) == pytest.approx(1.0)


def test_vertex_alpha_stars():
    assert sky_rules.vertex_alpha("stars", 5) == pytest.approx(1.0)
    assert sky_rules.vertex_alpha("stars", 5, original_red=1.0) == pytest.approx(1.0)
    assert sky_rules.vertex_alpha("stars", 5, original_red=0.5) == pytest.approx(0.0)
    assert sky_rules.vertex_alpha("stars", 5, original_red=0.0) == pytest.approx(0.0)


def test_vertex_alpha_unknown_kind():
    with pytest.raises(ValueError):
        sky_rules.vertex_alpha("sun", 0)


def test_moon_texture_masser_all_phases():
    expected = [
        "textures/tx_masser_full.dds",
        "textures/tx_masser_three_wan.dds",
        "textures/tx_masser_half_wan.dds",
        "textures/tx_masser_one_wan.dds",
        "textures/tx_masser_new.dds",
        "textures/tx_masser_one_wax.dds",
        "textures/tx_masser_half_wax.dds",
        "textures/tx_masser_three_wax.dds",
    ]
    assert [sky_rules.moon_texture("Masser", phase) for phase in range(8)] == expected


def test_moon_texture_secunda_and_lower_case():
    assert sky_rules.moon_texture("Secunda", 4) == "textures/tx_secunda_new.dds"
    assert sky_rules.moon_texture("masser", 0) == "textures/tx_masser_full.dds"


def test_moon_texture_bad_phase_and_moon():
    for phase in (8, -1):
        with pytest.raises(ValueError):
            sky_rules.moon_texture("Masser", phase)
    with pytest.raises(ValueError):
        sky_rules.moon_texture("Sun", 0)


def test_moon_circle_texture():
    assert sky_rules.moon_circle_texture("Masser") == "textures/tx_mooncircle_full_m.dds"
    assert sky_rules.moon_circle_texture("Secunda") == "textures/tx_mooncircle_full_s.dds"
    with pytest.raises(ValueError):
        sky_rules.moon_circle_texture("Sun")


def test_moon_direction():
    assert sky_rules.moon_direction(0.0, 0.0) == pytest.approx((0.0, 1.0, 0.0), abs=1e-6)
    assert sky_rules.moon_direction(90.0, 0.0) == pytest.approx((0.0, 0.0, 1.0), abs=1e-6)
    assert sky_rules.moon_direction(0.0, 90.0) == pytest.approx((-1.0, 0.0, 0.0), abs=1e-6)
    assert sky_rules.moon_direction(45.0, 35.0) == pytest.approx((-0.405580, 0.579228, 0.707107), abs=1e-6)
    x, y, z = sky_rules.moon_direction(30.0, 50.0)
    assert math.sqrt(x * x + y * y + z * z) == pytest.approx(1.0, abs=1e-9)


def test_moon_size():
    assert sky_rules.moon_size(55.0) == pytest.approx(198.0)
    assert sky_rules.moon_size(20.0) == pytest.approx(72.0)


def test_body_angular_size_deg():
    assert sky_rules.body_angular_size_deg(450.0) == pytest.approx(25.3608, abs=1e-3)


def test_cloud_scroll():
    assert sky_rules.cloud_scroll(1.0, 10.0, 1.25) == pytest.approx(1.0375)


def test_stars_roll():
    assert sky_rules.stars_roll(0.0, 3600 * 96 / 30, 30.0) == pytest.approx(2 * math.pi)


def test_cloud_color():
    assert sky_rules.cloud_color((0.5, 0.25, 0.9)) == pytest.approx((0.63, 0.38, 1.03))
