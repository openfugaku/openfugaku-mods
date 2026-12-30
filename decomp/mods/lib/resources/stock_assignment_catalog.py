"""Read native Q/Fn setting ownership from checked ROM catalogs and dispatch.

This is static build-time inspection, never a peripheral or runtime policy.
The Fn assignment catalog stores operation codes rather than child menus.
Follow its bounded ARM switch to the requested native menu roots. Refuse a
different dispatch shape instead of guessing which setting an operation owns.
"""
import json
from hashlib import sha256
from functools import lru_cache

from decomp.mods.lib.resources.stock_choice_inputs import StockInputError


def _immediate(word):
    value = word & 255
    rotate = ((word >> 8) & 15) * 2
    return ((value >> rotate) | (value << (32-rotate))) & 0xffffffff if rotate else value


def _branch(address, word):
    offset = word & 0xffffff
    if offset & 0x800000:
        offset -= 0x1000000
    return address+8+offset*4


def function_reference(firmware, reference):
    """Resolve a named function or a complete byte-pinned native function."""
    if isinstance(reference,str):
        entry=firmware.symbol(reference)
        row=firmware.rows[reference]
        if row['kind']!='function':
            raise StockInputError('Native Fn boundary requires a function')
        return entry,json.loads(row['other_ranges'])
    if not isinstance(reference,dict) or set(reference)!={'proof','ranges'}:
        raise StockInputError('Native Fn function requires a symbol or instruction proof')
    proof=firmware.profile.get('proofs',{}).get(reference['proof'])
    if not isinstance(proof,dict):
        raise StockInputError('Native Fn instruction proof is unavailable')
    entry=int(proof['address'],0) if isinstance(proof['address'],str) else proof['address']
    size=proof['size'];ranges=reference['ranges']
    if (type(entry)is not int or entry%4 or type(size)is not int or size<=0 or size%4
            or not isinstance(ranges,list) or not ranges
            or any(not isinstance(span,list) or len(span)!=2
                or any(type(value)is not int or value%4 for value in span)
                or not entry<=span[0]<span[1]<=entry+size for span in ranges)
            or ranges[0][0]!=entry
            or any(left[1]>right[0] for left,right in zip(ranges,ranges[1:]))):
        raise StockInputError('Native Fn code ranges escape their instruction proof')
    if sha256(firmware.read(entry,size)).hexdigest()!=proof['sha256']:
        raise StockInputError('Native Fn instruction proof changed')
    return entry,ranges


def _routes(firmware, name, request_name, operations, *, may_return):
    """Follow a located native operation switch, without executing firmware."""
    _,ranges = function_reference(firmware,name)
    instructions = {address: firmware.word(address) for first,stop in ranges
                    for address in range(first,stop,4)}
    switches = [address for address,word in instructions.items() if word==0x979ff100]
    if len(switches)!=1:
        raise StockInputError('Native Fn dispatch requires one bounded operation switch')
    switch = switches[0]
    subtract, compare = instructions.get(switch-8,0), instructions.get(switch-4,0)
    if subtract & 0xfffff000 != 0xe2400000 or compare & 0xfffff000 != 0xe3500000:
        raise StockInputError('Native Fn switch lacks its operation bounds')
    first, last = _immediate(subtract), _immediate(subtract)+_immediate(compare)
    if not 0<first<=last<1024:
        raise StockInputError('Native Fn operation switch is unbounded')
    request,_ = function_reference(firmware,request_name)
    result = {}
    for operation in operations:
        start = firmware.word(switch+8+(operation-first)*4) if first<=operation<=last else switch+4
        pending, visited, roots, requested = [start], set(), set(), False
        while pending:
            address = pending.pop()
            if address in visited:
                continue
            visited.add(address)
            word = instructions.get(address)
            if word is None:
                raise StockInputError('Native Fn route leaves the located dispatch routine')
            if may_return and word & 0x0fff8000 == 0x08bd8000:
                continue
            if word & 0x0f000000 == 0x0b000000:
                if word >> 28 != 14 or _branch(address,word)!=request:
                    raise StockInputError('Native Fn route has an unsupported request boundary')
                requested = True
                continue
            if word & 0x0f000000 == 0x0a000000:
                pending.append(_branch(address,word))
                if word >> 28 != 14:
                    pending.append(address+4)
                continue
            if word & 0x0ffff000 == 0x03a00000:
                root = _immediate(word)
                if root<len(firmware.graph.roots) and firmware.graph.roots[root]:
                    roots.add(root)
            pending.append(address+4)
        if not requested and not may_return:
            raise StockInputError('Native Fn route has no located menu request')
        result[operation] = roots if requested else set()
    return result


@lru_cache(maxsize=None)
def fn_routes(firmware):
    """Native assignment key -> reachable roots across both stock popup paths."""
    from decomp.mods.lib.resources.stock_choices import rows
    node = firmware.native_node(firmware.symbol('ui_qfn_fn_assignment_node'))
    table = firmware.fact('menu_symbol_tables')['code'].get(str(node[2]))
    if table is None:
        raise StockInputError('Native Fn operation code table unavailable')
    operations = {}
    for assignment in rows(firmware,node):
        key = assignment['key']
        if not 0<=key<table['count']:
            raise StockInputError('Native Fn assignment is outside its code table')
        # Menu keys are implicit code-table row indices (column zero).
        # The saved operation is column one, the first stored word.
        operations[key] = firmware.word(table['address']+key*16)
    declarations=firmware.profile.get('fn_dispatchers')
    if (not isinstance(declarations,list) or not declarations
            or any(not isinstance(row,dict) or set(row)!={'dispatcher','request','may_return'}
                or type(row['may_return'])is not bool for row in declarations)):
        raise StockInputError('Native Fn dispatchers require explicit complete declarations')
    entries=[function_reference(firmware,row['dispatcher'])[0]for row in declarations]
    if len(set(entries))!=len(entries):
        raise StockInputError('Native Fn dispatchers must be distinct')
    routes=[_routes(firmware,row['dispatcher'],row['request'],set(operations.values()),
        may_return=row['may_return'])for row in declarations]
    return {key:set().union(*(route[operation]for route in routes))for key,operation in operations.items()}



@lru_cache(maxsize=None)
def settings(firmware):
    """Settings already offered on each native assignment surface."""
    from decomp.mods.lib.resources.stock_choices import rows
    q = firmware.native_node(firmware.symbol('ui_qfn_catalog_node'))
    q_settings = {firmware.native_node(row['child'])[2] for row in rows(firmware,q)}
    fn_settings = {firmware.graph.nodes[firmware.graph.roots[root]]['setting']
                   for roots in fn_routes(firmware).values() for root in roots}
    return {'q': q_settings, 'fn': fn_settings}


def added_surfaces(firmware, action):
    # Physical flags and the explicit two-mode subset have different value
    # domains from an ordinary stock setting with the same numeric owner.
    native = settings(firmware)
    return {surface for surface, offered in native.items()
            if action['source'] in ('dial','mode') or action['setting'] not in offered}
