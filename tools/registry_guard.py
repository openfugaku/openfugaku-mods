"""Check that tests leave the firmware registry's shared records unchanged.

`firmware_registry.load` and `entries` return the one record each process
keeps for a firmware. A test that assigns into it changes that firmware for
every later test in the same pytest worker, which then fails far from the
cause and only in some test orders. The root conftest.py runs `check_records`
after each test module, so the module that changed a record fails.
"""
import functools

from tools import firmware_registry as registry


class ChangedRecords(AssertionError):
    pass


def _tracked(records):
    """The records of firmware/; prepared viewer candidates come and go while tests run."""
    candidates = str(registry.ROOT / ".tools")
    return {name: entry for name, entry in records.items()
            if not str(entry.get("_dir", "")).startswith(candidates)}


@functools.cache
def _recorded(root, firmware):
    """Every record as the manifests on disk state them, read once per process."""
    return _tracked(registry._read_entries(root, firmware))


@functools.cache
def _recorded_one(name, root, firmware):
    return registry._read_named(name, root, firmware)


def check_records():
    """Refuse changed shared records, after dropping them so later tests read them again."""
    key = (str(registry.ROOT), str(registry.FIRMWARE))
    if key not in registry._ENTRIES:
        return
    found = _tracked(registry._ENTRIES[key])
    if registry._ENTRIES[key].complete:
        recorded = _recorded(registry.ROOT, registry.FIRMWARE)
    else:
        # Only some records were read: check those, and read no others for it.
        recorded = {name: record for name in found
                    if (record := _recorded_one(name, registry.ROOT, registry.FIRMWARE)) is not None}
    if found == recorded:
        return
    changed = sorted(name for name in found.keys() | recorded.keys()
                     if found.get(name) != recorded.get(name))
    registry.forget()
    raise ChangedRecords(
        f"This module changed the shared firmware record of {', '.join(changed)}. "
        "firmware_registry.load() returns one record per process: change a copy.deepcopy() of it.")
