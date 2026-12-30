"""C5931 (Milbeaut EV9XES ARM926EJ-S) profile resolution."""
from emulator.boards.profile import ProfileError, ROOT, freeze
from tools import firmware_registry as registry
from tools.emulator.prepare.firmware_profile import ResolvedProfile


def resolve(entry, soc, body, raw, refs, root, *, firmware=None):
    if entry['cpu']['arch'] != 'arm32' or soc['runtime_abi'] != 'c5931-arm926-v1':
        raise ProfileError('Incompatible C5931 processor/body/update')
    manifest = registry.mapped_manifest(entry)
    firmware = firmware or {}
    return ResolvedProfile(
        entry['id'], None, freeze(soc), freeze(body), freeze(firmware),
        freeze(dict(manifest, sections=manifest['sections'], overlay_banks=[])),
        b'', root, boot_inputs=freeze(dict(reference_files=refs))
    )
