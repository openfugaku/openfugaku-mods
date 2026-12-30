"""Construct the host facade for a Rust-prepared catalog configuration."""

import hashlib
import json

from emulator.boards.profile import ResolvedProfile, thaw
from tools import firmware_registry
from tools.emulator.prepare.catalog_board import RuntimeBoard


def make_board(*, profile: ResolvedProfile, clock_seconds_2000: int | None = None) -> RuntimeBoard:
    """Open one resolved run; runtime choices live in its configuration."""
    if not isinstance(profile, ResolvedProfile):
        raise TypeError("profile must be a resolved native configuration")
    return RuntimeBoard(profile, clock_seconds_2000=clock_seconds_2000)


def native_profile(firmware_id: str, *, overlays=()) -> ResolvedProfile:
    """Prepare the firmware's registered run configuration; unregistered firmware is refused."""
    return firmware_registry.emulator_profile(firmware_registry.load(firmware_id), overlays=tuple(overlays))


def prepared_sha256(profile: ResolvedProfile) -> str:
    """Digest of the native-prepared configuration, the identity host tools record."""
    return hashlib.sha256(json.dumps(thaw(profile.prepared), sort_keys=True).encode()).hexdigest()
