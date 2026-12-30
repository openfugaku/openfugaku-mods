"""Selected-body photometry data contracts, independent of display renderers.

These contracts qualify table inputs only. They do not authorize a renderer,
playback hook, module target, or camera execution.
"""
from hashlib import sha256
from pathlib import Path
import struct

from decomp.mods.lib.resources.stock_choice_inputs import StockInputError
from tools import function_bounds, stock_facts
from tools.bringup.locators.firmware_image import FirmwareImage
from tools import firmware_registry as registry

ROOT = Path(__file__).resolve().parents[6]

END = 0x7ffffffe
SETTING = 'UI_SETP_PHOTOMETRYMODE'
TARGETS = {'x70-110': 0x280, 'xe2-411': 0x27d, 'xe2s-111': 0x27d}
# Full native prefixes: three original rows and their original terminator.
PREFIXES = {
    'ui_photometry_conversion': (64, '823c7889aeff891074861f87f7ff25f7077559b3f6746350be9259a11ae837f7'),
    'ui_photometry_availability': (384, 'fd314a3b57d08de9bb1afeebe05d279c43eacf610ca5d73f0ed84823f6736998'),
    'ui_photometry_compatibility_keys': (16, '9a303c4e1d10f3fef5d98c3b409f99e2da86a87632d8057deab2fda339167486'),
    'ui_photometry_compatibility_rules': (16, '4ff5703bbe611c102a82f8223b67acc7df23c151ecee2cc3f50ae18aa4bbc423'),
}
MENUS = (
    ('ui_photometry_picker_node', 'ui_photometry_children', 'ui_photometry_records', 1, 0),
    ('ui_photometry_fn_picker_node', 'ui_photometry_children', 'ui_photometry_records', 0x8f, 4),
    ('ui_photometry_q_picker_node', 'ui_photometry_q_children', 'ui_photometry_q_records', 0xad, 11),
)


def setting_code(stock):
    codes = [code for code, name in stock.setting_names.items() if name == SETTING]
    if len(codes) != 1:
        raise StockInputError(f'{stock.firmware_id}: photometry setting code is not located')
    return codes[0]


def _read(stock, address, size):
    raw = stock.read(address, size)
    if len(raw) != size:
        raise StockInputError('Truncated selected photometry input')
    return raw


def _address(stock, name):
    address = stock.symbol(name)
    if not isinstance(address, int) or address <= 0 or address % 4:
        raise StockInputError('Invalid selected photometry address: ' + name)
    return address


SCALAR_SETTERS = {'x70-110': {'entry': 9418520, 'input_state': 13266160, 'sha256': '7c3d583e7983ef2250cac94a0761ebb33eac0254ecc8cc81283cf37a6907893a'}, 'xe2-411': {'entry': 9415208, 'input_state': 13365508, 'sha256': '4283b7c995e08b5b10f611c745a485847d4773eb041498334fffb152dbfdfcef'}, 'xe2s-111': {'entry': 9415424, 'input_state': 13401604, 'sha256': '208294852834a10fb113539ff6303e567baf4e75e2ea87a4891d07527f7ea2ce'}}


def checked_scalar(stock):
    """Only photometry's consumed uint32 scalar, from its complete native setter."""
    if stock.firmware_id not in SCALAR_SETTERS:
        raise StockInputError('No checked consumed photometry scalar: ' + stock.firmware_id)
    pin = SCALAR_SETTERS[stock.firmware_id]
    image = FirmwareImage(stock.firmware_id)
    entry = stock.symbol('ui_input_set_photometry')
    state = stock.symbol('ui_input_settings')
    if (entry != pin['entry'] or state != pin['input_state']
            or image.function_ranges(entry) != ((entry, entry + 112),)
            or sha256(image.read(entry, 112)).hexdigest() != pin['sha256']):
        raise StockInputError('Consumed photometry complete native setter changed')
    words = image.words(entry, 28)
    def immediate(word):
        return ((word >> 16) & 15) << 12 | (word & 4095)
    for offset in (0x0c, 0x60):
        low, high = words[offset//4:offset//4+2]
        if ((low & 0xfff0f000) != 0xe3003000
                or (high & 0xfff0f000) != 0xe3403000
                or (immediate(low) | (immediate(high) << 16)) != state):
            raise StockInputError('Consumed photometry native input bank changed')
    if (words[0] != 0xe92d4830 or words[0x14//4] != 0xe593002c
            or words[0x68//4] != 0xe583402c or words[0x6c//4] != 0xe8bd8830):
        raise StockInputError('Consumed photometry native load/store ABI changed')
    return dict(entry=entry,bytes=112,sha256=pin['sha256'],input_state=state,
                offset=0x2c,width=4,address=state+0x2c)


def checked_tables(stock):
    """Return actual native table values plus a bounded target-origin receipt."""
    if stock.firmware_id not in TARGETS:
        raise StockInputError('No qualified photometry data contract: ' + stock.firmware_id)
    setting = setting_code(stock)
    if setting != TARGETS[stock.firmware_id]:
        raise StockInputError('Selected photometry enum differs from checked native contract')
    values, prefixes, slots, menus = {}, {}, {}, {}
    for name, (size, digest) in PREFIXES.items():
        address = _address(stock, name)
        raw = _read(stock, address, size)
        if sha256(raw).hexdigest() != digest:
            raise StockInputError('Selected photometry full prefix changed: ' + name)
        values[name] = list(struct.unpack('<' + str(size // 4) + 'I', raw))
        prefixes[name] = dict(address=address, bytes=size, sha256=digest)
    for name in ('conversion', 'availability'):
        table = _address(stock, 'ui_photometry_' + name)
        slot = _address(stock, 'ui_photometry_' + name + '_slot')
        if int.from_bytes(_read(stock, slot, 4), 'little') != table:
            raise StockInputError('Selected photometry slot points elsewhere: ' + name)
        slots[name] = dict(address=slot, target=table)
    # Keep native key order and sentinels explicit, independently of extension count.
    if values['ui_photometry_conversion'] != [
            0, END, 0, 3, 1, END, 1, 4, 2, END, 2, 1, *([65535] * 4)]:
        raise StockInputError('Native photometry conversion keys or sentinel changed')
    if values['ui_photometry_availability'][::24] != [0, 1, 2, END]:
        raise StockInputError('Native photometry availability keys or sentinel changed')
    if (values['ui_photometry_compatibility_keys'] != [8, 0, 1, 2]
            or values['ui_photometry_compatibility_rules'] != [0, END, 0, 0]):
        raise StockInputError('Native photometry compatibility keys changed')
    for node_name, children_name, records_name, namespace, kind in MENUS:
        node = _address(stock, node_name)
        words = struct.unpack('<9I', _read(stock, node, 36))
        children, records = _address(stock, children_name), _address(stock, records_name)
        if (words[:5] != (namespace, kind, setting, 7, 0)
                or words[6:8] != (children, records)):
            raise StockInputError('Selected photometry picker role changed: ' + node_name)
        raw_children = _read(stock, children, 32)
        if raw_children != struct.pack('<8I', 0, 0, 1, 0, 2, 0, END, 0):
            raise StockInputError('Selected photometry native choice keys changed: ' + node_name)
        raw_records = _read(stock, records, 96)
        menus[node_name] = dict(address=node, namespace=namespace, setting=setting,
            children=children, records=records, keys=[0, 1, 2],
            descriptor_sha256=sha256(_read(stock, node, 36)).hexdigest(),
            children_sha256=sha256(raw_children).hexdigest(),
            records_sha256=sha256(raw_records).hexdigest())
    proof = dict(kind='checked-native-photometry-data', firmware_id=stock.firmware_id,
        firmware_sha256=stock.entry['source']['sha256'], setting=setting,
        setting_name=SETTING, prefixes=prefixes, slots=slots, menus=menus,
        renderer_admission=False, scalar=checked_scalar(stock))
    return values, proof


def origin(stock, requested):
    """Identity, never a renderer/feature qualification or borrowed target enum."""
    if requested in TARGETS and stock.firmware_id != requested:
        raise StockInputError('Qualified photometry target cannot use reference fallback')
    return dict(firmware_id=stock.firmware_id, setting=setting_code(stock),
                reference_fallback=stock.firmware_id != requested)


def input_paths(firmware_id):
    """Declare selected bytes for the existing managed asset graph.

    Other bodies keep their existing explicit catalog-reference behavior; this
    helper neither reads nor newly requires their prepared mapped artifacts.
    """
    if firmware_id not in TARGETS:
        return ()
    entry = registry.load(firmware_id)
    mapped = registry.mapped_manifest(entry)
    paths = [Path(__file__), ROOT/'tools/bringup/locators/firmware_image.py', entry['_dir'] / 'firmware.json', stock_facts.firmware_file(entry, 'facts.json'),
             ROOT / 'decomp/mods/targets' / (firmware_id + '.json'),
             registry.unit_path(entry, 'mapped') / 'manifest.json',
             *function_bounds.input_files(entry),
             Path(function_bounds.__file__),
             *(ROOT / section['file'] for section in mapped['sections'])]
    rom = stock_facts.registered_ledger_file(entry, 'bootrom/rom.json')
    if rom.is_file():
        paths.append(rom)
    return tuple(dict.fromkeys(paths))
