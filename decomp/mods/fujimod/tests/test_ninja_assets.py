"""Ninja asset plans track generated FujiMod build identity."""

import datetime
import os
import shutil
from pathlib import Path
import subprocess

import pytest

from decomp.tools import mod_ninja, mod_ninja_assets
from decomp.tools.ninja_audit import ENV as AUDIT_ENV
from decomp.tools.ninja_graph import NinjaWorkspace
from tools.release import version as release_version

DIRECTORY = Path(__file__).resolve().parents[1]


def _expected_version(date_epoch):
    date = datetime.datetime.fromtimestamp(
        int(date_epoch), datetime.timezone.utc).date().isoformat()
    environment = dict(os.environ, FUJIMOD_DATE=date)
    environment.pop("FUJIMOD_VERSION", None)
    return release_version.current(environment)


def _generate(workspace, target, journal, monkeypatch, date_epoch="0", revision=None):
    with monkeypatch.context() as environment:
        environment.setenv(AUDIT_ENV, str(journal))
        environment.delenv("FUJIMOD_DATE", raising=False)
        environment.delenv("FUJIMOD_VERSION", raising=False)
        environment.setenv("SOURCE_DATE_EPOCH", date_epoch)
        if revision is None:
            environment.delenv("FUJIMOD_SHA", raising=False)
        else:
            environment.setenv("FUJIMOD_SHA", revision)
        with workspace.locked() as run:
            bundle = mod_ninja_assets.register_assets(
                run, run.directory / "generated", DIRECTORY, target=target,
            )
            assert bundle is not None
            run.build(bundle.report)
            run.build(mod_ninja_assets.register_materialization(run, bundle))
    return bundle


def test_switching_revisions_updates_identity_without_moving_or_touching_headers(tmp_path, monkeypatch):
    if shutil.which("ninja") is None:
        pytest.skip("Ninja is not installed")
    target = mod_ninja.read(mod_ninja.TARGET_FILE)
    workspace = NinjaWorkspace(tmp_path / "ninja-state")
    headers = []
    for index, revision in enumerate(("abc1234", "def5678", "abc1234", "abc1234")):
        journal = tmp_path / f"audit-{index}"
        journal.mkdir()
        bundle = _generate(workspace, target, journal, monkeypatch, revision=revision)
        assert f"-{revision} 1970-01-01" in (bundle.directory / "build_info.c").read_text()
        header = bundle.directory / "fujimod_assets.generated.h"
        headers.append((header, header.stat().st_mtime_ns))
        assert bool(list(journal.glob("edge.*"))) == (index < 3)
    assert len(set(headers)) == 1


def test_build_identity_change_regenerates_assets_and_same_identity_is_warm(tmp_path, monkeypatch):
    if shutil.which("ninja") is None:
        pytest.skip("Ninja is not installed")

    target = mod_ninja.read(mod_ninja.TARGET_FILE)
    workspace = NinjaWorkspace(tmp_path / "ninja-state")
    revision = subprocess.run(
        ["git", "rev-parse", "--short=7", "HEAD"], cwd=DIRECTORY,
        check=True, capture_output=True, text=True,
    ).stdout.strip()
    initial_version = _expected_version("0")

    initial_journal = tmp_path / "initial-audit"
    initial_journal.mkdir()
    initial = _generate(workspace, target, initial_journal, monkeypatch)
    initial_info = (initial.directory / "build_info.c").read_text()
    initial_rle = (initial.directory / "fujimod_assets.generated.c").read_bytes()
    assert f"X70 {initial_version}-{revision} 1970-01-01" in initial_info
    assert list(initial_journal.glob("edge.*"))

    warm_journal = tmp_path / "warm-audit"
    warm_journal.mkdir()
    warm = _generate(workspace, target, warm_journal, monkeypatch)
    assert warm.directory == initial.directory
    assert (warm.directory / "build_info.c").read_text() == initial_info
    assert not list(warm_journal.glob("edge.*"))

    changed_journal = tmp_path / "changed-audit"
    changed_journal.mkdir()
    changed = _generate(workspace, target, changed_journal, monkeypatch, date_epoch="86400")
    changed_info = (changed.directory / "build_info.c").read_text()
    changed_version = _expected_version("86400")
    assert changed.directory != initial.directory
    assert f"X70 {changed_version}-{revision} 1970-01-02" in changed_info
    assert changed_info != initial_info
    assert (changed.directory / "fujimod_assets.generated.c").read_bytes() == initial_rle
    assert list(changed_journal.glob("edge.*"))
