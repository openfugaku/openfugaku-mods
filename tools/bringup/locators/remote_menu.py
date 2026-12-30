"""Locate the stock debug request gate, cfgdata pointer and key vocabulary."""
import hashlib
import re
from .facts import fact


def _table_layout(corpus, address, stride):
    rows = []
    for index in range(1024):
        raw = corpus.read(address + index * stride, stride)
        value = int.from_bytes(raw[12:16], 'little')
        if value == 0xffffffff:
            if not rows:
                raise ValueError('Empty name table')
            return rows, hashlib.sha256(corpus.read(address, (index + 1) * stride)).hexdigest()
        name, separator, padding = raw[:12].partition(b'\0')
        if not separator or padding.strip(b'\0') or not re.fullmatch(rb'[!-~]+', name):
            raise ValueError('Not a terminated debug name/event table')
        rows.append(dict(name=name.decode('ascii'), event=value))
    raise ValueError('Unterminated debug name table')


def table(corpus, address):
    layouts = []
    failures = []
    for stride in (16, 24):
        try:
            layouts.append(_table_layout(corpus, address, stride))
        except ValueError as error:
            failures.append(error)
    if len(layouts) == 1:
        return layouts[0]
    if len(layouts) > 1:
        raise ValueError('Ambiguous debug name/event table row size')
    if failures:
        raise failures[0]
    raise ValueError('Not a terminated debug name/event table')


def checked_gate(corpus):
    def probe(handler):
        instructions = corpus.instructions(handler, 0x100)
        gates = [(a, b) for a,b,c in zip(instructions, instructions[1:], instructions[2:])
                 if a.mnemonic == 'mov' and a.op_str == 'r0, #0xf7' and b.mnemonic == 'bl'
                 and c.mnemonic == 'cmp' and c.op_str == 'r0, #0']
        if len(gates) != 1:
            raise ValueError('Expected unique MOV r0,F7 / BL / CMP r0,0 gate')
        gate, call = gates[0]
        return dict(offset=gate.operands[1].imm, reader=call.operands[0].imm, handler=handler), dict(
            instruction=gate.address, bytes=gate.bytes.hex())
    def locate():
        if corpus.arch=='arm32':
            try:return corpus.verified('usb_debug_key_or_command',probe)[0]
            except ValueError:pass
        if corpus.entry.get('id') == 'xt30-201':
            from .xt30_ff80_gate import locate
            return locate(corpus)
        from .static_paths import gate_path
        return gate_path(corpus)
    return corpus.cached('checked debug gate',locate)


def debug_gate(corpus):
    try:offset=checked_gate(corpus)['offset']
    except ValueError:
        from .static_paths import conditional_debug_gates
        offsets={g['offset'] for g in conditional_debug_gates(corpus)}
        if len(offsets)!=1:raise ValueError('Conditional debug gates disagree on their configuration key')
        offset=offsets.pop()
    return fact(offset, 'remote_menu.debug_gate')


def cfgdata_reader(corpus):
    try:reader=checked_gate(corpus)['reader']
    except ValueError:
        from .static_paths import configuration_reader
        reader=configuration_reader(corpus)['reader']
    return fact(reader, 'remote_menu.cfgdata_reader')


def cfgdata_location(corpus):
    try:gate=checked_gate(corpus)
    except ValueError:
        from .static_paths import configuration_reader
        return fact(configuration_reader(corpus)['location'],'remote_menu.cfgdata_location')
    if 'location' in gate:return fact(gate['location'],'remote_menu.cfgdata_location')
    reader = gate['reader']
    pointer_candidates = []
    reader_code = corpus.instructions(reader, 0x24)
    for constant in corpus.constants(reader, 0x24):
        register = constant['register']
        if any(i.mnemonic == 'ldr' and i.op_str.endswith(f'[{register}]') for i in reader_code):
            pointer_candidates.append(constant)
    if not pointer_candidates:
        direct = [c['value'] for c in corpus.constants(reader, 0x24)
                  if any(i.mnemonic == 'ldrb' and i.op_str.startswith('r0, [' + c['register'] + ',')
                         for i in reader_code)]
        if len(direct) == 1:
            return fact(dict(kind='direct', address=direct[0]), 'remote_menu.cfgdata_location')
    if len(pointer_candidates) != 1 or not any(i.mnemonic == 'ldrb' for i in reader_code):
        raise ValueError('Unrecognized cfgdata byte-reader pointer load')
    return fact(dict(kind='pointer', address=pointer_candidates[0]['value']), 'remote_menu.cfgdata_location')


def checked_keys(corpus):
    def probe(callback):
        tables = {}
        for constant in corpus.constants(callback, 0xb4):
            try:
                rows, digest = table(corpus, constant['value'])
            except ValueError:
                continue
            if len(rows) > 8:
                tables[constant['value']] = (rows, digest)
        if len(tables) != 1:
            raise ValueError('Callback lacks one unambiguous key-name table')
        address, (rows, digest) = next(iter(tables.items()))
        return dict(rows=rows, callback=callback, table=address), dict(table_sha256=digest)
    def locate():
        if corpus.arch=='arm32':
            try:return corpus.verified('usb_debug_event_name_callback',probe)[0]
            except ValueError:pass
        if getattr(corpus, 'entry', {}).get('id') == 'xa3-222':
            from .xa3_ui_state import checked_keys as xa3_checked_keys
            return xa3_checked_keys(corpus)
        from .static_paths import key_path
        return key_path(corpus)
    return corpus.cached('checked debug keys',locate)


def debug_keys(corpus):
    return fact(checked_keys(corpus)['rows'], 'remote_menu.debug_keys')


def locate(corpus):
    return dict(debug_gate=debug_gate(corpus), cfgdata_reader=cfgdata_reader(corpus),
                cfgdata_location=cfgdata_location(corpus), debug_keys=debug_keys(corpus))
