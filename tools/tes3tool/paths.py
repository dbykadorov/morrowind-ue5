"""Project paths resolved from config/paths.json."""
from __future__ import annotations

import json
from dataclasses import dataclass
from pathlib import Path


class ConfigError(Exception):
    pass


@dataclass(frozen=True)
class ProjectPaths:
    repo: Path
    data_dir: Path
    cache_dir: Path
    blender_exe: Path
    ue_engine_dir: Path

    @property
    def uproject(self) -> Path:
        return self.repo / "unreal" / "MorrowindUE.uproject"

    @property
    def cells_dir(self) -> Path:
        return self.cache_dir / "cells"

    @property
    def nif_dir(self) -> Path:
        return self.cache_dir / "nif"

    @property
    def meshes_dir(self) -> Path:
        return self.cache_dir / "meshes"

    @property
    def textures_dir(self) -> Path:
        return self.cache_dir / "textures"

    @property
    def jobs_dir(self) -> Path:
        return self.cache_dir / "jobs"

    @property
    def reports_dir(self) -> Path:
        return self.cache_dir / "reports"


def repo_root() -> Path:
    return Path(__file__).resolve().parents[2]


def _resolve(repo: Path, value: str) -> Path:
    path = Path(value)
    return path if path.is_absolute() else repo / path


def load_paths(repo: Path | None = None) -> ProjectPaths:
    repo = Path(repo) if repo is not None else repo_root()
    config = repo / "config" / "paths.json"
    if not config.is_file():
        raise ConfigError(f"{config} not found: copy config/paths.example.json to config/paths.json")
    with open(config, encoding="utf-8") as f:
        raw = json.load(f)
    linked = repo / raw.get("runtime_root", "runtime") / "mw"
    configured = raw.get("morrowind_data_path", "")
    data_dir = linked if linked.is_dir() or not configured else _resolve(repo, configured)
    return ProjectPaths(
        repo=repo,
        data_dir=data_dir,
        cache_dir=_resolve(repo, raw.get("cache_dir", "runtime/cache")),
        blender_exe=_resolve(repo, raw.get("blender_path", "vendor/blender/blender.exe")),
        ue_engine_dir=_resolve(repo, raw.get("unreal_engine_dir", "C:/Program Files/Epic Games/UE_5.8")),
    )


def require_data_dir(paths: ProjectPaths) -> Path:
    if not (paths.data_dir / "Morrowind.esm").is_file():
        raise ConfigError(f"Morrowind.esm not found in {paths.data_dir}: check config/paths.json")
    return paths.data_dir


def require_blender(paths: ProjectPaths) -> Path:
    if not paths.blender_exe.is_file():
        raise ConfigError(f"Blender not found at {paths.blender_exe}: check blender_path in config/paths.json")
    return paths.blender_exe

