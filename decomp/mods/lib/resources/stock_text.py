"""Stock caption text IDs per body, proven from firmware bytes; no execution.

Text resource IDs differ per body (X70 1.10 ISO 0x522, X30 1.03 0x4e1).
The English language table pair of a body and the X70 reference is the one
menu_captions.english selects by shared role-root captions; any X70 caption
maps to the target caption with identical string bytes.
"""
import struct

import numpy as np

from decomp.mods.lib.resources.stock_choice_inputs import StockInputError

REFERENCE = 'x70-110'


def _text(raw, base, table, resource):
    """Caption units of one record, read as the stock loader maps the table at base."""
    record = table + resource * 8
    if record + 8 > len(raw) or not 1 <= raw[record + 2] <= 8:
        return None
    metrics = struct.unpack_from('<I', raw, record + 4)[0] - base + table
    if not 0 <= metrics <= len(raw) - 4:
        return None
    text = struct.unpack_from('<I', raw, metrics)[0] - base + table
    if not 0 <= text <= len(raw) - 2:
        return None
    # Search in C, but accept terminators only at UTF-16 unit boundaries.
    end = min(len(raw), text + 1024)
    terminator = raw.find(b'\0\0', text, end)
    while terminator >= 0 and (terminator - text) & 1:
        terminator = raw.find(b'\0\0', terminator + 1, end)
    if terminator < 0:
        return None
    count = (terminator - text) // 2
    return struct.unpack_from(f'<{count}H', raw, text)


def _tables(raw, base, resources):
    """Raw table offsets where the anchors resolve to distinct non-empty strings."""
    found = []
    first = resources[0]
    first_record = first * 8 + 2
    stop = len(raw) - max(resources) * 8 - 8
    # Filter aligned candidates in bounded batches before decoding captions.
    # The first record's metrics pointer must resolve inside the image.
    count = (stop + 3) // 4
    batch_size = 262144
    image = np.frombuffer(raw, dtype=np.uint8)
    for start in range(0, count, batch_size):
        size = min(batch_size, count - start)
        offset = start * 4
        lengths = np.frombuffer(raw, dtype=np.uint8, count=size * 4,
                                offset=first_record + offset)[::4]
        pointers = np.frombuffer(raw, dtype='<u4', count=size,
                                 offset=first_record + offset + 2).astype(np.int64)
        tables = np.arange(start, start + size, dtype=np.int64) * 4
        metrics = pointers - base + tables
        candidates = np.flatnonzero((lengths >= 1) & (lengths <= 8)
                                    & (metrics >= 0) & (metrics <= len(raw) - 4))
        # Every anchor must have a valid record length. Check all of them
        # before chasing pointers or decoding any strings.
        for resource in resources[1:]:
            lengths = image[tables[candidates] + resource * 8 + 2]
            candidates = candidates[(lengths >= 1) & (lengths <= 8)]
        # Decode the metrics pointer and reject empty or out-of-image text
        # before entering Python for the remaining candidates.
        positions = metrics[candidates]
        text_pointer = sum(image[positions + byte].astype(np.int64) << (8 * byte)
                           for byte in range(4))
        text = text_pointer - base + tables[candidates]
        valid = (text >= 0) & (text <= len(raw) - 2)
        candidates, text = candidates[valid], text[valid]
        candidates = candidates[(image[text] != 0) | (image[text + 1] != 0)]
        for candidate in candidates:
            table = int(tables[candidate])
            first_text = _text(raw, base, table, first)
            if not first_text:
                continue
            texts = [first_text]
            seen = {first_text}
            for resource in resources[1:]:
                text = _text(raw, base, table, resource)
                if not text or text in seen:
                    break
                texts.append(text)
                seen.add(text)
            else:
                found.append((table, texts))
    return found


class Captions:
    """The English language tables of a body and the X70 reference.

    target and reference are locator corpora (tools.bringup.locators.corpus);
    reference defaults to the X70 1.10 corpus sharing the target's families.
    """

    def __init__(self, target, reference=None):
        from tools.bringup.locators import menu_captions
        from tools.bringup.locators.corpus import Corpus
        if reference is None:
            reference = (target if target.entry['id'] == REFERENCE
                         else Corpus(REFERENCE, families=target.families))
        try:
            tables = menu_captions.english(target, reference)
            ours, theirs = menu_captions.language(target), menu_captions.language(reference)
        except (ValueError, LookupError, OSError) as error:
            raise StockInputError(f"{target.entry['id']}: stock captions need the English language "
                                  f'table pair: {error}') from error
        self.raw, self.base, self.table = ours['raw'], ours['base'], tables['table']
        self.ref_raw, self.ref_base, self.ref_table = theirs['raw'], theirs['base'], tables['reference_table']
        self.shared = tables['shared']

    @staticmethod
    def _copies(raw, base, table, units, header=None):
        count = 0
        while 1 <= raw[table + count * 8 + 2] <= 8:
            count += 1
        return [resource for resource in range(count) if _text(raw, base, table, resource) == units
                and (header is None or raw[table + resource * 8:table + resource * 8 + 4] == header)]

    def match(self, resource, *, record=False):
        """Target ID with the reference caption's bytes.

        A caption the target carries once is that copy, however many copies the
        reference carries. Several target copies keep the reference caption's
        rank, so their counts must agree. With record, copies must also repeat
        the reference caption's catalog record (advance and variants).
        """
        units = _text(self.ref_raw, self.ref_base, self.ref_table, resource)
        if not units:
            raise ValueError(f'Reference caption {resource:#x} is empty')
        header = None
        if record:
            start = self.ref_table + resource * 8
            header = self.ref_raw[start:start + 4]
        reference = self._copies(self.ref_raw, self.ref_base, self.ref_table, units, header)
        target = self._copies(self.raw, self.base, self.table, units, header)
        if not target:
            raise ValueError(f'Caption {resource:#x} has no target copy'
                             + (' with its catalog record' if record else ''))
        if len(target) == 1:
            return target[0], dict(reference=resource, copies=target)
        if len(reference) != len(target):
            raise ValueError(f'Caption {resource:#x} copies differ: {len(reference)} vs {len(target)}')
        return target[reference.index(resource)], dict(reference=resource, copies=target)

    def proof(self):
        return dict(tables=dict(target=self.table, reference=self.ref_table), shared=self.shared)
