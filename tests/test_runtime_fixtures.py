"""The fixtures in git must be what Python produces now: C++ is checked against them."""
import filecmp
from pathlib import Path

import coords
import runtime_fixtures

FIXTURES = Path(__file__).resolve().parent / "fixtures" / "runtime"


def test_clamp_scale_and_cell_origin():
    assert coords.clamp_scale(0.3) == 0.5 and coords.clamp_scale(3.0) == 2.0 and coords.clamp_scale(1.2) == 1.2
    assert coords.cell_origin_ue(-2, -9) == coords.mw_to_ue_position((-2 * 8192.0, -9 * 8192.0, 0.0))


def test_player_yaw_faces_north_at_zero():
    # Morrowind actors face +Y (north) at rot_z = 0; Unreal yaw 0 faces +X, and Morrowind +Y is Unreal -Y.
    assert coords.player_yaw_ue(0.0) == -90.0
    assert coords.player_yaw_ue(90.0) == 0.0


def test_fixtures_in_git_are_current(tmp_path):
    written = runtime_fixtures.generate(tmp_path)
    assert written
    for path in written:
        relative = path.relative_to(tmp_path)
        assert filecmp.cmp(path, FIXTURES / relative, shallow=False), f"stale fixture {relative}: run tests/runtime_fixtures.py"
