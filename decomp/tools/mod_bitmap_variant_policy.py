"""Join a firmware-specific bitmap-variant graph to fresh discovery proof."""
import hashlib
import json
import re
from pathlib import Path


POLICY_KIND = 'bitmap-variant-admission-site-graph'
PROOF_NAME = 'BITMAP_VARIANT_ADMISSION'
_SHA256 = re.compile(r'[0-9a-f]{64}\Z')
_HEX_BYTES = re.compile(r'(?:[0-9a-fA-F]{2})+\Z')


class BitmapVariantPolicyError(ValueError):
    """A firmware policy graph does not exactly match its discovery proof."""


def load_policy(path):
    """Read a checked hand-authored JSON policy graph."""
    try:
        return json.loads(Path(path).read_text())
    except (OSError, json.JSONDecodeError) as error:
        raise BitmapVariantPolicyError(f'cannot read bitmap-variant policy: {path}') from error


def _offset(value, field):
    if isinstance(value, bool):
        raise BitmapVariantPolicyError(f'{field} must be a nonnegative function-relative offset')
    try:
        result = int(value, 0) if isinstance(value, str) else value
    except ValueError as error:
        raise BitmapVariantPolicyError(
            f'{field} must be a nonnegative function-relative offset') from error
    if type(result) is not int or result < 0:
        raise BitmapVariantPolicyError(f'{field} must be a nonnegative function-relative offset')
    return result


def _proof_digest(proof):
    payload = {key: value for key, value in proof.items() if key != 'proof_sha256'}
    encoded = json.dumps(payload, sort_keys=True, separators=(',', ':')).encode()
    return hashlib.sha256(encoded).hexdigest()


def _keys(value, expected, field):
    if not isinstance(value, dict) or set(value) != set(expected):
        raise BitmapVariantPolicyError(f'{field} fields do not match the policy schema')


def _site_offset(candidate, field):
    function = candidate.get('function')
    site = candidate.get('site')
    if not isinstance(function, dict) or not isinstance(site, dict):
        raise BitmapVariantPolicyError(f'{field} function or compare-site proof is missing')
    entry = function.get('address')
    compare = site.get('compare')
    if (type(entry) is not int or type(compare) is not int
            or entry < 0 or compare < entry):
        raise BitmapVariantPolicyError(f'{field} has an invalid function-relative compare site')
    return compare - entry


def _source_identity(source, policy):
    _keys(policy, {'firmware', 'function', 'unit', 'body_sha256',
                   'compare_offset', 'site_sha256'}, 'policy.source')
    if not isinstance(source, dict):
        raise BitmapVariantPolicyError('discovery source proof is missing')
    function = source.get('function')
    site = source.get('site')
    if not isinstance(function, dict) or not isinstance(site, dict):
        raise BitmapVariantPolicyError('discovery source function or site proof is missing')
    expected = (policy['firmware'], policy['function'], policy['unit'],
                policy['body_sha256'], _offset(policy['compare_offset'], 'policy.source.compare_offset'),
                policy['site_sha256'])
    actual = (source.get('firmware'), source.get('name'), function.get('unit'),
              function.get('sha256'), _site_offset(dict(function=function, site=site), 'source'),
              site.get('site_sha256'))
    if actual != expected:
        raise BitmapVariantPolicyError('source firmware, function body, unit, or compare site differs from policy')
    if not isinstance(expected[3], str) or not _SHA256.fullmatch(expected[3]):
        raise BitmapVariantPolicyError('policy.source.body_sha256 is malformed')
    if not isinstance(expected[5], str) or not _SHA256.fullmatch(expected[5]):
        raise BitmapVariantPolicyError('policy.source.site_sha256 is malformed')


def _variants(policy):
    values = policy.get('variants')
    if not isinstance(values, list) or not values:
        raise BitmapVariantPolicyError('policy must declare at least one bitmap variant')
    by_id = {}
    by_identity = {}
    for index, item in enumerate(values):
        field = f'policy.variants[{index}]'
        _keys(item, {'id', 'unit', 'body_sha256', 'compare_offset', 'site_sha256'}, field)
        identifier = item['id']
        unit = item['unit']
        body_hash = item['body_sha256']
        site_hash = item['site_sha256']
        if not isinstance(identifier, str) or not identifier or identifier in by_id:
            raise BitmapVariantPolicyError(f'{field} variant identity is empty or duplicated')
        if not isinstance(unit, str) or not unit:
            raise BitmapVariantPolicyError(f'{field}.unit is missing')
        if not isinstance(body_hash, str) or not _SHA256.fullmatch(body_hash):
            raise BitmapVariantPolicyError(f'{field}.body_sha256 is malformed')
        if not isinstance(site_hash, str) or not _SHA256.fullmatch(site_hash):
            raise BitmapVariantPolicyError(f'{field}.site_sha256 is malformed')
        offset = _offset(item['compare_offset'], field + '.compare_offset')
        identity = (unit, body_hash, offset)
        if identity in by_identity:
            raise BitmapVariantPolicyError(f'{field} duplicates a variant body/site identity')
        normalized = dict(id=identifier, unit=unit, body_sha256=body_hash,
                          compare_offset=offset, site_sha256=site_hash)
        by_id[identifier] = normalized
        by_identity[identity] = normalized
    return by_id, by_identity


def _policy_edges(policy, variants):
    values = policy.get('caller_edges')
    if not isinstance(values, list):
        raise BitmapVariantPolicyError('policy caller_edges must be a list')
    edges = {}
    for index, item in enumerate(values):
        field = f'policy.caller_edges[{index}]'
        _keys(item, {'variant', 'unit', 'body_sha256', 'calls'}, field)
        variant_id = item['variant']
        if variant_id not in variants:
            raise BitmapVariantPolicyError(f'{field} refers to an unknown variant')
        unit = item['unit']
        body_hash = item['body_sha256']
        if not isinstance(unit, str) or not unit:
            raise BitmapVariantPolicyError(f'{field}.unit is missing')
        if not isinstance(body_hash, str) or not _SHA256.fullmatch(body_hash):
            raise BitmapVariantPolicyError(f'{field}.body_sha256 is malformed')
        caller_key = (variant_id, unit, body_hash)
        if caller_key in edges:
            raise BitmapVariantPolicyError(f'{field} duplicates a caller edge')
        calls = item['calls']
        if not isinstance(calls, list) or not calls:
            raise BitmapVariantPolicyError(f'{field}.calls must contain direct call sites')
        normalized_calls = []
        seen_calls = set()
        for call_index, call in enumerate(calls):
            call_field = f'{field}.calls[{call_index}]'
            _keys(call, {'offset', 'bytes'}, call_field)
            offset = _offset(call['offset'], call_field + '.offset')
            raw = call['bytes']
            if not isinstance(raw, str) or not _HEX_BYTES.fullmatch(raw):
                raise BitmapVariantPolicyError(f'{call_field}.bytes is malformed')
            encoded = bytes.fromhex(raw).hex()
            if len(encoded) != 8:
                raise BitmapVariantPolicyError(f'{call_field}.bytes must encode one A32 word')
            record = (offset, encoded)
            if record in seen_calls:
                raise BitmapVariantPolicyError(f'{call_field} duplicates a call site')
            seen_calls.add(record)
            normalized_calls.append(record)
        edges[caller_key] = tuple(sorted(normalized_calls))
    return edges


def _discovered_edges(candidate, variant_id):
    function = candidate['function']
    target_entry = function['address']
    callers = candidate.get('callers')
    if not isinstance(callers, list) or not callers:
        raise BitmapVariantPolicyError(f'{variant_id} has no discovered caller edges')
    edges = {}
    for caller_index, item in enumerate(callers):
        field = f'{variant_id}.callers[{caller_index}]'
        if not isinstance(item, dict) or not isinstance(item.get('function'), dict):
            raise BitmapVariantPolicyError(f'{field} caller body is missing')
        body = item['function']
        unit = body.get('unit')
        body_hash = body.get('sha256')
        address = body.get('address')
        if (not isinstance(unit, str) or not unit or type(address) is not int
                or address < 0 or not isinstance(body_hash, str)
                or not _SHA256.fullmatch(body_hash)):
            raise BitmapVariantPolicyError(f'{field} caller unit or body identity is malformed')
        key = variant_id, unit, body_hash
        if key in edges:
            raise BitmapVariantPolicyError(f'{field} duplicates a discovered caller body')
        call_sites = item.get('call_sites')
        if not isinstance(call_sites, list) or not call_sites:
            raise BitmapVariantPolicyError(f'{field} has no direct call sites')
        calls = []
        for call_index, call in enumerate(call_sites):
            call_field = f'{field}.call_sites[{call_index}]'
            if not isinstance(call, dict):
                raise BitmapVariantPolicyError(f'{call_field} is malformed')
            call_address = call.get('address')
            raw = call.get('bytes')
            if type(call_address) is not int or call_address < address:
                raise BitmapVariantPolicyError(f'{call_field} address is malformed')
            if not isinstance(raw, str) or not _HEX_BYTES.fullmatch(raw) or len(raw) != 8:
                raise BitmapVariantPolicyError(f'{call_field} bytes are malformed')
            encoded = bytes.fromhex(raw)
            word = call.get('word')
            if type(word) is not int or not 0 <= word <= 0xffffffff:
                raise BitmapVariantPolicyError(f'{call_field} instruction word is malformed')
            if int.from_bytes(encoded, 'little') != word or word >> 24 != 0xeb:
                raise BitmapVariantPolicyError(f'{call_field} is not the recorded A32 unconditional BL')
            displacement = word & 0xffffff
            if displacement & 0x800000:
                displacement -= 1 << 24
            decoded_target = (call_address + 8 + displacement * 4) & 0xffffffff
            if call.get('target') != target_entry or decoded_target != target_entry:
                raise BitmapVariantPolicyError(f'{call_field} does not target its discovered variant')
            calls.append((call_address - address, encoded.hex()))
        if len(calls) != len(set(calls)):
            raise BitmapVariantPolicyError(f'{field} duplicates a direct call site')
        edges[key] = tuple(sorted(calls))
    return edges


def select(discovery, policy, *, firmware_id):
    """Return variants only when fresh discovery exactly matches the policy graph.

    The caller supplies the selected firmware ID; it must match the graph and
    every discovered target candidate. Target functions are keyed by body hash,
    unit, and function-relative site offset rather than hard-coded addresses.
    """
    _keys(policy, {'schema', 'kind', 'firmware', 'firmware_sha256',
                   'source', 'variants', 'caller_edges'}, 'policy')
    if type(policy['schema']) is not int or policy['schema'] != 1 or policy['kind'] != POLICY_KIND:
        raise BitmapVariantPolicyError('unsupported bitmap-variant policy schema')
    if not isinstance(firmware_id, str) or not firmware_id or policy['firmware'] != firmware_id:
        raise BitmapVariantPolicyError('selected firmware does not exactly match bitmap-variant policy')
    firmware_hash = policy['firmware_sha256']
    if not isinstance(firmware_hash, str) or not _SHA256.fullmatch(firmware_hash):
        raise BitmapVariantPolicyError('policy firmware SHA-256 is malformed')
    if not isinstance(discovery, dict) or discovery.get('name') != PROOF_NAME:
        raise BitmapVariantPolicyError('expected a fresh bitmap-variant admission discovery proof')
    candidates = discovery.get('candidates')
    if (discovery.get('firmware') != firmware_id
            or discovery.get('firmware_sha256') != firmware_hash
            or not isinstance(candidates, list)
            or discovery.get('complete') is not True
            or type(discovery.get('candidate_count')) is not int
            or discovery['candidate_count'] != len(candidates)
            or discovery.get('proof_sha256') != _proof_digest(discovery)):
        raise BitmapVariantPolicyError(
            'discovery proof is incomplete, changed, or for different firmware bytes')
    if any(not isinstance(candidate, dict) or candidate.get('firmware') != firmware_id
           for candidate in candidates):
        raise BitmapVariantPolicyError('discovery candidate firmware differs from selected firmware')
    _source_identity(discovery.get('source'), policy['source'])

    variants, policy_identities = _variants(policy)
    if not isinstance(policy['caller_edges'], list):
        raise BitmapVariantPolicyError('policy caller_edges must be a list')
    expected_edges = _policy_edges(policy, variants)

    discovered_by_identity = {}
    discovered_by_id = {}
    seen_site_addresses = set()
    for index, candidate in enumerate(candidates):
        field = f'discovery.candidates[{index}]'
        function = candidate.get('function')
        if not isinstance(function, dict):
            raise BitmapVariantPolicyError(f'{field} target function proof is missing')
        unit = function.get('unit')
        body_hash = function.get('sha256')
        if (not isinstance(unit, str) or not unit or not isinstance(body_hash, str)
                or not _SHA256.fullmatch(body_hash)):
            raise BitmapVariantPolicyError(f'{field} target unit or body identity is malformed')
        offset = _site_offset(candidate, field)
        identity = unit, body_hash, offset
        if identity in discovered_by_identity:
            raise BitmapVariantPolicyError(f'{field} duplicates a discovered target body/site')
        variant = policy_identities.get(identity)
        if variant is None:
            raise BitmapVariantPolicyError(f'{field} is an extra or changed target variant')
        site = candidate['site']
        if site.get('site_sha256') != variant['site_sha256']:
            raise BitmapVariantPolicyError(f'{variant["id"]} compare-site digest differs from policy')
        site_address = site.get('compare')
        if type(site_address) is not int or site_address in seen_site_addresses:
            raise BitmapVariantPolicyError(f'{field} compare site is missing or duplicated')
        seen_site_addresses.add(site_address)
        discovered_by_identity[identity] = candidate
        discovered_by_id[variant['id']] = candidate

    missing = set(policy_identities) - set(discovered_by_identity)
    extra = set(discovered_by_identity) - set(policy_identities)
    if missing or extra:
        raise BitmapVariantPolicyError('discovery target set differs from the checked policy graph')

    actual_edges = {}
    for variant_id, candidate in discovered_by_id.items():
        actual_edges.update(_discovered_edges(candidate, variant_id))
    if actual_edges != expected_edges:
        missing_edges = set(expected_edges) - set(actual_edges)
        extra_edges = set(actual_edges) - set(expected_edges)
        if missing_edges or extra_edges:
            raise BitmapVariantPolicyError('discovered caller edge set differs from the checked policy graph')
        raise BitmapVariantPolicyError('discovered caller call sites differ from the checked policy graph')

    return dict(
        firmware=firmware_id,
        source=discovery['source'],
        variants=[dict(id=variant['id'], candidate=discovered_by_id[variant['id']])
                  for variant in variants.values()],
    )
