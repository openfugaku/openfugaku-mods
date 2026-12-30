"""Checked base of the stock record object slot-descriptor pool."""

from tools import firmware_registry as registry

from . import memory_map


CONTRACTS = {'record_object_slot_descriptors'}


def _base(corpus):
    alias = registry.number(corpus.entry['cpu']['uncached_alias'])
    recording = memory_map.recording_reservations(corpus, alias)
    rows = {}
    for mode in recording['modes']:
        for client in mode['clients']:
            address = client['entries_address']
            if address:
                rows.setdefault(address, []).append(dict(mode=mode['mode'], group=client['group'],
                                                         count=client['count']))
    if not rows:
        raise ValueError('record_object_slot_descriptors: no group descriptor tables')
    address = min(rows)
    proofs = {row['address']: row for row in recording['table_proofs']}
    proof = proofs.get(address)
    if proof is None:
        raise ValueError('record_object_slot_descriptors: lowest table is unproved')
    expected_sizes = {count * 28 for count in (row['count'] for row in rows[address])}
    if not expected_sizes or proof['size'] not in expected_sizes:
        raise ValueError('record_object_slot_descriptors: table extent differs from its group')
    return address, rows[address], proof


def resolve(resolver, name, address=None):
    if name not in CONTRACTS:
        raise ValueError('record_object_slot_descriptors: unsupported symbol')
    target, rows, proof = _base(resolver.target)
    source, _, source_proof = _base(resolver.source)
    if source != address and address is not None:
        raise ValueError('record_object_slot_descriptors: reference address differs from table base')
    return dict(address=target, unit='main', reference_address=source,
                kind='data', grade='checked-table-base', table_rows=rows,
                table_proof=proof, reference_table_proof=source_proof)
