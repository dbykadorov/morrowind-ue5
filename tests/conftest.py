from pathlib import Path

import pytest

REPO = Path(__file__).resolve().parents[1]


@pytest.fixture(scope="session")
def project_paths():
    from paths import load_paths

    return load_paths(REPO)


@pytest.fixture(scope="session")
def data_dir(project_paths):
    if not (project_paths.data_dir / "Morrowind.esm").is_file():
        pytest.skip("Morrowind Data Files not available")
    return project_paths.data_dir
