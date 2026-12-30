"""Shared fixtures for the usb-debug xpp module tests.

`built` is one source build of the module through the SD-card builder; `card` is the composed,
service-free resident pair. The native full-firmware case reuses the same card instead of building
its own.
"""
import json
import io
from dataclasses import dataclass
from pathlib import Path

import pytest

FIRMWARE = 'xt20-211'
MODULE = Path(__file__).resolve().parents[1]


@dataclass(frozen=True)
class Built:
    manifest: dict
    region: bytes
    elf: bytes
    target: dict
    directory: Path

    @property
    def base(self):
        return int(self.manifest['regions'][0]['address'], 16)

    @property
    def symbols(self):
        """Region symbols from the build and stock bindings from the target."""
        return {**{name: int(value, 16) for name, value in self.target['symbols'].items()},
                **{name: int(value, 16) for name, value in self.manifest['symbols'].items()}}

    @property
    def end(self):
        return self.base + len(self.region)

    @property
    def text_end(self):
        """End of the linked `.text`: the only bytes a call may execute."""
        from elftools.elf.elffile import ELFFile

        section = ELFFile(io.BytesIO(self.elf)).get_section_by_name('.text')
        return section['sh_addr'] + section['sh_size']


def build(firmware):
    from decomp.tools import mod_ninja_xpp
    from tools.sd_boot import xpp_mods

    try:
        target = xpp_mods.load_target(firmware)
        directory = mod_ninja_xpp.build(mod_ninja_xpp.Request((MODULE,), target=firmware, region='located-0'))
        manifest = json.loads((directory / 'manifest.json').read_text())
    except (OSError, KeyError, ValueError) as error:
        pytest.fail(f'usb-debug-xpp cannot be built here: {error}')
    return Built(manifest, (directory / 'region.bin').read_bytes(),
                 (directory / 'mods.elf').read_bytes(), target, directory)


@pytest.fixture(scope='session')
def built():
    return build(FIRMWARE)


@pytest.fixture(scope='session')
def xt2_built():
    from tools import firmware_registry as registry

    entry = registry.load('xt2-441')
    source = registry.source_path(entry)
    if not source.is_file() or source.stat().st_size != entry['source']['size']:
        pytest.skip('requires the original X-T2 4.41 update')
    return build(entry['id'])


@pytest.fixture(scope='session')
def card(built, tmp_path_factory):
    from tools.sd_boot import xpp_mods

    output = tmp_path_factory.mktemp('usb-debug-card') / 'card'
    return {'record': xpp_mods.compose_card(FIRMWARE, built.directory, output), 'directory': output}
