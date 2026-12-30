"""X-Processor Pro (X-T20) card backend for mod.py.

The build is decomp/tools/mod_sd_card_a7.py (shared with the X-Processor 4 backend,
decomp/tools/mod_xp4.py); this module is the X-Processor Pro body of it: the "xpp"
mod.json/lib.json sections, `-DXPP_TARGET=1`, the `xprocessor-pro-mods` CPU profile
(Arm GNU 13.2.Rel1: X-Processor Pro mods are new code, so they do not use the matching-build
profile the processor maps to), or `xprocessor-pro-mods-soft` for a target that declares
`"float_abi": "soft"`, and the SD card packer tools/sd_boot/xpp_mods.py.

The card's page tables make RAM above segment 7 execute-never: the boot memory setup
(0xceb528) maps everything from 0x1384000 up RW and execute-never, and only the seg7
loader later maps segment 7 itself RWX. The target's `card_words` edit the operands of
two of the setup's seven set_range calls (one is an empty range in stock), so the mod
region is RWX from the boot memory setup on. Hooks therefore may patch stock functions
that run during boot, as in an X70 image build.

No camera I/O.
"""
import json
import os
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]      # the repository root (decomp/tools/mod_xpp.py)

from decomp.tools import mod_sd_card_a7  # noqa: E402

MOD_CPU = 'xprocessor-pro-mods'


def mod_cpu(build_cpu, entry, *, target=None):
    """The mod build profile for an X-Processor Pro registry entry: soft float when the
    entry's mod target declares "float_abi": "soft"."""
    if target is None:
        target = json.loads(mod_sd_card_a7.target_path(entry["id"]).read_text())
    float_abi = target.get('float_abi', 'softfp')
    if float_abi not in ('soft', 'softfp'):
        raise ValueError(f'{entry["id"]}: "float_abi" must be "soft" or "softfp": {float_abi!r}')
    cpu = build_cpu.resolve(MOD_CPU + '-soft' if float_abi == 'soft' else MOD_CPU)
    if cpu.architecture != entry['cpu']['arch']:
        raise ValueError('mod CPU profile architecture differs from the registered firmware')
    return cpu


def boot(firmware_id, *, device_selector=None):
    """The sources that bind the boot events to the firmware's stock calls: the shared
    boot.S with the firmware's sites/<firmware>/xpp_boot_sites.h."""
    event = mod_sd_card_a7.LIBS / 'startup' / 'xpp' / 'arch' / 'arm32'
    sites = event / 'sites' / firmware_id
    selected = sites
    if device_selector is not None:
        if type(device_selector) is not int or device_selector < 1:
            raise ValueError(f'{firmware_id}: invalid XPP boot event device selector')
        selected = sites / f'device-{device_selector}'
        if not (selected / 'xpp_boot_sites.h').is_file():
            raise ValueError(f'{firmware_id}: no verified XPP boot event sites for device selector {device_selector}')
    elif not (sites / 'xpp_boot_sites.h').is_file():
        if any(sites.glob('device-*/xpp_boot_sites.h')):
            raise ValueError(f'{firmware_id}: XPP boot event delivery requires an explicit device selector')
        if os.environ.get('XPP_UNQUALIFIED_DRAFT_REGIONS') == firmware_id:
            print(f'WARNING: {firmware_id}: no verified XPP boot event sites; link with none', file=sys.stderr)
            return []
        raise ValueError(f'{firmware_id} has no verified XPP boot event sites')
    includes = [sites] if selected == sites else [selected, sites]
    return [('xpp-boot', event / 'boot.S', includes)]


BODY = mod_sd_card_a7.CardBody(
    label='X-Processor Pro', section_keys=('xpp',), target_define='-DXPP_TARGET=1',
    late_start_symbols=('xpp_settings_late_start',), cpu=mod_cpu,
    installer='tools.sd_boot.xpp_mods', boot=boot)


def mod_specification(spec, target_name=None):
    return mod_sd_card_a7.mod_specification(BODY, spec, target_name)


def resolve_libraries(specs, target_name=None, *, library_root=None):
    return mod_sd_card_a7.resolve_libraries(BODY, specs, target_name, library_root=library_root)


def linker_script(address, size, icons=(), ranges='', data_region=None, data_region_writable=False):
    return mod_sd_card_a7.linker_script(address, size, icons, BODY.late_start_symbols, ranges,
                                        data_region=data_region, data_region_writable=data_region_writable)
