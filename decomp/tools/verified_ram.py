"""Static stock-RAM audit facts: the only RAM a mod build may place code or data in.

A firmware with `verified-ram.json` in its registry directory
lists the ranges the audit proved stock firmware never uses (`verified`) and the ranges
builds still use while their camera test is pending (`allowed_unverified`). Builds for that
firmware refuse any primary or spill region outside both lists. Firmware without the file
has not been audited and keeps its target regions as they are.
"""
import json
from pathlib import Path
import sys

from tools import stock_facts
from tools import firmware_registry as registry

_reported = set()


def ranges(firmware_id):
    """{'verified': [...], 'allowed_unverified': [...]} of (start, end, name), or None if unaudited."""
    entry = registry.load(firmware_id)
    path = stock_facts.firmware_file(entry, 'verified-ram.json')
    if not path.is_file():
        return None
    facts = json.loads(path.read_text())
    if facts['firmware'] != firmware_id or facts['firmware_sha256'] != entry['source']['sha256']:
        raise ValueError(f'{path} does not describe {firmware_id}')
    return {status: [(int(r['address'], 0), int(r['address'], 0) + int(r['size'], 0), r['name'])
                     for r in facts.get(status, [])]
            for status in ('verified', 'allowed_unverified')}


def check(firmware_id, address, size, what):
    """Refuse placement of [address, address+size) outside the firmware's audited RAM."""
    audited = ranges(firmware_id)
    if audited is None:
        return
    for status, listed in audited.items():
        for start, end, name in listed:
            if start <= address and address + size <= end:
                if status != 'verified' and (firmware_id, name) not in _reported:
                    _reported.add((firmware_id, name))
                    print(f'{firmware_id} {what} {name} {address:#x}+{size:#x}: allowed, unverified '
                          f'(camera test pending)', file=sys.stderr)
                return
    raise ValueError(f'{what} {address:#x}+{size:#x} is outside the stock-RAM audit of {firmware_id}')
