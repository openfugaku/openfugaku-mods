"""Generate target-local bitmap-variant admission hooks from a discovery proof.

The discovery proof is produced by
``tools.bringup.locators.bitmap_variant_admission.discover``. This module
validates its structure and internal relationships, then emits one target
hook record and one production-shaped A32 stub for every candidate. It does
not read firmware bytes. Its proof digest detects accidental or subsequent
mutation; it does not authenticate completeness or replace rediscovery and
byte verification at the final mod-port integration boundary.
"""
import hashlib
import json
import re

from decomp.tools.mod_bitmap_admission import BITMAP_ID_BASE, COMPARE_WORD, ADMISSION_HOOKS


SOURCE_FIRMWARE = 'x70-110'
PROOF_NAME = 'BITMAP_VARIANT_ADMISSION'
_SOURCE_NAME, _SOURCE_OFFSET = ADMISSION_HOOKS['x70_bitmap_variants_admit']
_HEX_SHA256 = re.compile(r'[0-9a-f]{64}\Z')
_HEX_BYTES = re.compile(r'(?:[0-9a-fA-F]{2})+\Z')


class BitmapVariantHookError(ValueError):
    """The supplied discovery proof cannot safely generate bitmap hooks."""


def _integer(value, field):
    if isinstance(value, bool):
        raise BitmapVariantHookError(f'{field} must be an integer address')
    if isinstance(value, int):
        result = value
    elif isinstance(value, str):
        try:
            result = int(value, 0)
        except ValueError as error:
            raise BitmapVariantHookError(f'{field} must be an integer address') from error
    else:
        raise BitmapVariantHookError(f'{field} must be an integer address')
    if not 0 <= result <= 0xffffffff:
        raise BitmapVariantHookError(f'{field} is outside the A32 address range')
    return result


def _checked_ranges(value, field):
    if not isinstance(value, list) or not value:
        raise BitmapVariantHookError(f'{field} needs complete function ranges')
    ranges = []
    prior_end = -1
    for item in value:
        if not isinstance(item, (list, tuple)) or len(item) != 2:
            raise BitmapVariantHookError(f'{field} has a malformed function range')
        start, end = (_integer(item[0], field), _integer(item[1], field))
        if start % 4 or end % 4 or end <= start or start < prior_end:
            raise BitmapVariantHookError(f'{field} ranges must be aligned, ordered, and nonoverlapping')
        ranges.append((start, end))
        prior_end = end
    return tuple(ranges)


def _body(value, field, *, expected_unit=None):
    if not isinstance(value, dict):
        raise BitmapVariantHookError(f'{field} body evidence is missing')
    entry = _integer(value.get('address'), field + '.address')
    unit = value.get('unit')
    ranges = _checked_ranges(value.get('ranges'), field)
    size = value.get('size')
    digest = value.get('sha256')
    if (not isinstance(unit, str) or not unit or
            (expected_unit is not None and unit != expected_unit)):
        raise BitmapVariantHookError(f'{field} body unit is missing or differs from its candidate')
    if not any(start <= entry < end for start, end in ranges):
        raise BitmapVariantHookError(f'{field} entry is outside its checked body ranges')
    if type(size) is not int or size != sum(end - start for start, end in ranges):
        raise BitmapVariantHookError(f'{field} body size differs from its checked ranges')
    if not isinstance(digest, str) or not _HEX_SHA256.fullmatch(digest):
        raise BitmapVariantHookError(f'{field} body SHA-256 is missing or malformed')
    return dict(address=entry, unit=unit, ranges=ranges, size=size, sha256=digest)


def _site(value, *, field, function, condition):
    if not isinstance(value, dict):
        raise BitmapVariantHookError(f'{field} checked compare site is missing')
    compare = _integer(value.get('compare'), field + '.compare')
    branch = _integer(value.get('branch'), field + '.branch')
    continuation = _integer(value.get('continuation'), field + '.continuation')
    branch_target = _integer(value.get('branch_target'), field + '.branch_target')
    compare_word = value.get('compare_word')
    branch_word = value.get('branch_word')
    if branch != compare + 4 or continuation != branch:
        raise BitmapVariantHookError(
            f'{field} continuation must be the branch immediately after CMP')
    if value.get('branch_condition') != condition:
        raise BitmapVariantHookError(f'{field} branch condition differs from the source role')
    if value.get('compare_registers') != ['r2', 'r3']:
        raise BitmapVariantHookError(f'{field} compare registers differ from the checked source role')
    if type(compare_word) is not int or compare_word != COMPARE_WORD:
        raise BitmapVariantHookError(f'{field} compare word differs from stock CMP r2,r3')
    if type(branch_word) is not int or not 0 <= branch_word <= 0xffffffff:
        raise BitmapVariantHookError(f'{field} A32 branch word is missing or malformed')
    decoded_target = _decode_bls_target(branch, branch_word)
    if decoded_target != branch_target:
        raise BitmapVariantHookError(f'{field} A32 BLS word does not reach its recorded branch target')
    if value.get('bitmap_id_base') != BITMAP_ID_BASE:
        raise BitmapVariantHookError(f'{field} bitmap ID base differs from the checked source role')
    if type(value.get('site_size')) is not int or value['site_size'] != 8:
        raise BitmapVariantHookError(f'{field} compare/branch byte size is not the checked A32 pair')
    if not isinstance(value.get('site_sha256'), str) or not _HEX_SHA256.fullmatch(value['site_sha256']):
        raise BitmapVariantHookError(f'{field} compare/branch SHA-256 is missing or malformed')
    site_bytes = (compare_word.to_bytes(4, 'little')
                  + branch_word.to_bytes(4, 'little'))
    if hashlib.sha256(site_bytes).hexdigest() != value['site_sha256']:
        raise BitmapVariantHookError(f'{field} compare/branch SHA-256 differs from its instruction words')
    if not any(start <= compare - 8 and branch + 4 <= end for start, end in function['ranges']):
        raise BitmapVariantHookError(f'{field} compare sequence is outside its checked function body')
    if not any(start <= branch_target and branch_target + 8 <= end
               for start, end in function['ranges']):
        raise BitmapVariantHookError(f'{field} stock branch target is outside its checked function body')
    return dict(compare=compare, compare_word=compare_word, branch=branch,
                branch_word=branch_word, continuation=continuation,
                branch_target=branch_target, branch_condition=condition,
                site_sha256=value['site_sha256'])


def _decode_bls_target(address, word):
    """Decode the signed immediate of an A32 BLS and reject other opcodes."""
    if word >> 28 != 0x9 or word & 0x0f000000 != 0x0a000000:
        raise BitmapVariantHookError('recorded branch word is not an A32 BLS instruction')
    displacement = word & 0xffffff
    if displacement & 0x800000:
        displacement -= 1 << 24
    return (address + 8 + displacement * 4) & 0xffffffff


def _decode_bl_target(address, word):
    displacement = word & 0xffffff
    if displacement & 0x800000:
        displacement -= 1 << 24
    return (address + 8 + displacement * 4) & 0xffffffff


def _family(value, field):
    if ((type(value) is int and value > 0)
            or (isinstance(value, str) and value)):
        return value
    raise BitmapVariantHookError(f'{field} family identity is missing or malformed')


def _callers(value, candidate_function):
    if not isinstance(value, list) or not value:
        raise BitmapVariantHookError('candidate has no checked direct callers')
    callers = []
    seen_functions, seen_calls = set(), set()
    for index, item in enumerate(value):
        field = f'candidate.callers[{index}]'
        if not isinstance(item, dict):
            raise BitmapVariantHookError(f'{field} is malformed')
        caller = _body(item.get('function'), field + '.function',
                       expected_unit=candidate_function['unit'])
        function_key = caller['unit'], caller['address']
        if function_key in seen_functions:
            raise BitmapVariantHookError(f'{field} duplicates caller body evidence')
        seen_functions.add(function_key)
        calls = item.get('call_sites')
        if not isinstance(calls, list) or not calls:
            raise BitmapVariantHookError(f'{field} has no direct-call evidence')
        checked_calls = []
        for call_index, call in enumerate(calls):
            call_field = f'{field}.call_sites[{call_index}]'
            if not isinstance(call, dict):
                raise BitmapVariantHookError(f'{call_field} is malformed')
            address = _integer(call.get('address'), call_field + '.address')
            target = _integer(call.get('target'), call_field + '.target')
            word = call.get('word')
            raw = call.get('bytes')
            if type(word) is not int or not 0 <= word <= 0xffffffff:
                raise BitmapVariantHookError(f'{call_field} A32 instruction word is malformed')
            if not isinstance(raw, str) or not _HEX_BYTES.fullmatch(raw):
                raise BitmapVariantHookError(f'{call_field} A32 instruction bytes are malformed')
            encoded = bytes.fromhex(raw)
            if len(encoded) != 4 or int.from_bytes(encoded, 'little') != word:
                raise BitmapVariantHookError(f'{call_field} bytes differ from the recorded A32 word')
            if word >> 24 != 0xeb or target != candidate_function['address']:
                raise BitmapVariantHookError(f'{call_field} is not an unconditional BL to its candidate')
            if _decode_bl_target(address, word) != target:
                raise BitmapVariantHookError(f'{call_field} BL encoding does not reach its candidate')
            if address % 4 or not any(start <= address and address + 4 <= end
                                      for start, end in caller['ranges']):
                raise BitmapVariantHookError(f'{call_field} lies outside its checked caller body')
            call_key = caller['unit'], address
            if call_key in seen_calls:
                raise BitmapVariantHookError(f'{call_field} duplicates a direct call site')
            seen_calls.add(call_key)
            checked_calls.append(dict(address=address, target=target, word=word,
                                      bytes=encoded.hex()))
        callers.append(dict(function=caller, call_sites=checked_calls))
    return callers


def _proof_digest(proof):
    payload = {key: value for key, value in proof.items() if key != 'proof_sha256'}
    encoded = json.dumps(payload, sort_keys=True, separators=(',', ':')).encode()
    return hashlib.sha256(encoded).hexdigest()


def _candidate_name(firmware, candidate, function, site, callers):
    caller_ids = []
    for caller in callers:
        body = caller['function']
        caller_ids.append(dict(
            unit=body['unit'],
            body_sha256=body['sha256'],
            calls=sorted((call['address'] - body['address'], call['bytes'])
                         for call in caller['call_sites']),
        ))
    identity = dict(
        firmware=firmware,
        unit=function['unit'],
        body_sha256=function['sha256'],
        compare_offset=site['compare'] - function['address'],
        site_sha256=candidate['site']['site_sha256'],
        callers=sorted(caller_ids, key=lambda item: (item['unit'], item['body_sha256'], item['calls'])),
    )
    digest = hashlib.sha256(json.dumps(
        identity, sort_keys=True, separators=(',', ':')).encode()).hexdigest()
    return 'x70_bitmap_variants_admit_' + digest[:20]


def _stub(name, continuation):
    resume = '__' + name + '_resume'
    return resume, '\n'.join((
        f'.global {resume}',
        f'.set {resume}, 0x{continuation:08x}',
        f'.section .text.{name},"ax",%progbits',
        '.arm',
        '.balign 4',
        f'.global {name}',
        f'.type {name},%function',
        f'{name}:',
        '    push {r0-r3,ip,lr}',
        '    sub r0,r2,#(1<<24)',
        '    bl x70_bitmap_resource',
        '    cmp r0,#0',
        '    pop {r0-r3,ip,lr}',
        '    bne 1f',
        '    cmp r2,r3',
        f'    b {resume}',
        '1:  cmp r0,r0',
        f'    b {resume}',
        f'.size {name},.-{name}',
    ))


def generate(discovery):
    """Return deterministic target-local A32 assembly and hook proofs.

    Each generated hook record names its unique target thunk and embeds the
    target compare address. `mod_port` integration must still check the proof
    against the selected firmware bytes and the linked stub before accepting
    or planning the record.
    """
    if not isinstance(discovery, dict) or discovery.get('name') != PROOF_NAME:
        raise BitmapVariantHookError('expected a bitmap-variant admission discovery proof')
    if (type(discovery.get('schema')) is not int or discovery['schema'] != 1
            or discovery.get('complete') is not True):
        raise BitmapVariantHookError('bitmap-variant discovery proof is not marked complete')
    candidates = discovery.get('candidates')
    if not isinstance(candidates, list) or not candidates:
        raise BitmapVariantHookError('complete discovery proof has no bitmap-variant candidates')
    if type(discovery.get('candidate_count')) is not int or discovery['candidate_count'] != len(candidates):
        raise BitmapVariantHookError('bitmap-variant discovery candidate count changed')
    if discovery.get('proof_sha256') != _proof_digest(discovery):
        raise BitmapVariantHookError('bitmap-variant discovery proof changed after checking')

    source = discovery.get('source')
    if not isinstance(source, dict) or source.get('firmware') != SOURCE_FIRMWARE:
        raise BitmapVariantHookError('bitmap-variant source firmware identity differs from X70')
    if source.get('name') != _SOURCE_NAME:
        raise BitmapVariantHookError('source function identity differs from the declared X70 variants function')
    _family(source.get('family'), 'source')
    source_function = _body(source.get('function'), 'source.function')
    source_site = _site(source.get('site'), field='source.site',
                        function=source_function, condition='bls')
    if source_site['compare'] - source_function['address'] != _SOURCE_OFFSET:
        raise BitmapVariantHookError('source compare differs from the declared X70 variants hook offset')
    target_firmware = None
    hooks = []
    seen_sites = set()
    seen_names = set()
    for index, candidate in enumerate(candidates):
        field = f'candidates[{index}]'
        if not isinstance(candidate, dict):
            raise BitmapVariantHookError(f'{field} is malformed')
        firmware = candidate.get('firmware')
        if not isinstance(firmware, str) or not firmware or firmware == SOURCE_FIRMWARE:
            raise BitmapVariantHookError(f'{field} target firmware identity is missing or invalid')
        if target_firmware is None:
            target_firmware = firmware
        elif target_firmware != firmware:
            raise BitmapVariantHookError('candidate set mixes target firmware identities')
        _family(candidate.get('family'), field)
        function = _body(candidate.get('function'), field + '.function')
        site = _site(candidate.get('site'), field=field + '.site',
                     function=function, condition=source_site['branch_condition'])
        if site['compare'] in seen_sites:
            raise BitmapVariantHookError(f'{field} duplicates a target compare site')
        seen_sites.add(site['compare'])
        callers = _callers(candidate.get('callers'), function)
        name = _candidate_name(firmware, candidate, function, site, callers)
        if name in seen_names:
            raise BitmapVariantHookError(f'{field} produces a duplicate stable hook name')
        seen_names.add(name)
        resume, assembly = _stub(name, site['continuation'])
        hooks.append(dict(
            name=name,
            address=site['compare'],
            expected=COMPARE_WORD,
            continuation=site['continuation'],
            resume_symbol=resume,
            function=function,
            site=site,
            callers=callers,
            assembly=assembly,
        ))

    hooks.sort(key=lambda hook: hook['name'])
    lines = ['#include "x70mod.h"', '', '.syntax unified', '.arm', '']
    for hook in hooks:
        lines.append(hook['assembly'])
        lines.append(f'fm_hook_insn 0x{hook["address"]:08x}, {hook["name"]}, 0x{COMPARE_WORD:08x}')
        lines.append('')
    return dict(firmware=target_firmware, assembly='\n'.join(lines), hooks=hooks,
                proof_sha256=discovery['proof_sha256'])
