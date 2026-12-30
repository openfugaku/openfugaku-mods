"""Semantic inputs to a generated mod target, independent of other facts."""
import hashlib
import json

NAMES=('mod_symbols','mod_layouts','mod_memory','mod_units','mod_requirements')


def inputs(document):
    return {name:hashlib.sha256(json.dumps(document['facts'][name]['value'],sort_keys=True,
        separators=(',', ':')).encode()).hexdigest() for name in NAMES}
