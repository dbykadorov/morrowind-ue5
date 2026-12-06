"""Stage convert, meshes: NIF from game files -> GLB in the cache, through Blender."""
from __future__ import annotations

import hashlib
import json
import subprocess
from pathlib import Path

from paths import ProjectPaths

# Bump when blender_nif_to_glb.py changes its output, to invalidate cached GLBs.
CONVERTER_VERSION = 5
BLENDER_SCRIPT = Path(__file__).resolve().parent / "blender_nif_to_glb.py"
NO_RESULT = "error: no result from Blender"
TIMED_OUT = "error: Blender timed out"
NO_SIDECAR = "error: no material description written"
# A full scene converts in seconds; an hour means Blender hangs.
BLENDER_TIMEOUT_S = 3600
# One Blender process per batch: the whole island in one process would not fit the timeout.
BATCH_SIZE = 200


def model_cache_paths(paths: ProjectPaths, key: str) -> tuple[Path, Path]:
    return paths.nif_dir / key, (paths.meshes_dir / key).with_suffix(".glb")


def _meta_path(glb: Path) -> Path:
    return glb.with_suffix(".meta.json")


def sidecar_path(glb: Path) -> Path:
    """Material description written by the converter next to the GLB."""
    return glb.with_suffix(".materials.json")


def load_sidecar(glb: Path) -> dict:
    with open(sidecar_path(glb), encoding="utf-8") as f:
        return json.load(f)


def _read_meta(glb: Path) -> dict | None:
    meta = _meta_path(glb)
    try:
        with open(meta, encoding="utf-8") as f:
            return json.load(f)
    except (OSError, ValueError):
        return None


def converted_glb(paths: ProjectPaths, key: str) -> Path | None:
    """The GLB of a model, only if its last conversion succeeded (the meta file is the marker)
    and its material description is in place."""
    glb = model_cache_paths(paths, key)[1]
    complete = glb.is_file() and sidecar_path(glb).is_file() and _read_meta(glb) is not None
    return glb if complete else None


def _run_blender(batch: list[dict], paths: ProjectPaths, runner) -> dict[str, str]:
    """One Blender process over a batch of jobs; the status of each model by key."""
    job_file = paths.jobs_dir / "convert_meshes.json"
    result_file = paths.jobs_dir / "convert_meshes.result.json"
    job_file.write_text(json.dumps(batch, indent=1), encoding="utf-8")
    result_file.unlink(missing_ok=True)
    cmd = [
        str(paths.blender_exe), "--background", "--factory-startup", "-P", str(BLENDER_SCRIPT),
        "--", job_file.as_posix(), result_file.as_posix(),
    ]
    try:
        completed = runner(cmd, capture_output=True, text=True, errors="replace", timeout=BLENDER_TIMEOUT_S)
        log = (completed.stdout or "") + (completed.stderr or "")
        no_result = NO_RESULT
    except subprocess.TimeoutExpired:
        no_result = TIMED_OUT
        log = f"Blender timed out after {BLENDER_TIMEOUT_S} s"
    with open(paths.reports_dir / "convert_meshes.blender.log", "a", encoding="utf-8") as f:
        f.write(log)
    results = json.loads(result_file.read_text(encoding="utf-8")) if result_file.is_file() else {}
    return {item["key"]: results.get(item["key"], no_result) for item in batch}


def convert_models(keys, datafiles, paths: ProjectPaths, runner=subprocess.run) -> dict:
    report: dict = {"converted": [], "skipped": [], "missing": [], "failed": {}}
    job = []
    for key in keys:
        data = datafiles.read("meshes/" + key)
        if data is None:
            report["missing"].append(key)
            continue
        nif, glb = model_cache_paths(paths, key)
        meta = {"nif_sha1": hashlib.sha1(data).hexdigest(), "converter_version": CONVERTER_VERSION}
        if glb.is_file() and sidecar_path(glb).is_file() and _read_meta(glb) == meta:
            report["skipped"].append(key)
            continue
        nif.parent.mkdir(parents=True, exist_ok=True)
        nif.write_bytes(data)
        # A GLB from an earlier run must not survive a conversion that fails now.
        glb.unlink(missing_ok=True)
        _meta_path(glb).unlink(missing_ok=True)
        sidecar_path(glb).unlink(missing_ok=True)
        job.append(
            {
                "key": key,
                "nif": nif.as_posix(),
                "glb": glb.as_posix(),
                "materials": sidecar_path(glb).as_posix(),
                "meta": meta,
            }
        )
    if not job:
        return report

    paths.jobs_dir.mkdir(parents=True, exist_ok=True)
    paths.reports_dir.mkdir(parents=True, exist_ok=True)
    log = paths.reports_dir / "convert_meshes.blender.log"
    log.unlink(missing_ok=True)
    statuses: dict[str, str] = {}
    for start in range(0, len(job), BATCH_SIZE):
        statuses.update(_run_blender(job[start : start + BATCH_SIZE], paths, runner))
    for item in job:
        status = statuses.get(item["key"], NO_RESULT)
        glb = Path(item["glb"])
        if status == "ok" and glb.is_file() and not sidecar_path(glb).is_file():
            status = NO_SIDECAR
        if status == "ok" and glb.is_file():
            _meta_path(glb).write_text(json.dumps(item["meta"]), encoding="utf-8")
            report["converted"].append(item["key"])
        else:
            _meta_path(glb).unlink(missing_ok=True)
            report["failed"][item["key"]] = status
    return report
