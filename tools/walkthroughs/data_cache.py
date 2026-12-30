"""Which walkthroughs boot with checked data caches (decomp/mods/CROSS_CORE.md, "Emulator").

EXR II's two cores keep private L1 data caches that are not coherent. FujiMod's data-cache model follows each
core's L1 over named physical ranges and refuses the access that meets another core's dirty or stale line. Every
walkthrough of an EXR II image build whose linked mods run code on core 1 (an FM_CORE1_CODE record or a still stage
core 1 runs) boots with that model over the mods' cached writable storage (decomp.tools.mod_checked_storage). The
build decides; no guide declares it. A guide that never photographs is checked too: core 1 runs mod code from boot
(event dispatch), and the cost is only host time."""
from functools import cache
from pathlib import Path

PROCESSOR = 'exr2'


def checked_storage(processor, elf_bytes):
    """The physical ranges a run on `processor` of the linked mods checks, or () when it checks none."""
    from decomp.tools import mod_checked_storage
    if processor != PROCESSOR or not mod_checked_storage.core1_work(elf_bytes):
        return ()
    return tuple(mod_checked_storage.ranges(elf_bytes))


def processor(firmware_id):
    """The catalog SoC of the body a firmware runs on."""
    from tools import catalog_records
    return catalog_records.body(catalog_records.firmware_records()[firmware_id][1]['body_id'])['soc_id']


def build_storage(inventory):
    """The checked ranges of a walkthrough inventory's build. Only image builds load the mods at their linked
    addresses before the first instruction; stock and runtime builds are not checked."""
    manifest = inventory.manifest
    if manifest.get('mode') != 'image' or processor(manifest['target']) != PROCESSOR:
        return ()
    elf = Path(inventory.build) / 'mods.elf'
    if not elf.is_file():
        raise ValueError(f'An EXR II image build links mods.elf, which checked data caches read: {elf}')
    status = elf.stat()
    return _storage(str(elf.resolve()), status.st_mtime_ns, status.st_size)


@cache
def _storage(path, modified, size):
    return checked_storage(PROCESSOR, Path(path).read_bytes())
