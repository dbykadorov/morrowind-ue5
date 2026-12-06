import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
from scripts.verify_bsa import compare_name_lists


def test_compare():
    game_names = ["a.txt", "b.txt", "c.txt"]
    bsatool_names = ["a.txt", "b.txt", "d.txt"]
    game_hashes = {"a.txt": "111", "b.txt": "222", "c.txt": "333"}
    # sample hashes for overlapping names
    sample_hashes = {"a.txt": "111", "b.txt": "999"}
    missing, extra, differ = compare_name_lists(game_names, bsatool_names, game_hashes, sample_hashes)
    assert missing == 1  # d.txt missing in game
    assert extra == 1  # c.txt extra in game
    assert differ == 1  # b.txt differs


if __name__ == "__main__":
    test_compare()
    print("OK")
