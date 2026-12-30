"""Verify emitted bitmap-admission records against a fresh stock-checked plan."""
import hashlib
import json

from decomp.tools.mod_bitmap_admission import (
                 ADMISSION_HOOKS,
                 BRANCH_CONDITIONS,
                 COMPARE_WORD,
                 verify_linked_stub,
             )
from decomp.tools.mod_bitmap_admission_hooks import NON_VARIANT_HOOKS
from decomp.tools.mod_bitmap_record_support import (
                 elf_reader,
                 read_exact,
                 same_json,
                 stock_ranges,
                 symbol,
                 unit_reader,
             )


STUB_SIZE = 40
RESOURCE_LOOKUP_SYMBOL = 'x70_bitmap_resource'
MAX_FUNCTION_SIZE = 0x10000


class BitmapAdmissionRecordError(ValueError):
    """The fresh bitmap plan, target bytes, linked ELF, or hook records disagree."""


def _digest_json(value):
    try:
        encoded = json.dumps(value, sort_keys=True, separators=(',', ':'),
                             allow_nan=False).encode()
    except (TypeError, ValueError) as error:
        raise BitmapAdmissionRecordError('fresh plan proof is not JSON-compatible') from error
    return hashlib.sha256(encoded).hexdigest()


def _proof_hooks(hooks):
    return [{key: value for key, value in hook.items() if key != 'assembly'}
            for hook in hooks]


def _validate_plan(fresh_plan, emitted_plan):
    if not isinstance(fresh_plan, dict) or not isinstance(emitted_plan, dict):
        raise BitmapAdmissionRecordError('fresh and emitted bitmap admission plans are required')
    same_json(emitted_plan, fresh_plan, 'emitted bitmap admission plan',
              BitmapAdmissionRecordError)
    firmware = fresh_plan.get('firmware')
    hooks = fresh_plan.get('hooks')
    proof = fresh_plan.get('proof')
    if (not isinstance(firmware, str) or not firmware
            or not isinstance(hooks, list) or not isinstance(proof, dict)):
        raise BitmapAdmissionRecordError('fresh bitmap admission plan is malformed')
    if any(not isinstance(hook, dict) for hook in hooks):
        raise BitmapAdmissionRecordError('fresh plan contains a malformed hook')
    names = [hook.get('name') for hook in hooks]
    if (any(not isinstance(name, str) for name in names)
            or len(hooks) != len(NON_VARIANT_HOOKS)
            or len(set(names)) != len(names)
            or set(names) != set(NON_VARIANT_HOOKS)):
        raise BitmapAdmissionRecordError('fresh plan does not contain the exact nine non-variant hooks')
    proof_payload = dict(proof)
    proof_digest = proof_payload.pop('proof_sha256', None)
    if (proof.get('firmware') != firmware
            or not isinstance(proof.get('unit'), str)
            or not proof.get('unit')
            or not isinstance(proof.get('unit_sha256'), str)
            or len(proof['unit_sha256']) != 64
            or any(character not in '0123456789abcdef'
                   for character in proof['unit_sha256'])
            or proof.get('hooks') != _proof_hooks(hooks)
            or not isinstance(proof_digest, str)
            or proof_digest != _digest_json(proof_payload)):
        raise BitmapAdmissionRecordError('fresh plan proof digest or hook inventory is invalid')
    if not isinstance(fresh_plan.get('assembly'), str) or not fresh_plan['assembly']:
        raise BitmapAdmissionRecordError('fresh plan does not contain its emitted assembly')
    return firmware, proof, hooks


def _validate_target_hook(hook, proof, target_readers):
    name = hook['name']
    symbol_name, source_offset = ADMISSION_HOOKS[name]
    if (hook.get('symbol') != symbol_name
            or hook.get('source_hook_offset') != source_offset
            or hook.get('expected') != COMPARE_WORD):
        raise BitmapAdmissionRecordError(f'{name} source identity or CMP word differs from its declaration')

    target = hook.get('target')
    if not isinstance(target, dict):
        raise BitmapAdmissionRecordError(f'{name} target stock proof is missing')
    unit = target.get('unit')
    if unit != proof.get('unit'):
        raise BitmapAdmissionRecordError(f'{name} target unit differs from the fresh plan proof')
    read = unit_reader(target_readers, unit, f'{name} target', BitmapAdmissionRecordError)
    function = target.get('function')
    function_proof = stock_ranges(read, function, f'{name} target function',
                                  MAX_FUNCTION_SIZE, BitmapAdmissionRecordError)
    site = target.get('site')
    if not isinstance(site, dict):
        raise BitmapAdmissionRecordError(f'{name} target admission site proof is missing')
    compare = site.get('compare')
    branch = site.get('branch')
    continuation = hook.get('continuation')
    if (type(compare) is not int or type(branch) is not int
            or type(continuation) is not int or compare % 4 or branch % 4
            or compare != hook.get('address') or branch != continuation
            or site.get('continuation') != continuation
            or site.get('compare_word') != COMPARE_WORD
            or site.get('branch_condition') not in BRANCH_CONDITIONS
            or type(site.get('branch_word')) is not int
            or not 0 <= site['branch_word'] <= 0xffffffff):
        raise BitmapAdmissionRecordError(f'{name} compare, branch, or continuation proof is malformed')
    if not any(start <= compare and branch + 4 <= end
               for start, end in function_proof['ranges']):
        raise BitmapAdmissionRecordError(f'{name} CMP and continuation branch are outside the target body')

    compare_bytes = read_exact(read, compare, 4, f'{name} target CMP',
                               BitmapAdmissionRecordError)
    branch_bytes = read_exact(read, branch, 4, f'{name} target continuation branch',
                              BitmapAdmissionRecordError)
    if int.from_bytes(compare_bytes, 'little') != COMPARE_WORD:
        raise BitmapAdmissionRecordError(f'{name} stock target CMP is not the exact A32 CMP r2,r3 word')
    if int.from_bytes(branch_bytes, 'little') != site['branch_word']:
        raise BitmapAdmissionRecordError(f'{name} stock target continuation branch differs from the plan')
    if (hook.get('address') != compare or hook.get('expected') != COMPARE_WORD
            or hook.get('continuation') != branch):
        raise BitmapAdmissionRecordError(f'{name} emitted hook differs from its stock CMP/branch proof')
    return read, site


def _is_nonvariant_record(record, names, addresses):
    name = record.get('name')
    if (isinstance(name, str) and name in names) or record.get('address') in addresses:
        return True
    return (isinstance(name, str)
            and any(name.startswith(expected + '_') for expected in names))


def verify(*, fresh_plan, emitted_plan, target_readers, elf, records):
    """Verify the nine non-variant admissions in one linked mod image.

    ``fresh_plan`` must be a just-regenerated result from
    ``mod_bitmap_admission_hooks.generate`` using current stock readers. The
    emitted plan is the serialized or otherwise retained generator result from
    the build. Unit readers map target stock unit names to byte readers;
    ``elf`` and ``records`` are the decoded ``mod.read_elf`` and
    ``mod.parse_records`` results for the same linked image.
    """
    firmware, proof, hooks = _validate_plan(fresh_plan, emitted_plan)
    hooks_by_name = {hook['name']: hook for hook in hooks}
    target_sites = {}
    for hook in hooks:
        read, site = _validate_target_hook(hook, proof, target_readers)
        target_sites[hook['name']] = (read, site)

    if not isinstance(records, (list, tuple)):
        raise BitmapAdmissionRecordError('parsed hook records must be a sequence')
    names = set(hooks_by_name)
    addresses = {hook['address'] for hook in hooks}
    relevant = []
    for record in records:
        if not isinstance(record, dict):
            raise BitmapAdmissionRecordError('parsed hook record is malformed')
        if _is_nonvariant_record(record, names, addresses):
            relevant.append(record)
    actual_names = [record.get('name') for record in relevant]
    if (any(not isinstance(name, str) for name in actual_names)
            or len(relevant) != len(hooks)
            or len(actual_names) != len(set(actual_names))
            or set(actual_names) != names):
        raise BitmapAdmissionRecordError(
            'linked bitmap admission records are missing, duplicated, swapped, or extra')

    lookup = symbol(elf, RESOURCE_LOOKUP_SYMBOL, executable=True,
                    error_type=BitmapAdmissionRecordError)
    linked_read = elf_reader(elf, BitmapAdmissionRecordError)
    verified = []
    for record in relevant:
        hook = hooks_by_name[record['name']]
        name = hook['name']
        stub = symbol(elf, name, executable=True,
                      error_type=BitmapAdmissionRecordError)
        if stub['size'] != STUB_SIZE:
            raise BitmapAdmissionRecordError(
                f'{name} linked stub size is {stub["size"]}, expected {STUB_SIZE}')
        if (type(record.get('kind')) is not int or record['kind'] != 5
                or record.get('mod') != 'lib-resources'
                or record.get('address') != hook['address']
                or record.get('expected') != COMPARE_WORD
                or record.get('value') != stub['value']):
            raise BitmapAdmissionRecordError(
                f'{name} linked hook record differs from its target CMP, owner, or stub symbol')
        try:
            stub_proof = verify_linked_stub(
                linked_read,
                ranges=((stub['value'], stub['value'] + stub['size']),),
                entry=stub['value'],
                target_continuation=hook['continuation'],
                resource_lookup=lookup['value'],
            )
        except ValueError as error:
            raise BitmapAdmissionRecordError(
                f'{name} linked stub verification failed: {error}') from error
        verified.append(dict(
            name=name,
            address=hook['address'],
            stub=stub['value'],
            continuation=hook['continuation'],
            resource_lookup=lookup['value'],
            stock_compare_word=COMPARE_WORD,
            stock_branch_word=target_sites[name][1]['branch_word'],
            stub_proof=stub_proof,
        ))

    return dict(firmware=firmware, proof_sha256=proof['proof_sha256'], hooks=verified)
