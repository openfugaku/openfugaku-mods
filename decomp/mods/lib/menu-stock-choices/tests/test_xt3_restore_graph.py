"""lib/menu-stock-choices on the X-T3 5.11 (X-Processor 4): a choice saved in FUJIMOD/SETTINGS.JSN is
restored at boot (../stock_choices.c, ../README.md "Start").

On X-Processor 4, lib/event's xp4/boot.c delivers the boot events, FM_BootSettings enrollment
included, from a late-start entry. Late-start entries link in name order, so this library's own
late start runs first, with no choice enrolled; FM_BootScreenOn starts the section instead. Before
that, the section never started there: no choice was saved or restored (X-T4 2.12 camera,
2026-11-29).

One cold boot of a production SD card with noise-reduction, whose FUJIMOD/SETTINGS.JSN names
LUMA NR OFF: before any key, the choice is restored and current, and no enrollment or settings
error is recorded.

    .venv/bin/python -m pytest decomp/mods/lib/menu-stock-choices/tests/test_xt3_restore_graph.py -v
"""
import json
from pathlib import Path

import pytest

from decomp.tools import mod_ninja_xpp

MODS = Path(__file__).resolve().parents[3]
FIRMWARE = 'xt3-511'
SPECS = ('fujimod', str(MODS / 'noise-reduction'))
REQUEST = mod_ninja_xpp.Request(SPECS, region='located-0', target=FIRMWARE, require_all=True)
SETTINGS = 'FUJIMOD/SETTINGS.JSN'
LUMA_OFF = 10                       # noise-reduction xp4's first extra key (LUMA NR OFF)
RESTORE_INSTRUCTIONS = 3_000_000_000

pytestmark = [pytest.mark.ninja_build(REQUEST), pytest.mark.timeout(3600)]


def _available():
    from decomp.tools import mod_sd_card_a7
    from tools import firmware_registry as registry
    try:
        entry = registry.load(FIRMWARE)
        registry.source_path(entry)
        build_cpu, build_toolchain, _ = mod_sd_card_a7.toolchain_modules()
        cpu = build_cpu.for_firmware(entry)
        tools = build_toolchain.resolve(cpu.toolchain, registry.ROOT, None)
        build_toolchain.verify_host_tools(cpu.toolchain, registry.ROOT, tools.root)
    except (OSError, KeyError, ValueError) as error:
        return str(error)
    return None


@pytest.fixture(scope='module')
def camera(tmp_path_factory):
    if reason := _available():
        pytest.skip(reason)
    from emulator.viewer.camera_catalog import CameraCatalog
    from emulator.viewer.xt3_511.card import CardBuild
    from tools.sd_boot import xp4_mods
    work = tmp_path_factory.mktemp('xt3-stock-choices')
    mods, card = work / 'mods', work / 'card'
    xp4_mods.request_build(FIRMWARE, list(SPECS), mods)
    xp4_mods.compose_sd_card(FIRMWARE, mods, card, packing='packed', variant='production', sd_card_read='rom')
    catalog = CameraCatalog.load(FIRMWARE)
    inventory = CardBuild.load(card, mods, firmware_id=catalog.data['firmware_id'],
                               firmware_sha256=catalog.data['firmware_sha256'])
    document = json.dumps({'stock_choices': {'current': {'values': [
        {'setting': 'noise_reduction', 'value': 'luma_off'}]}}}).encode()
    return catalog.implementation('camera')(inventory, work / 'run', catalog=catalog,
                                            card_files={SETTINGS: document})


def test_saved_choice_is_restored_at_boot(camera):
    camera.wait_until(lambda: camera.mod_value('x70_stock_choices_restored') >= 1,
                      'the SETTINGS.JSN stock choice restored', instruction_limit=RESTORE_INSTRUCTIONS)
    assert camera.mod_value('x70_stock_choices_restored') == 1
    assert (camera.mod_value('nr_xt3_enabled'), camera.mod_value('nr_xt3_value')) == (1, LUMA_OFF)
    assert camera.mod_value('x70_mod_settings_status') == 0
    assert camera.mod_value('xpp_menu_stock_status') == 0
    assert camera.mode() == camera.catalog.modes['record'], camera.state()
