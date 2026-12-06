import pytest
from tools.tes3tool.walk_rules import default_player, walk_speed, run_speed, swim_speed, jump_velocity, fatigue_term
from tools.tes3tool.esm_reader import read_gmsts

GMST_HAND = {
    "fMinWalkSpeed": 100.0,
    "fMaxWalkSpeed": 200.0,
    "fEncumberedMoveEffect": 0.3,
    "fSneakSpeedMultiplier": 0.75,
    "fAthleticsRunBonus": 1.0,
    "fBaseRunMultiplier": 1.75,
    "fSwimRunBase": 0.5,
    "fSwimRunAthleticsMult": 0.1,
    "fJumpEncumbranceBase": 0.5,
    "fJumpEncumbranceMultiplier": 1.0,
    "fJumpAcrobaticsBase": 128.0,
    "fJumpAcroMultiplier": 4.0,
    "fJumpRunMultiplier": 1.0,
    "fJumpMoveBase": 0.5,
    "fJumpMoveMult": 0.5,
    "fFatigueBase": 1.25,
    "fFatigueMult": 0.5,
}

def test_default_player_numbers_hand():
    dp = default_player(GMST_HAND)
    assert dp["walk_speed"] == pytest.approx(150.0, rel=1e-6)
    assert dp["run_speed"] == pytest.approx(307.5, rel=1e-6)
    assert dp["swim_walk_speed"] == pytest.approx(79.5, rel=1e-6)
    assert dp["swim_run_speed"] == pytest.approx(162.975, rel=1e-6)
    assert dp["jump_velocity"] == pytest.approx(299.04, abs=1e-2)
    # moving jump approx 211.42
    assert dp["moving_jump_vertical"] == pytest.approx(211.42, abs=0.01)
    assert dp["air_control_factor"] == pytest.approx(0.65, rel=1e-6)

@pytest.mark.data
def test_default_player_numbers_real(data_dir):
    esm = data_dir / "Morrowind.esm"
    gmst = read_gmsts(esm)
    # Ensure GMST values match brief
    assert gmst["fMinWalkSpeed"] == pytest.approx(100.0)
    assert gmst["fMaxWalkSpeed"] == pytest.approx(200.0)
    dp = default_player(gmst)
    assert dp["walk_speed"] == pytest.approx(150.0, rel=1e-6)
    assert dp["run_speed"] == pytest.approx(307.5, rel=1e-6)
    assert dp["swim_walk_speed"] == pytest.approx(79.5, rel=1e-6)
    assert dp["swim_run_speed"] == pytest.approx(162.975, rel=1e-6)
    assert dp["jump_velocity"] == pytest.approx(299.04, abs=1e-2)

def test_walk_speed_encumbrance():
    g = GMST_HAND
    w = walk_speed(g, speed_attr=50, norm_enc=1.0, sneaking=False)
    # 150 * (1 - 0.3*1) = 105
    assert w == pytest.approx(105.0)

def test_fatigue_term():
    g = GMST_HAND
    ft_full = fatigue_term(g, cur=100, mx=100)
    assert ft_full == pytest.approx(1.25)
    ft_zero = fatigue_term(g, cur=0, mx=100)
    assert ft_zero == pytest.approx(0.75)
