"""Select the checked stock ABI implementation for the settings apply gate."""
import argparse
from hashlib import sha256
import json
from pathlib import Path
import sys

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[4]

from decomp.mods.lib.resources.stock_choice_inputs import StockInputError, StockInputs
from tools import stock_facts
from tools import firmware_registry


X70_ENTRY_WORD = 0xe92d4df0
XT1_ENTRY_WORD = 0xe92d49f0
X30_ENTRY_WORD = 0xe92d49f8
FRAME_SETUP_WORD = 0xe28db01c
# X-Pro1 3.82 (EXR Processor Pro): both the entry push (0xe92d49f0) and the +4
# frame setup (add fp,sp,#0x18) differ from X70's, so the gate hooks the +4
# instruction with its own paired target word rather than the shared X70 word.
XPRO1_ENTRY_WORD = 0xe92d49f0
XPRO1_FRAME_SETUP_WORD = 0xe28db018
X70_COMPATIBLE_TARGETS = frozenset({
    # X100T 1.11 ui_apply_setting 0x10810bc enters with the X70 push 0xe92d4df0.
    'x70-110', 'xe2-411', 'xe2s-111', 'xt10-131', 'x100t-111',
})
TEMPLATES = {
    **{firmware_id: 'settings_apply_gate_x70.inc.S'
       for firmware_id in X70_COMPATIBLE_TARGETS},
    'xt1-552': 'settings_apply_gate_xt1.inc.S',
    'x30-103': 'settings_apply_gate_x30.inc.S',
    'xpro1-382': 'settings_apply_gate_exrpro.inc.S',
}
IDENTITY_FIELDS = (
    'name', 'firmware', 'firmware_sha256', 'unit', 'stock_units',
    'symbol_map', 'layout_map', 'settings_processor',
)


class ApplyGateError(ValueError):
    """The selected firmware lacks checked settings-apply gate evidence."""


def _add_mapped_inputs(stock, ranges, inputs):
    """Pin mapped bytes used by a selected apply entry or structural proof."""
    manifest = firmware_registry.mapped_manifest(stock.entry)
    for section in manifest['sections']:
        start = section['address']
        end = start + section['size']
        if not any(start < high and low < end for low, high in ranges):
            continue
        path = ROOT / section['file']
        try:
            actual = sha256(path.read_bytes()).hexdigest()
        except OSError as error:
            raise ApplyGateError(
                f'{stock.firmware_id}: mapped apply evidence is unavailable: {section["file"]}'
            ) from error
        if actual != section['sha256']:
            raise ApplyGateError(
                f'{stock.firmware_id}: mapped apply evidence hash differs: {section["file"]}'
            )
        inputs[str(path.relative_to(ROOT))] = actual


def _hash_ranges(stock, ranges):
    digest = sha256()
    for low, high in ranges:
        digest.update(stock.read(low, high - low))
    return digest.hexdigest()


def _verify_xt1_apply(stock, source):
    return _verify_structural_apply(stock, source, 'X-T1', dict(
        x70_expected_entry_word=X70_ENTRY_WORD, xt1_entry_word=XT1_ENTRY_WORD, compatible=False,
        limitation='The X70 hook verifier rejects the changed entry instruction.'), XT1_ENTRY_WORD)


def _verify_x30_apply(stock, source):
    """X30's entry push differs from X70's, but its +4 frame setup is equal;
    the X30 template hooks that instruction after the stock push."""
    ranges = _verify_structural_apply(stock, source, 'X30', dict(
        x70_expected_entry_word=X70_ENTRY_WORD, target_entry_word=X30_ENTRY_WORD, compatible=False,
        frame_setup_word=FRAME_SETUP_WORD,
        limitation='The X70 hook verifier rejects the changed entry instruction; '
                   'the frame-setup instruction at +4 is recorded separately.'), X30_ENTRY_WORD)
    if (stock.word(stock.symbol('ui_apply_setting') + 4) != FRAME_SETUP_WORD
            or source.word(source.symbol('ui_apply_setting') + 4) != FRAME_SETUP_WORD):
        raise ApplyGateError('X30 apply gate frame-setup instruction differs from X70')
    return ranges


def _verify_xpro1_apply(stock, source):
    """X-Pro1's entry push and its +4 frame setup both differ from X70's; the
    gate hooks the +4 instruction with its paired target word (0xe28db018) and
    runs after the stock push."""
    ranges = _verify_structural_apply(stock, source, 'X-Pro1', dict(
        x70_expected_entry_word=X70_ENTRY_WORD, target_entry_word=XPRO1_ENTRY_WORD, compatible=False,
        frame_setup_word=XPRO1_FRAME_SETUP_WORD,
        limitation='The X70 hook verifier rejects the changed entry instruction; '
                   'the frame-setup instruction at +4 is recorded separately.'), XPRO1_ENTRY_WORD)
    if (stock.word(stock.symbol('ui_apply_setting') + 4) != XPRO1_FRAME_SETUP_WORD
            or source.word(source.symbol('ui_apply_setting') + 4) != FRAME_SETUP_WORD):
        raise ApplyGateError('X-Pro1 apply gate frame-setup instruction differs from its recorded words')
    return ranges


def _verify_structural_apply(stock, source, label, expected_abi, entry_word):
    symbols = (stock.document.get('facts', {}).get('mod_symbols', {})
               .get('value', {}).get('symbols', {}))
    fact = symbols.get('ui_apply_setting', {})
    evidence = fact.get('evidence', {})
    if evidence.get('locator') != 'setting_apply.structural' or fact.get('grade') != 'weak':
        raise ApplyGateError(f'{label} apply gate requires its recorded structural locator fact')
    source_pin = evidence.get('source', {}).get('pin', {})
    target_pin = evidence.get('target', {}).get('pin', {})
    source_contract = evidence.get('source', {}).get('contract', {})
    target_contract = evidence.get('target', {}).get('contract', {})
    hook_abi = evidence.get('hook_abi', {})
    try:
        source_address = source_pin['address']
        source_ranges = [tuple(pair) for pair in source_pin['ranges']]
        target_address = target_pin['address']
        target_ranges = [tuple(pair) for pair in target_pin['ranges']]
    except (KeyError, TypeError):
        raise ApplyGateError(f'{label} apply gate locator has incomplete pinned ranges') from None
    if (source_pin.get('firmware') != 'x70-110' or source_pin.get('unit') != 'main'
            or source_address != source.symbol('ui_apply_setting')
            or source_contract.get('entry') != source_address
            or source_contract.get('ranges') != [list(pair) for pair in source_ranges]
            or source_pin.get('sha256') != _hash_ranges(source, source_ranges)):
        raise ApplyGateError(f'{label} apply gate locator source pin no longer matches X70 stock')
    if (target_pin.get('firmware') != stock.firmware_id or target_pin.get('unit') != 'main'
            or target_address != stock.symbol('ui_apply_setting')
            or target_contract.get('entry') != target_address
            or target_contract.get('ranges') != [list(pair) for pair in target_ranges]
            or target_pin.get('sha256') != _hash_ranges(stock, target_ranges)):
        raise ApplyGateError(f'{label} apply gate locator target pin no longer matches selected stock')
    if (hook_abi != expected_abi
            or target_contract.get('frame_push') != entry_word
            or stock.word(target_address) != entry_word):
        raise ApplyGateError(f'{label} apply gate lacks its exact recorded entry ABI evidence')
    return source_ranges, target_ranges


def _select(target):
    if not isinstance(target, dict):
        raise ApplyGateError('Apply gate selection requires an explicit target manifest')
    firmware_id = target.get('firmware')
    if not isinstance(firmware_id, str) or firmware_id not in TEMPLATES \
            or target.get('name') != firmware_id:
        raise ApplyGateError('No checked settings apply gate implementation for selected target')
    try:
        stock = StockInputs(firmware_id)
        registered = firmware_registry.load(firmware_id)
    except (KeyError, OSError, ValueError) as error:
        raise ApplyGateError(f'{firmware_id}: registered apply gate inputs unavailable: {error}') from error
    if (any(target.get(field) != stock.target.get(field) for field in IDENTITY_FIELDS)
            or target != stock.target
            or target.get('firmware_sha256') != registered['source']['sha256']):
        raise ApplyGateError('Selected apply gate target differs from its registered target identity')
    try:
        address = stock.symbol('ui_apply_setting')
    except StockInputError as error:
        raise ApplyGateError(f'{firmware_id}: ui_apply_setting is unresolved: {error}') from error
    if firmware_id in ('xt1-552', 'x30-103', 'xpro1-382'):
        try:
            source = StockInputs('x70-110')
            verify = {'xt1-552': _verify_xt1_apply, 'x30-103': _verify_x30_apply,
                      'xpro1-382': _verify_xpro1_apply}[firmware_id]
            source_ranges, target_ranges = verify(stock, source)
        except (KeyError, TypeError, OSError, ValueError) as error:
            if isinstance(error, ApplyGateError):
                raise
            raise ApplyGateError(f'{firmware_id} apply gate evidence is incomplete: {error}') from error
        # The structural apply fact does not prove XT1 leaves the reserved mod
        # span unused: the bounded dispatcher forwards larger IDs to a profile
        # helper. The XT1 template therefore routes only registered mod IDs and
        # leaves the rest on the native path; its entry hook names both words,
        # and the site verifier checks the target's against stock.
        ranges_by_firmware = {source: source_ranges, stock: target_ranges}
    else:
        if stock.word(address) != X70_ENTRY_WORD:
            raise ApplyGateError(
                f'{firmware_id}: mapped ui_apply_setting entry is not X70-compatible'
            )
        source = StockInputs('x70-110')
        if source.symbol('ui_apply_setting') != 0x01082800 or source.word(0x01082800) != X70_ENTRY_WORD:
            raise ApplyGateError('Registered X70 settings apply source entry changed')
        ranges_by_firmware = {source: [(0x01082800, 0x01082804)],
                              stock: [(address, address + 4)]}
    inputs = {}
    for selected_stock, ranges in ranges_by_firmware.items():
        inputs.update(selected_stock.inputs)
        registry_file = selected_stock.entry['_dir'] / 'firmware.json'
        inputs[str(registry_file.relative_to(ROOT))] = sha256(registry_file.read_bytes()).hexdigest()
        _add_mapped_inputs(selected_stock, ranges, inputs)
    template_name = TEMPLATES[firmware_id]
    template = HERE / template_name
    if not template.is_file():
        raise ApplyGateError(f'Apply gate source template is missing: {template_name}')
    inputs[str(template.relative_to(ROOT))] = sha256(template.read_bytes()).hexdigest()
    return template, inputs


def _translate_form(target):
    """The facts input when the target's located SETTINGS_TRANSLATE form is
    translate: such a body hooks ui_apply_setting in gates.c instead."""
    firmware_id = target.get('firmware') if isinstance(target, dict) else None
    try:
        entry = firmware_registry.load(firmware_id)
    except (KeyError, OSError, TypeError, ValueError):
        return None
    path = stock_facts.firmware_file(entry, 'facts.json')
    if not path.is_file():
        return None
    data = path.read_bytes()
    layouts = json.loads(data).get('facts', {}).get('mod_layouts') or {}
    field = ((layouts.get('value') or {}).get('fields') or {}).get('SETTINGS_TRANSLATE') or {}
    if field.get('status') != 'reviewed' or (field.get('constants') or {}).get('FORM') != 1:
        return None
    return {str(path.relative_to(ROOT)): sha256(data).hexdigest()}


def generate(out, target):
    """Write one selected, checked apply-gate assembly source and its inputs."""
    out = Path(out)
    out.mkdir(parents=True, exist_ok=True)
    if (inputs := _translate_form(target)) is not None:
        (out / 'settings_apply_gate.generated.S').write_text(
            f'/* Generated for registered target {target["name"]}: translate form; '
            'gates.c hooks ui_apply_setting. */\n')
        return inputs
    template, inputs = _select(target)
    source = (f'/* Generated for registered target {target["name"]}; do not edit. */\n'
              + template.read_text())
    (out / 'settings_apply_gate.generated.S').write_text(source)
    return inputs


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--out', type=Path, required=True)
    parser.add_argument('--target', type=Path, required=True)
    parser.add_argument('--inputs', type=Path, required=True)
    args = parser.parse_args()
    target = json.loads(args.target.read_text())
    try:
        inputs = generate(args.out, target)
    except ApplyGateError as error:
        sys.stderr.write(json.dumps(dict(kind='target-input', message=str(error))))
        raise SystemExit(78)
    args.inputs.write_text(json.dumps(inputs, sort_keys=True, indent=2) + '\n')


if __name__ == '__main__':
    main()
