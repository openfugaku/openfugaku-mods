"""Verify diagnostics inside a hash-pinned stock routine.

The compiled mod owns exactly one existing code extent and explicit
source-declared hooks; it cannot allocate a guessed RAM gap or retain BSS.
Stock imports require individual source proofs.
"""
import hashlib


def digest(data):
    return hashlib.sha256(data).hexdigest()


def checked_span(ram, proof):
    address, size = int(proof['address'], 0), proof['size']
    if (address % 4 or type(size) is not int or size <= 0
            or not 0 <= address < address + size <= len(ram)
            or digest(ram[address:address+size]) != proof['sha256']):
        raise ValueError('Diagnostic source proof differs: ' + str(proof))
    return address, size


def apply(ram, payload, records, contract, api):
    """Only the pinned routine and individually pinned declared hook sites may change."""
    if digest(ram) != contract['baseline_sha256']:
        raise ValueError('Diagnostic baseline differs from the qualified recovery image')
    at, capacity = checked_span(ram, contract['replacement'])
    for proof in contract['proofs']:
        checked_span(ram, proof)
    if not payload or len(payload) > capacity or len(payload) % 4:
        raise ValueError('Diagnostic does not fit its stock routine')
    overrides = [r for r in records if r['kind'] == 4]
    if (len(overrides) != 1 or overrides[0]['name'] != contract['entry']
            or overrides[0]['value'] != at):
        raise ValueError('Diagnostic must replace exactly its declared routine')
    hooks = [r for r in records if r['kind'] != 4]
    expected = {int(p['site'], 0): p for p in contract['hooks']}
    if (len(expected) != len(contract['hooks']) or len(hooks) != len(expected)
            or {r['address'] for r in hooks} != set(expected)
            or any(r['kind'] not in (1, 3) for r in hooks)):
        raise ValueError('Diagnostic hooks differ from the checked site inventory')
    for hook in hooks:
        site = hook['address']
        lo, size = checked_span(ram, expected[site]['proof'])
        if (hook['kind'] != expected[site]['kind']
                or not lo <= site <= lo + size - 4 or at <= site < at + capacity
                or (hook['kind'] == 1 and not at <= hook['value'] < at + len(payload))):
            raise ValueError('Diagnostic hook or target escapes its reservation')
    words = api.plan_words(hooks, [],
        lambda a: int.from_bytes(ram[a:a+4], 'little'), lambda a: hex(a))
    result = bytearray(ram)
    result[at:at+len(payload)] = payload
    for word in words:
        a = word['address']
        result[a:a+4] = word['new'].to_bytes(4, 'little')
    return bytes(result), words
