"""Read-only settings codecs supplied by the shared Ninja asset producer."""
from pathlib import Path


def request() -> Path:
    # A test declaring ninja_build(SettingsCodecsRequest()) has the bundle
    # built before it starts; reuse it instead of entering Ninja again
    # inside the test's time limit.
    from tools.sd_v2_build import settings_codecs
    return settings_codecs()
