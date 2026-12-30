"""Stream physical RAM snapshots and compare them without retaining full spans in memory."""

import hashlib
from contextlib import ExitStack
from pathlib import Path

import numpy as np

CHUNK_SIZE = 4 * 1024 * 1024


def subtract_ranges(left, right):
    """Return the portions of sorted disjoint half-open intervals absent from right."""
    def validate(rows):
        previous_end = None
        normalized = []
        for row in rows:
            if (len(row) != 2 or any(not isinstance(value, int) or isinstance(value, bool)
                                      for value in row)):
                raise ValueError('ranges must contain integer (start, end) pairs')
            start, end = row
            if start < 0 or end <= start or (previous_end is not None and start < previous_end):
                raise ValueError('ranges must be sorted, disjoint, and nonempty')
            normalized.append((start, end))
            previous_end = end
        return normalized

    left = validate(left)
    right = validate(right)
    result = []
    right_index = 0
    for start, end in left:
        cursor = start
        while right_index < len(right) and right[right_index][1] <= cursor:
            right_index += 1
        index = right_index
        while index < len(right) and right[index][0] < end:
            cover_start, cover_end = right[index]
            if cursor < cover_start:
                result.append((cursor, min(cover_start, end)))
            cursor = max(cursor, cover_end)
            if cursor >= end:
                break
            index += 1
        if cursor < end:
            result.append((cursor, end))
        right_index = index
    return result


def snapshot(board, base, size, path):
    """Write a physical RAM span to a sparse file and return its extent and SHA-256."""
    if base < 0 or size < 0:
        raise ValueError('RAM base and size must be nonnegative')
    path = Path(path)
    path.parent.mkdir(parents=True, exist_ok=True)
    digest = hashlib.sha256()
    with path.open('wb') as output:
        offset = 0
        while offset < size:
            chunk = bytes(board.read_physical(base + offset, min(CHUNK_SIZE, size - offset)))
            if len(chunk) != min(CHUNK_SIZE, size - offset):
                raise ValueError('physical RAM read returned a short chunk')
            digest.update(chunk)
            if chunk.count(0) != len(chunk):
                output.seek(offset)
                output.write(chunk)
            offset += len(chunk)
        output.truncate(size)
    return dict(base=base, size=size, bytes=size, path=str(path), sha256=digest.hexdigest())


def _allowed_name(start, end, intervals):
    matches = [name for low, high, name in intervals if low <= start and end <= high]
    return matches[0] if len(matches) == 1 else None


def _append_range(ranges, start, end, intervals, *, merge_start=False):
    boundaries = sorted({start, end, *(point for low, high, _ in intervals
                                       for point in (low, high) if start < point < end)})
    for low, high in zip(boundaries, boundaries[1:]):
        allowed = _allowed_name(low, high, intervals)
        if (merge_start and low == start and ranges and ranges[-1]['end'] == low
                and ranges[-1]['allowed'] == allowed):
            ranges[-1]['end'] = high
        else:
            ranges.append(dict(start=low, end=high, allowed=allowed))


def compare(board, record, allowed, *, capture=None):
    """Compare a live RAM span to its snapshot, optionally capturing it in the same pass."""
    base, size = record['base'], record['size']
    intervals = []
    for row in allowed:
        if len(row) != 3:
            raise ValueError('allowed ranges must be [start, end, name] triples')
        low, high, name = row
        if low < 0 or high <= low or not isinstance(name, str) or not name:
            raise ValueError('allowed ranges need a valid half-open extent and name')
        intervals.append((low, high, name))
    intervals.sort()

    ranges = []
    old_digest = hashlib.sha256()
    new_digest = hashlib.sha256()
    differing_bytes = 0
    capture_path = None if capture is None else Path(capture)
    with ExitStack() as stack:
        old_file = stack.enter_context(Path(record['path']).open('rb'))
        capture_file = None
        if capture_path is not None:
            capture_path.parent.mkdir(parents=True, exist_ok=True)
            capture_file = stack.enter_context(capture_path.open('wb'))
        offset = 0
        while offset < size:
            amount = min(CHUNK_SIZE, size - offset)
            old = old_file.read(amount)
            if len(old) != amount:
                raise ValueError('RAM snapshot is shorter than its declared extent')
            new = bytes(board.read_physical(base + offset, amount))
            if len(new) != amount:
                raise ValueError('physical RAM read returned a short chunk')
            old_digest.update(old)
            new_digest.update(new)
            if capture_file is not None and new.count(0) != len(new):
                capture_file.seek(offset)
                capture_file.write(new)
            if old == new:
                offset += amount
                continue
            different = (np.frombuffer(old, dtype=np.uint8) !=
                         np.frombuffer(new, dtype=np.uint8))
            differing_bytes += int(np.count_nonzero(different))
            # Convert transitions to runs in NumPy; a large unequal firmware
            # unit must not cause a Python iteration for each byte.
            edges = np.flatnonzero(np.diff(different.astype(np.int8), prepend=0, append=0))
            boundaries = {point for low, high, _ in intervals for point in (low, high)}
            for start, end in zip(edges[::2], edges[1::2]):
                _append_range(ranges, base + offset + int(start), base + offset + int(end),
                              intervals, merge_start=(start == 0 and offset > 0 and
                                                      base + offset not in boundaries))
            offset += amount
        if old_file.read(1):
            raise ValueError('RAM snapshot is longer than its declared extent')
        if capture_file is not None:
            capture_file.truncate(size)
    old_sha256 = old_digest.hexdigest()
    if old_sha256 != record['sha256']:
        raise ValueError('RAM snapshot SHA-256 differs from its record')

    # Runs that touch at a chunk boundary are one contiguous difference range.
    # _append_range has already merged runs with the same allowed classification.
    outside_bytes = sum(row['end'] - row['start'] for row in ranges if row['allowed'] is None)
    result = dict(base=base, size=size, bytes=size, old_sha256=old_sha256,
                  new_sha256=new_digest.hexdigest(), ranges=ranges,
                  differing_bytes=differing_bytes, outside_bytes=outside_bytes)
    if capture_path is not None:
        result['captured'] = dict(base=base, size=size, bytes=size,
                                  path=str(capture_path), sha256=result['new_sha256'])
    return result
