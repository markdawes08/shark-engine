"""Populate only the locked audio headers, C sources and notices used by this target."""
from __future__ import annotations

import argparse
import hashlib
import io
import json
import os
from pathlib import Path, PurePosixPath
import re
import tarfile
import tempfile
import urllib.request

ROOT = Path(__file__).resolve().parents[1]
PACKAGES = {
    "miniaudio": ("mackron/miniaudio", "MIT-0", "LICENSE", ["MA_NO_DECODING", "MA_NO_ENCODING",
                   "MA_NO_RESOURCE_MANAGER", "MA_NO_WAV", "MA_NO_FLAC",
                   "MA_NO_MP3", "MA_NO_GENERATION"]),
    "dr_wav": ("mackron/dr_libs", "MIT-0", "LICENSE", ["DR_WAV_NO_STDIO"]),
    "libogg": ("xiph/ogg", "BSD-3-Clause", "COPYING", []),
    "libvorbis": ("xiph/vorbis", "BSD-3-Clause", "COPYING", []),
}


def entry(name: str) -> dict:
    repo, license_id, notice, defines = PACKAGES[name]
    data = json.loads((ROOT / "dependencies.lock.json").read_text(encoding="utf-8"))["dependencies"][name]
    commit = data["commit"]
    if (not re.fullmatch("[0-9a-f]{40}", commit)
            or data["archive_prefix"] != repo.split("/")[-1] + "-" + commit
            or data["url"] != f"https://codeload.github.com/{repo}/tar.gz/{commit}"
            or not re.fullmatch("[0-9a-f]{64}", data["sha256"])
            or not 0 < data["archive_bytes"] <= 5 * 1024 * 1024
            or data["license"] != license_id or data["license_files"] != [notice]
            or notice not in data["source_sha256"] or data["compile_definitions"] != defines
            or (name == "miniaudio" and (
                data["options"]["offline_definitions"] != ["MA_NO_DEVICE_IO"]
                or data["options"]["windows_client_definitions"] != [
                    "MA_ENABLE_ONLY_SPECIFIC_BACKENDS", "MA_ENABLE_WASAPI"]))
            or [patch["file"] for patch in data["patches"]] != (["lib/sharedbook.c"] if name == "libvorbis" else [])
            or data["transitive_dependencies"] != (["libogg"] if name == "libvorbis" else [])
            or data["options"]["upstream_cmake"] or data["options"]["linkage"] != "static"):
        raise ValueError(name + " dependency metadata requires an integration review")
    return data


def linked(path: Path) -> bool:
    return path.is_symlink() or (hasattr(path, "is_junction") and path.is_junction())


def archive_files(archive: Path, locked: dict) -> dict[str, bytes]:
    if linked(archive) or not archive.is_file() or archive.stat().st_size != locked["archive_bytes"]:
        raise ValueError("Missing, linked or size-mismatched audio archive")
    raw = archive.read_bytes()
    if hashlib.sha256(raw).hexdigest() != locked["sha256"]:
        raise ValueError("Audio archive SHA-256 differs from the dependency lock")
    expected = locked["source_sha256"]
    files = {}
    total = 0
    with tarfile.open(fileobj=io.BytesIO(raw), mode="r:gz") as tar:
        for i, member in enumerate(tar):
            path = PurePosixPath(member.name)
            total += member.size
            if (i >= 512 or member.size < 0 or total > 16 * 1024 * 1024
                    or not (member.isdir() or member.isfile()) or not path.parts
                    or path.parts[0] != locked["archive_prefix"] or ".." in path.parts
                    or "\\" in member.name or ":" in member.name):
                raise ValueError("Invalid or oversized audio archive member")
            key = path.relative_to(locked["archive_prefix"]).as_posix()
            if key not in expected or member.isdir():
                continue
            data = tar.extractfile(member).read(member.size + 1)
            if key in files or len(data) != member.size or hashlib.sha256(data).hexdigest() != expected[key]:
                raise ValueError("Audio archive member differs from the lock: " + key)
            files[key] = data
    if files.keys() != expected.keys():
        raise ValueError("Missing reviewed audio source or license")
    return files


def patch_codebook(build: Path, source: bytes, digest: str) -> None:
    before = b"word=i<<(32-c->dec_firsttablen);"
    patched = source.replace(before, b"word=(ogg_uint32_t)i<<(32-c->dec_firsttablen);")
    if source.count(before) != 1 or hashlib.sha256(patched).hexdigest() != digest:
        raise ValueError("Vorbis codebook patch differs from the lock")
    target = build / "shark-audio-patches" / "sharedbook.c"
    if linked(target.parent) or linked(target):
        raise ValueError("Linked Vorbis codebook patch")
    if not target.exists():
        target.parent.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(prefix=".audio-", dir=target.parent) as temp:
            candidate = Path(temp) / target.name
            candidate.write_bytes(patched)
            os.replace(candidate, target)
    if not target.is_file() or target.stat().st_size != len(patched) or target.read_bytes() != patched:
        raise ValueError("Generated Vorbis codebook source differs from the lock")


def populate(build: Path, name: str, archive: Path, download: bool = False) -> None:
    locked = entry(name)
    if linked(archive.parent) or linked(archive):
        raise ValueError("Linked audio archive path")
    if download and not archive.exists():
        archive.parent.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(prefix=".audio-", dir=archive.parent) as temp:
            candidate = Path(temp) / "archive"
            with urllib.request.urlopen(locked["url"], timeout=60) as response:
                candidate.write_bytes(response.read(locked["archive_bytes"] + 1))
            archive_files(candidate, locked)
            os.replace(candidate, archive)
    files = archive_files(archive, locked)
    for patch in locked["patches"]:
        patch_codebook(build, files[patch["file"]], patch["result_sha256"])
    target = build / "_deps" / (name + "-src")
    if linked(target.parent) or linked(target):
        raise ValueError("Linked audio source directory")
    if not target.exists():
        target.parent.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(prefix=".audio-", dir=target.parent) as temp:
            source = Path(temp) / "source"
            for key, data in files.items():
                (source / key).parent.mkdir(parents=True, exist_ok=True)
                (source / key).write_bytes(data)
            os.replace(source, target)
    for path in target.rglob("*"):
        if linked(path) or not (path.is_dir() or path.is_file()):
            raise ValueError("Linked or nonregular audio input")
        if path.is_file():
            key = path.relative_to(target).as_posix()
            data = files.pop(key, None)
            if data is None or path.stat().st_size != len(data) or path.read_bytes() != data:
                raise ValueError("Populated audio source differs: " + key)
    if files:
        raise ValueError("Incomplete populated audio source tree")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--name", choices=PACKAGES, required=True)
    parser.add_argument("--build", type=Path, required=True)
    parser.add_argument("--archive", type=Path, required=True)
    parser.add_argument("--download", action="store_true")
    args = parser.parse_args()
    try:
        populate(args.build, args.name, args.archive, args.download)
    except (KeyError, OSError, ValueError, tarfile.TarError) as exc:
        parser.error(str(exc))
