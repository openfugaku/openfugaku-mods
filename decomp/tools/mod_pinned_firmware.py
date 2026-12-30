"""The one firmware a diagnostic or candidate mod is written for.

These mods patch or probe checked bytes of a single camera firmware. Each kind
names it where it already pins those bytes, so no "targets" key is needed:

- `recovery_diagnostic.firmware_sha256`, the original update it edits;
- the only key of `candidate_regions`;
- `diagnostic_firmware`, for an offline diagnostic, which edits no firmware.
"""
from tools import firmware_registry as registry


def pinned_firmware(meta):
    """This manifest's firmware id, or None for a mod that pins none; ValueError when it is not exactly one."""
    found = set()
    if 'recovery_diagnostic' in meta:
        digest = meta['recovery_diagnostic'].get('firmware_sha256')
        found.add(_by_digest(digest))
    if 'candidate_regions' in meta:
        regions = meta['candidate_regions']
        if not isinstance(regions, dict) or len(regions) != 1:
            raise ValueError('candidate_regions must name exactly one firmware')
        found.update(regions)
    if 'diagnostic_firmware' in meta:
        firmware = meta['diagnostic_firmware']
        if not isinstance(firmware, str) or not firmware:
            raise ValueError('diagnostic_firmware must be one firmware id')
        found.add(firmware)
    if 'diagnostic_entry' in meta and 'diagnostic_firmware' not in meta:
        raise ValueError('an offline diagnostic must name its diagnostic_firmware')
    if len(found) > 1:
        raise ValueError(f'mod is pinned to different firmware: {", ".join(sorted(found))}')
    return found.pop() if found else None


def _by_digest(digest):
    matches = [name for name, entry in registry.entries().items()
               if digest and entry.get('source', {}).get('sha256') == digest]
    if len(matches) != 1:
        raise ValueError('recovery_diagnostic.firmware_sha256 must be one registered firmware')
    return matches[0]


def firmware_scope(meta):
    """The firmware ids a mod is limited to, or None when any body may build it."""
    if 'targets' in meta:
        return list(meta['targets'] or ())
    pinned = pinned_firmware(meta)
    return None if pinned is None else [pinned]
