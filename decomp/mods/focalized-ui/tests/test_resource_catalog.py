"""One stock boot checks every named text, glyph and vector identity."""
from hashlib import sha256
import json
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest

from emulator.viewer.catalog_resources import CatalogResources
from emulator.viewer.x70_110.walkthrough import X70Camera
from tools import corpus
from tools.walkthroughs.stock.inventory import StockInventory


FACTS = Path(__file__).resolve().parents[1] / 'assets/resources-x70-110.json'


def _compare(name, actual, expected):
    for field, value in expected.items():
        assert actual[field] == value, (
            f'{name}.{field}: expected {value!r}, got {actual[field]!r}')


def _check_encoding(facts, resources, output):
    encoding = {name: int(entry['id'], 16) for name, entry in facts['encoding'].items()}
    caption = facts['encoding']['CAPTION_LAST']
    assert resources.text(encoding['CAPTION_LAST']) == (caption['english_text'], ())

    # Execute the stock dispatch boundary without catalog state or callees.
    from tools.emulator.prepare.harness import FirmwareHarness

    harness = FirmwareHarness(firmware=facts['firmware_id'], sections=('overlay48',),
                              ram_fixture=(), patches=(), payloads=(), fetch_guard=True)
    calls = []
    try:
        for resource, kind in ((encoding['CAPTION_LAST'], 1),
                               (encoding['CAPTION_LAST'] + 1, 0)):
            result = harness.call(resources.symbols['ov48b_classify_resource'], [resource],
                                  max_instructions=1000, record_stores=True)
            calls.append(result)
            assert result['returned'] and not result['failure'], result
            assert result['return_value'] == kind
    finally:
        (output / 'resource-classification.json').write_text(json.dumps(calls, indent=2) + '\n')
        harness.board.close()

    font = resources.font
    byte_glyphs = [font.glyph(code) for code in range(
        encoding['BYTE_GLYPH_FIRST'], encoding['BYTE_GLYPH_LAST'] + 1)]
    records = b''.join(glyph.code.to_bytes(2, 'little') + glyph.record
                       for glyph in byte_glyphs if glyph is not None)
    expected = facts['encoding']['BYTE_GLYPH_FIRST']
    assert sum(glyph is not None for glyph in byte_glyphs) == expected['page_glyph_count']
    assert sha256(records).hexdigest() == expected['page_records_sha256']
    assert encoding['GLYPH_FIRST'] <= encoding['BYTE_GLYPH_FIRST']
    assert encoding['BYTE_GLYPH_LAST'] <= encoding['ICON_LAST'] <= encoding['GLYPH_LAST']
    assert encoding['GLYPH_LAST'] == (1 << 16) - 1
    assert all(encoding['GLYPH_FIRST'] <= code <= encoding['ICON_LAST']
               for code in font.glyphs if code >= encoding['GLYPH_FIRST'])
    assert encoding['VECTOR_TAG_MASK'] == ((1 << 32) - 1) ^ encoding['GLYPH_LAST']
    assert all(resource & encoding['VECTOR_TAG_MASK'] == encoding['VECTOR_TAG']
               for resource in resources.vectors)


def _check_resource_identities(facts, output):
    inventory = StockInventory(facts['firmware_id'])
    assert inventory.manifest['firmware_sha256'] == facts['firmware_sha256']
    camera = X70Camera(inventory, output, catalog=inventory.camera_catalog)
    try:
        camera._prepare_english()
        resources = camera._menu_references().resources
        assert isinstance(resources, CatalogResources)
        _check_encoding(facts, resources, output)
        failures = []
        for name, expected in facts['resources'].items():
            qualified = 'resources.' + name
            try:
                text, glyphs = resources.text(int(expected['id'], 16))
                _compare(qualified, {
                    'english_text': text,
                    'glyphs': [f'U+{glyph:04X}' for glyph in glyphs],
                }, {field: expected[field] for field in ('english_text', 'glyphs')})

            except (AssertionError, ValueError, KeyError, TypeError) as error:
                failures.append(f'{qualified}: {error}')

        font = resources.font
        for section in ('key_glyphs', 'badge_glyphs'):
            for name, expected in facts[section].items():
                qualified = section + '.' + name
                try:
                    glyph = font.glyph(int(expected['id'], 16))
                    assert glyph is not None, f'{qualified}: stock font glyph is missing'
                    _compare(qualified, {
                        'code_point': f'U+{glyph.code:04X}',
                        'record_offset': hex(glyph.record_offset),
                        'record_sha256': sha256(glyph.record).hexdigest(),
                        'program_size': len(glyph.program),
                        'program_sha256': sha256(glyph.program).hexdigest(),
                    }, {field: value for field, value in expected.items() if field != 'id'})
                except (AssertionError, ValueError, KeyError, TypeError) as error:
                    failures.append(f'{qualified}: {error}')

        vectors = resources.vectors
        for name, expected in {
                **{'key_vectors.' + name: entry for name, entry in facts['key_vectors'].items()},
                **{'vectors.' + name: entry for name, entry in facts['vectors'].items()},
        }.items():
            qualified = name
            try:
                vector = vectors[int(expected['id'], 16)]
                data = vector.read(resources.image)
                _compare(qualified, {
                    'width': vector.width,
                    'height': vector.height,
                    'kind': vector.kind,
                    'data_address': hex(vector.pointer),
                    'data_size': len(data),
                    'data_sha256': sha256(data).hexdigest(),
                }, {field: value for field, value in expected.items() if field != 'id'})
            except (AssertionError, ValueError, KeyError, TypeError) as error:
                failures.append(f'{qualified}: {error}')

        assert not failures, 'Stock resource identities differ:\n' + '\n'.join(failures)
    finally:
        camera.board.close()


class ResourceCatalogTests(unittest.TestCase):
    # The font locator reads the generated function-family index, which CI does not build.
    @unittest.skipUnless(corpus.INDEX.is_file(), f'needs {corpus.INDEX.name}: run tools/corpus.py build')
    def test_named_resource_identities_match_stock_catalog(self):
        facts = json.loads(FACTS.read_text())
        output = FACTS.parents[1] / 'out/tests/resource-catalog'
        output.mkdir(parents=True, exist_ok=True)
        with TemporaryDirectory(prefix='stock-', dir=output) as directory:
            _check_resource_identities(facts, Path(directory))
