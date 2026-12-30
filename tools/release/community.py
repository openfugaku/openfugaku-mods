"""Community builds: a contributor's own SD boot v2 build of their branch.

A community build carries its publisher's GitHub username. The camera shows it
under the version in live view, and the build overlay starts ON, so nobody can
mistake the build for a Fujimod release.
"""
from __future__ import annotations

import os
import re

BUILDER_ENV = "FUJIMOD_BUILDER"
# What a community build may publish: SD boot v2, which holds no stock firmware
# code. A processor's mode joins once `community_check` can start its SD card in
# the emulator and read the username in live view.
IMAGE_MODES = ("sd-boot-v2", "xpp-sd-boot-v2", "xp4-sd-boot-v2-manual")
# GitHub usernames: letters, digits and hyphens, at most 39 characters.
LOGIN = re.compile(r"[A-Za-z0-9](?:[A-Za-z0-9-]{0,38})")


def validate_login(login) -> str:
    if not isinstance(login, str) or not LOGIN.fullmatch(login):
        raise ValueError(f"Not a GitHub username: {login!r}")
    return login


def builder(environ=None) -> str | None:
    """The publisher whose community build this is, or None for every other build."""
    login = (os.environ if environ is None else environ).get(BUILDER_ENV)
    return validate_login(login) if login else None


def environment(environ=None) -> tuple[tuple[str, str], ...]:
    """The publisher as declared Ninja generator environment; empty for other builds."""
    login = builder(environ)
    return ((BUILDER_ENV, login),) if login else ()


def selection(value: dict, login: str) -> dict:
    """`value` as `login`'s community build: the build overlay starts ON."""
    validate_login(login)
    if "fujimod" not in value["mods"]:
        raise ValueError(f"{value.get('target')}: a community build needs the fujimod mod, which shows its username")
    options = {owner: dict(flags) for owner, flags in value.get("options", {}).items()}
    options["fujimod"] = {**options.get("fujimod", {}), "FM_BUILD_OVERLAY_DEFAULT": 1}
    return dict(value, options=options, builder=login)
