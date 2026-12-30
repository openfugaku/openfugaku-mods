import struct

import pytest

from decomp.mods.lib.resources import stock_text


def _reference_tables(raw, base, resources):
    found = []
    for table in range(0, len(raw) - max(resources) * 8 - 8, 4):
        if not stock_text._text(raw, base, table, resources[0]):
            continue
        texts = [stock_text._text(raw, base, table, resource) for resource in resources]
        if all(texts) and len(set(texts)) == len(texts):
            found.append((table, texts))
    return found


def _write_record(raw, base, table, resource, metrics, text, value):
    record = table + resource * 8
    raw[record + 2] = 1
    struct.pack_into('<I', raw, record + 4, base + metrics - table)
    struct.pack_into('<I', raw, metrics, base + text - table)
    struct.pack_into('<HH', raw, text, value, 0)


def test_table_search_matches_linear_reference():
    base = 0x1000
    raw = bytearray(512)
    for table, metrics, text, values in (
        (0, 160, 192, (65, 66)),
        (32, 224, 256, (67, 68)),
    ):
        for resource, (metric_offset, text_offset, value) in enumerate(
            zip((metrics, metrics + 4), (text, text + 4), values)
        ):
            _write_record(raw, base, table, resource, metric_offset, text_offset, value)

    expected = _reference_tables(raw, base, [0, 1])
    assert stock_text._tables(raw, base, [0, 1]) == expected
    assert [table for table, _ in expected] == [0, 32]


def test_tables_come_from_the_menu_caption_language_pair(monkeypatch):
    from types import SimpleNamespace
    from tools.bringup.locators import menu_captions, corpus

    def body(firmware):
        return SimpleNamespace(entry=dict(id=firmware), families=None)

    languages = {'x30-103': dict(raw=b'target', base=0x60e8ec), stock_text.REFERENCE: dict(raw=b'x70', base=0x6103e0)}
    monkeypatch.setattr(corpus, 'Corpus', lambda firmware, families=None: body(firmware))
    monkeypatch.setattr(menu_captions, 'english', lambda target, reference: dict(
        table=0x174eb48, reference_table=0x175063c, shared=52, pair=(target.entry['id'], reference.entry['id'])))
    monkeypatch.setattr(menu_captions, 'language', lambda found: languages[found.entry['id']])

    captions = stock_text.Captions(body('x30-103'))

    assert (captions.raw, captions.base, captions.table) == (b'target', 0x60e8ec, 0x174eb48)
    assert (captions.ref_raw, captions.ref_base, captions.ref_table) == (b'x70', 0x6103e0, 0x175063c)
    assert captions.proof() == dict(tables=dict(target=0x174eb48, reference=0x175063c), shared=52)


def test_caption_terminator_alignment_and_length_limit():
    base, table, metrics, text = 0x1000, 0, 32, 64
    raw = bytearray(text + 1030)
    raw[2] = 1
    struct.pack_into('<I', raw, 4, base + metrics)
    struct.pack_into('<I', raw, metrics, base + text)

    # The zero bytes spanning two nonzero units are not a terminator.
    struct.pack_into('<HHH', raw, text, 1, 0x100, 0)
    assert stock_text._text(raw, base, table, 0) == (1, 0x100)

    struct.pack_into('<512H', raw, text, *([1] * 512))
    assert stock_text._text(raw, base, table, 0) is None
    struct.pack_into('<H', raw, text + 511 * 2, 0)
    assert stock_text._text(raw, base, table, 0) == (1,) * 511


def _captions(reference, target, reference_advances=(), target_advances=()):
    """Captions over two synthetic tables of one-unit texts at offset 0."""
    def table(values, advances):
        base, size = 0x1000, len(values) * 8
        raw = bytearray(size + len(values) * 8 + 8)
        for resource, value in enumerate(values):
            metrics = size + resource * 8
            _write_record(raw, base, 0, resource, metrics, metrics + 4, value)
        for resource, advance in enumerate(advances):
            struct.pack_into('<H', raw, resource * 8, advance)
        return bytes(raw), base
    captions = object.__new__(stock_text.Captions)
    (captions.ref_raw, captions.ref_base), (captions.raw, captions.base) = (
        table(reference, reference_advances), table(target, target_advances))
    captions.ref_table = captions.table = 0
    return captions


def test_caption_copies_keep_their_rank():
    captions = _captions((65, 66, 65), (66, 65, 67, 65))
    assert captions.match(0) == (1, dict(reference=0, copies=[1, 3]))
    assert captions.match(2) == (3, dict(reference=2, copies=[1, 3]))


def test_one_target_copy_matches_any_reference_copy():
    captions = _captions((65, 66, 65), (66, 65))
    assert captions.match(0) == (1, dict(reference=0, copies=[1]))
    assert captions.match(2) == (1, dict(reference=2, copies=[1]))


def test_missing_or_ambiguous_target_copies_are_refused():
    captions = _captions((65, 66, 67, 67), (65, 65, 67, 67, 67))
    with pytest.raises(ValueError, match='copies differ: 1 vs 2'):
        captions.match(0)
    with pytest.raises(ValueError, match='copies differ: 2 vs 3'):
        captions.match(2)
    with pytest.raises(ValueError, match='no target copy'):
        _captions((65,), (66,)).match(0)


def test_record_match_keeps_copies_with_the_reference_catalog_record():
    # Card-row ISO (advance 0x154) beside list-row copies the target carries
    # in a different number (X30: 7 reference vs 8 target ISO copies).
    captions = _captions((65, 65, 65), (65, 65, 65, 65), (0x190, 0x154, 0x1e0), (0x1e0, 0x190, 0x1e0, 0x154))
    with pytest.raises(ValueError, match='copies differ: 3 vs 4'):
        captions.match(1)
    assert captions.match(1, record=True) == (3, dict(reference=1, copies=[3]))
    assert captions.match(0, record=True) == (1, dict(reference=0, copies=[1]))
    with pytest.raises(ValueError, match='no target copy with its catalog record'):
        _captions((65,), (65,), (0x154,), (0x190,)).match(0, record=True)
