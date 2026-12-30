"""Controls settings start only after their native overlays are loaded."""
import os
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[4]
from decomp.mods.lib.tests import modtest


def test_binding_settings_start_after_overlays():
    build = modtest.shared('x70-release')
    manifest = modtest.load_manifest(build)
    inits = manifest['inits']
    entry = next(item for item in inits if item['name'] == 'bindings_boot')
    assert entry['event'] == 'FM_BootBackground', entry
    # Early defaults must not reach the live dial decoder or its UI actions.
    violations = [path for path in manifest['phase_violations']
                  if path.startswith('lib-bindings FM_BootSettings bindings_settings ')]
    assert not violations, violations[:3]
