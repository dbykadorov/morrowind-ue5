"""Step 41: character statistics (player, entities, NPC with and without auto-calculation).

Expected values are computed by hand from the ESM records, not from stats.py.
Records: caius cosades (NPDT 52 B), mudcrab (CREA NPDT 96 B), fargoth (auto-calc, Commoner /
Wood Elf, level 2).
"""
import json
from pathlib import Path

import pytest

import stats as st

ROOT = Path(__file__).resolve().parents[1]
MW = ROOT / "runtime" / "mw"
FIXTURE = ROOT / "tests" / "fixtures" / "stats_reference.json"
LOAD_ORDER = [MW / "Morrowind.esm", MW / "Tribunal.esm", MW / "Bloodmoon.esm"]


@pytest.fixture(scope="module")
def store():
    if not all(p.is_file() for p in LOAD_ORDER):
        pytest.skip("Morrowind Data Files not available")
    return st.load_store(LOAD_ORDER)


@pytest.fixture(scope="module")
def fixture():
    if not FIXTURE.is_file():
        pytest.skip("fixture not written: run tools/tes3tool/stats.py first")
    return json.loads(FIXTURE.read_text(encoding="utf-8"))


@pytest.mark.data
def test_player_attributes(store):
    p = st.build_player(store, "Dark Elf", False, "Battlemage", "Fay")
    assert [a[0] for a in p.attributes] == [50, 50, 30, 40, 50, 40, 30, 40]
    assert p.health[0] == 45
    assert p.fatigue[0] == 160
    assert p.magicka[0] == 75


@pytest.mark.data
def test_player_current_is_modified(store):
    p = st.build_player(store, "Dark Elf", False, "Battlemage", "Fay")
    assert p.health == [p.health[0], p.health[0]]
    assert p.magicka == [p.magicka[0], p.magicka[0]]
    assert p.fatigue == [p.fatigue[0], p.fatigue[0]]


@pytest.mark.data
def test_player_skills(store):
    p = st.build_player(store, "Dark Elf", False, "Battlemage", "Fay")
    base = {i: p.skills[i][0] for i in range(27)}
    assert base[10] == 45   # Destruction
    assert base[11] == 35   # Alteration
    assert base[13] == 35   # Conjuration
    assert base[6] == 30    # Axe
    assert base[3] == 30    # Heavy Armor
    assert base[14] == 25   # Mysticism
    assert base[5] == 20    # Long Blade
    assert base[23] == 20   # Marksman
    assert base[9] == 20    # Enchant
    assert base[16] == 20   # Alchemy
    assert base[22] == 15   # Short Blade
    assert base[12] == 10   # Illusion
    assert base[15] == 10   # Restoration
    assert base[17] == 10   # Unarmored
    assert base[8] == 10    # Athletics
    assert base[21] == 10   # Light Armor
    listed = {10, 11, 13, 6, 3, 14, 5, 23, 9, 16, 22, 12, 15, 17, 8, 21}
    for i in range(27):
        if i not in listed:
            assert base[i] == 5


@pytest.mark.data
def test_player_magicka_math(store):
    p = st.build_player(store, "Dark Elf", False, "Battlemage", "Fay")
    assert p.magicka[0] == pytest.approx(1.0 * 50 + 0.5 * 50)


@pytest.mark.data
def test_caius_cosades(store):
    p = st.npc(store, "caius cosades")
    assert p is not None
    assert p.level == 25
    assert [a[0] for a in p.attributes] == [90, 59, 66, 100, 100, 54, 64, 40]
    assert p.health[0] == 201
    assert p.magicka[0] == 118
    assert p.fatigue[0] == 310


@pytest.mark.data
def test_mudcrab(store):
    p = st.creature(store, "mudcrab")
    assert p is not None
    assert p.level == 1
    assert [a[0] for a in p.attributes] == [15, 15, 0, 15, 6, 15, 75, 30]
    assert p.health[0] == 15
    assert p.magicka[0] == 5
    assert p.fatigue[0] == 400


@pytest.mark.data
def test_round_ieee_754():
    assert st.round_ieee_754(2.5) == 2
    assert st.round_ieee_754(3.5) == 4
    assert st.round_ieee_754(2.4) == 2
    assert st.round_ieee_754(2.6) == 3
    assert st.round_ieee_754(-0.5) == 0


@pytest.mark.data
def test_autocalc_fargoth(store):
    # Manual hand-calculation from the ESM records (Wood Elf, Commoner, level 2):
    # attributes STR,INT,WP,AGI,SPD,END,PER,LCK = [31, 41, 31, 51, 54, 41, 52, 40]
    # (race [30,40,30,50,50,30,40,40] -> +10 PER/END -> +modifier-sum round/cap 100)
    # health = floor(0.5*(31+41)) + 5*(2-1) = 36 + 5 = 41 (multiplier 3+1 Stealth+1 Endurance)
    # magicka = 2.0 * 41 (fNPCbaseMagickaMult) = 82.0; fatigue = 31+31+51+41 = 154
    # skills: base 0; +10 secondary (18,19,20,22,0) and +25 primary (26,17,8,25,24);
    # then min(round(base + 5 + raceBonus + specBonus + 1*(major + spec)), 100)
    p = st.npc(store, "fargoth")
    assert p is not None
    assert p.level == 2
    assert [a[0] for a in p.attributes] == [31, 41, 31, 51, 54, 41, 52, 40]
    assert [s[0] for s in p.skills] == [
        16, 5, 5, 5, 5, 5, 5, 5, 31, 5, 5, 5, 5, 5, 5, 5, 10, 31, 22, 32, 26, 21, 22, 26, 36, 36, 36,
    ]
    assert p.health == [41, 41]
    assert p.magicka == [82, 82]
    assert p.fatigue == [154, 154]


@pytest.mark.data
def test_fixture_contains_player_and_records(fixture):
    assert fixture["player"]["race"] == "dark elf"
    assert fixture["player"]["female"] is False
    assert fixture["player"]["class"] == "battlemage"
    assert fixture["player"]["birthsign"] == "fay"
    assert len(fixture["npcs"]) > 800
    assert len(fixture["creatures"]) == 396  # unique CREA ids of Morrowind + Tribunal + Bloodmoon


@pytest.mark.data
def test_fixture_contains_autocalc_npcs(fixture):
    # 3041 NPC_ across Morrowind + Tribunal + Bloodmoon; fargoth is auto-calculated
    assert len(fixture["npcs"]) > 2900
    assert fixture["npcs"]["fargoth"]["attributes"] == [[31, 0], [41, 0], [31, 0], [51, 0], [54, 0], [41, 0], [52, 0], [40, 0]]
    junk = [n for n in fixture["notes"] if "no class" in str(n) or "no race" in str(n)]
    assert junk == []


@pytest.mark.data
def test_fixture_player_matches_live_build(store, fixture):
    p = st.build_player(store, "Dark Elf", False, "Battlemage", "Fay")
    entry = fixture["player"]
    assert entry["level"] == p.level
    assert entry["attributes"] == p.attributes
    assert entry["skills"] == p.skills
    assert entry["health"] == p.health
    assert entry["magicka"] == p.magicka
    assert entry["fatigue"] == p.fatigue


@pytest.mark.data
def test_fixture_caius_matches_live_build(store, fixture):
    p = st.npc(store, "caius cosades")
    entry = fixture["npcs"]["caius cosades"]
    assert entry["level"] == p.level
    assert entry["attributes"] == p.attributes
    assert entry["skills"] == p.skills
    assert entry["health"] == p.health
    assert entry["magicka"] == p.magicka
    assert entry["fatigue"] == p.fatigue


@pytest.mark.data
def test_fixture_mudcrab_matches_live_build(store, fixture):
    p = st.creature(store, "mudcrab")
    entry = fixture["creatures"]["mudcrab"]
    assert entry["level"] == p.level
    assert entry["attributes"] == p.attributes
    assert entry["health"] == p.health
    assert entry["magicka"] == p.magicka
    assert entry["fatigue"] == p.fatigue
