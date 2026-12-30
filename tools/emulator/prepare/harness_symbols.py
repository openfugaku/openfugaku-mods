"""Lazy corpus labels and function ranges for private caller preparation."""
import bisect
import functools
from tools import firmware_registry as registry


@functools.lru_cache(maxsize=None)
def _corpus_rows(firmware_id="x70-110"):
    from tools import function_bounds
    result = []
    for row in function_bounds.read(registry.load(firmware_id), "main"):
        ranges = tuple((int(lo, 16), int(hi, 16) + 1) for lo, hi in
                       (item.split("-") for item in row.body_ranges.split(",")))
        result.append((row.entry, row.name, ranges))
    return result


@functools.lru_cache(maxsize=None)
def _corpus_by_entry(firmware_id="x70-110"):
    return {entry: ranges for entry, _, ranges in _corpus_rows(firmware_id)}


@functools.lru_cache(maxsize=None)
def _corpus_entries(firmware_id="x70-110"):
    names = {}
    for entry, name, _ in _corpus_rows(firmware_id):
        names.setdefault(name, []).append(entry)
    return names


@functools.lru_cache(maxsize=None)
def _corpus_index(firmware_id="x70-110"):
    spans = sorted((lo, hi, entry, name) for entry, name, ranges in _corpus_rows(firmware_id) for lo, hi in ranges)
    return [span[0] for span in spans], spans


def corpus_function(pc, firmware_id="x70-110"):
    """``(entry, name)`` of the corpus function whose body contains ``pc``, or None."""
    starts, spans = _corpus_index(firmware_id)
    index = bisect.bisect_right(starts, pc) - 1
    # Bodies do not overlap in the corpus; look back a few spans for safety.
    for lo, hi, entry, name in spans[max(0, index - 3):index + 1][::-1]:
        if lo <= pc < hi:
            return entry, name
    return None


class CorpusSymbols:
    def __init__(self, firmware_id):
        self.firmware_id = firmware_id

    def entries(self, name):
        return _corpus_entries(self.firmware_id).get(name, [])

    def ranges(self, entry):
        return _corpus_by_entry(self.firmware_id).get(entry)

    def containing(self, address):
        return corpus_function(address, self.firmware_id)
