"""Film enum sites through checked setting dispatch and recursive query roles."""
import hashlib
import json
import re

from decomp.tools import mod_symbols as maps
from decomp.tools import stock_code
from tools import stock_facts


ROOT = 'ui_setting_availability'
CONVERSION = 'ui_film_conversion'
COMPATIBILITY = 'ui_table_resolve_film_sim_18'
# Checked prologues (saves, frame, locals, setting register, guard window,
# result register). The X70 family keeps the setting in R8 and also saves SL;
# X30 keeps it in R7 and zeroes a larger local block before its guarded
# dispatch; the 2013 bodies (X20 1.03 0x106aeac) keep it in R5 and the result
# in R4.
ABIS = (
    ('{r4, r5, r6, r7, r8, sl, fp, lr}', 'fp, sp, #0x1c', 'sp, sp, #0x28', 'r8', 0x80, 'r5'),
    ('{r4, r5, r6, r7, r8, fp, lr}', 'fp, sp, #0x18', 'sp, sp, #0x134', 'r7', 0x100, 'r5'),
    ('{r4, r5, r6, r7, fp, lr}', 'fp, sp, #0x14', 'sp, sp, #8', 'r5', 0x80, 'r4'),
)


def instruction(read, address):
    ins = stock_code.instruction(read, address)
    return ins.mnemonic, ins.op_str


def dispatch(read, entry):
    """Bound the dispatch by its guarded table and reachable shared epilogue.

    The frozen corpus may own only the entry block of this switch. This checks
    the actual jump table and return path instead of widening that corpus row.
    """
    prologue = [instruction(read,entry+n*4) for n in range(4)]
    for saves,frame,locals_,setting,window,result in ABIS:
        if prologue == [('push',saves),('add',frame),('sub',locals_),('mov',setting+', r0')]:
            break
    else:
        raise stock_code.SymbolError('Film availability lacks the checked saved-register ABI')
    restore = saves.removesuffix('lr}')+'pc}'
    hits = []
    for address in range(entry+8,entry+window,4):
        if instruction(read,address) != ('ldrls','pc, [pc, r3, lsl #2]'):
            continue
        compare = instruction(read,address-4)
        if compare[0] != 'cmp':continue
        if compare[1] == 'r3, r2':
            load = instruction(read,address-8)
            if load[0] != 'movw' or not load[1].startswith('r2, #'):continue
            bound = int(load[1].split('#')[1],0)
            subtract = address-12
        elif compare[1].startswith('r3, #'):
            bound = int(compare[1].split('#')[1],0)
            subtract = address-8
        else:continue
        if instruction(read,subtract) != ('sub',f'r3, {setting}, #5') or not 1 <= bound < 4096:
            continue
        branch = instruction(read,address+4)
        if branch[0] != 'b':continue
        default = int(branch[1].removeprefix('#'),0)
        if instruction(read,default) != ('mov',result+', #0') or instruction(read,default+4)[0] != 'b':
            continue
        join = int(instruction(read,default+4)[1].removeprefix('#'),0)
        pending, seen, returns, switches = [join], set(), set(), []
        while pending:
            pc = pending.pop()
            if pc in seen:continue
            if not entry <= pc < entry+0x10000 or len(seen) >= 2048:
                raise stock_code.SymbolError('Film availability postamble escapes its bounded window')
            seen.add(pc)
            op, args = instruction(read,pc)
            if op == 'pop' and args == restore:
                returns.add(pc);continue
            switch = re.fullmatch(r'pc, \[pc, (r\d+), lsl #2\]',args)
            if op == 'ldrls' and switch:
                compare = instruction(read,pc-4)
                match = re.fullmatch(switch[1]+r', #(0x[0-9a-f]+|\d+)',compare[1])
                if compare[0] != 'cmp' or not match or not 0 <= int(match[1],0) < 4096:
                    raise stock_code.SymbolError('Film postamble switch lacks an immediate upper bound')
                count = int(match[1],0)+1
                targets = [int.from_bytes(read(pc+8+n*4,4),'little') for n in range(count)]
                if any(value % 4 or not pc+8+count*4 <= value < entry+0x10000 for value in targets):
                    raise stock_code.SymbolError('Film postamble switch escapes its bounded window')
                switches.append(dict(address=pc+8,size=count*4,sha256=stock_code.digest(read(pc+8,count*4))))
                pending.extend([pc+4,*targets])
            elif op in ('bl','blx'):
                pending.append(pc+4)
            elif op == 'b':pending.append(int(args.removeprefix('#'),0))
            elif re.fullmatch(r'b(?:eq|ne|hs|lo|mi|pl|vs|vc|hi|ls|ge|lt|gt|le)',op):
                pending.extend([pc+4,int(args.removeprefix('#'),0)])
            elif 'pc' in args.split(', ')[0] or op == 'bx' or (op.startswith(('pop','ldm')) and 'pc' in args):
                raise stock_code.SymbolError(f'Film availability postamble has an unchecked PC write at {pc:#x}: {op} {args}')
            else:pending.append(pc+4)
        if len(returns) != 1:
            raise stock_code.SymbolError('Film availability lacks one shared return')
        end = next(iter(returns))+4
        table = address+8
        targets = [int.from_bytes(read(table+n*4,4),'little') for n in range(bound+1)]
        if any(value % 4 or not table+(bound+1)*4 <= value < end for value in targets):
            raise stock_code.SymbolError('Film availability jump table escapes the checked body span')
        hits.append(dict(entry=entry,end=end,table=table,first=5,targets=targets,result=result,
            prefix_sha256=stock_code.digest(read(entry,table-entry)),
            table_sha256=stock_code.digest(read(table,(bound+1)*4)),
            postamble_switches=switches,
            postamble_sha256=stock_code.digest(b''.join(read(pc,4) for pc in sorted(seen)))))
        break
    if len(hits) != 1:
        raise stock_code.SymbolError('Film availability lacks one guarded setting dispatch')
    return hits[0]


def queries(read, body, setting, native):
    """Exactly the recursive setting-level queries, with their result/branch ABI.

    `native` is the body's native film count, the value that asks about the
    whole setting (X70 14, X20 13)."""
    sites = []
    entry,end = body['entry'],body['end']
    for address in range(entry,end-19,4):
        # Cheap word filter avoids decoding the jump-table payload as code.
        if int.from_bytes(read(address+4,4),'little') != 0xe3a01000|native:continue
        if instruction(read,address) not in (('movw',f'r0, #{setting:#x}'),('mov',f'r0, #{setting:#x}')):continue
        if instruction(read,address+8) != ('bl',f'#{entry:#x}'):continue
        if instruction(read,address+12) != ('mov',body['result']+', r0'):continue
        op,args = instruction(read,address+16)
        if op != 'b' or not entry <= int(args.removeprefix('#'),0) < end:continue
        sites.append(address+4)
    if len(sites) != 2:
        raise stock_code.SymbolError(f'Film availability needs two recursive film queries, found {len(sites)}')
    return sites


def reference_film_sites(read, entry, setting, native):
    """The reference availability's setting-level film comparison and its two
    recursive whole-setting queries (cmp r6, #native; mov r1, #native)."""
    body = dispatch(read, entry)
    case = body['targets'][setting-body['first']]
    if instruction(read, case) != ('cmp', f'r6, #{native:#x}'):
        raise stock_code.SymbolError('Reference film availability case lacks its setting-level comparison')
    return case, queries(read, body, setting, native)


def reference_resolver_columns(read, ranges):
    """The column-count argument site in the reference film resolver."""
    return compatibility_columns(read, dict(x70_ranges=json.dumps(ranges)), 'x70')


def reference_table_pointer(read, ranges, table):
    """(site, register) of the one MOVW/MOVT pair loading `table` in the reference resolver."""
    sites = []
    for lo, hi in ranges:
        for at in range(lo, hi-4, 4):
            low, high = instruction(read, at), instruction(read, at+4)
            low_match = low[0] == 'movw' and re.fullmatch(r'(r\d+), #(0x[0-9a-f]+|\d+)', low[1])
            high_match = high[0] == 'movt' and re.fullmatch(r'(r\d+), #(0x[0-9a-f]+|\d+)', high[1])
            if (low_match and high_match and low_match[1] == high_match[1]
                    and int(high_match[2], 0) << 16 | int(low_match[2], 0) == table):
                sites.append((at, low_match[1]))
    if len(sites) != 1:
        raise stock_code.SymbolError(f'Reference film resolver loads table {table:#x} {len(sites)} times; one is required')
    return sites[0]


def compatibility_columns(read, row, prefix):
    """The resolver's one column-count argument: mov r3, #n; str r3, [sp, #4]."""
    (lo, hi), = json.loads(row[prefix+'_ranges'])
    sites = [at for at in range(lo, hi-4, 4) if instruction(read, at+4) == ('str', 'r3, [sp, #4]')
             and re.fullmatch(r'mov r3, #(0x[0-9a-f]+|\d+)', ' '.join(instruction(read, at)))]
    if len(sites) != 1:
        raise stock_code.SymbolError(f'Film compatibility resolver needs one column-count argument, found {len(sites)}')
    return sites[0]


BRACKET_SLOT = re.compile(r'ui_film_bracket_\d_conversion_slot')


def bracket_slot(target, rows, hook, row, lr, rr, a):
    """A per-mode bracket slot word, bound to its own setting code's located table.

    X70 points every bracket slot at one table; X30 gives each bracket mode its
    own byte-identical copy. The X70 word is the source table of the slot's
    reference code; the target expectation is the table the target fact records
    for the slot's own code. Its bytes, through the terminator row at the body's
    row width, must equal the located table's digest where the fact records one
    (X20 1.03: 13 three-word rows), and otherwise the X70 table's."""
    if hook['kind'] != 3 or hook['expected_symbol'] or hook.get('target_site'):
        return None
    slots = [n for n, r in rows.items() if BRACKET_SLOT.fullmatch(n) and r['kind'] == 'data'
             and int(r['x70_address'], 0) == a]
    if not slots:
        return None
    if len(slots) != 1:
        raise stock_code.SymbolError('Film bracket slot site names more than one slot')
    slot, = slots
    def facts(firmware):
        return json.loads(stock_facts.firmware_file(maps.registry.load(firmware), 'facts.json').read_text())['facts']
    source_facts, target_facts = facts('x70-110'), facts(target['firmware'])
    value = target_facts['mod_symbols']['value']['symbols'][slot]
    left_path, right_path = (value.get(key, '').split('.') for key in ('reference_field', 'field'))
    if (value.get('fact') != 'menu_symbol_tables' or len(left_path) != 3 or len(right_path) != 3
            or left_path[::2] != ['code', 'slot'] or right_path[::2] != ['code', 'slot']):
        raise stock_code.SymbolError('Film bracket slot lacks its checked setting-table role')
    left = source_facts['menu_symbol_tables']['value']['code'][left_path[1]]
    right = target_facts['menu_symbol_tables']['value']['code'][right_path[1]]
    b = int(rows[slot]['other_address'], 0)
    aw, bw = int.from_bytes(lr(a, 4), 'little'), int.from_bytes(rr(b, 4), 'little')
    if (left['slot'] != a or right['slot'] != b or aw != hook['expected'] or aw != left['address']
            or bw != right['address']):
        raise stock_code.SymbolError('Film bracket slot word differs from its located table')
    def size(facts, row):
        return (row['count']+1)*facts['menu_symbol_tables']['value'].get('code_row_bytes', 16)
    if 'sha256' in right:
        if hashlib.sha256(rr(bw, size(target_facts, right))).hexdigest() != right['sha256']:
            raise stock_code.SymbolError('Film bracket table differs from its located table')
    elif size(source_facts, left) != size(target_facts, right) or lr(aw, size(source_facts, left)) != rr(bw, size(target_facts, right)):
        raise stock_code.SymbolError('Film bracket table differs from the X70 table')
    name, offset = hook['site']
    target_offset = b-int(row['other_address'], 0)
    return dict(name=hook['name'], symbol=name, kind=3, offset=target_offset, x70_address=a, address=b,
        other_unit=row.get('other_unit', 'main'), x70_word=aw, stock_word=bw, expected_word=bw,
        normalized=None, semantic_site=dict(
            paired_word=dict(data_symbol=name, source_offset=offset, target_offset=target_offset,
                             exact_slot_symbols=[slot]),
            film_bracket_table=dict(reference_field='.'.join(left_path), field='.'.join(right_path),
                                    reference_table=hex(aw), table=hex(bw))))



def site_policy(target, rows):
    context = None
    def verify(hook,row,lr,rr,a):
        nonlocal context
        selected = bracket_slot(target,rows,hook,row,lr,rr,a)
        if selected is not None:return selected
        if hook['kind'] == 3 and hook['site'][0] == COMPATIBILITY and not hook['expected_symbol']:
            if a != compatibility_columns(lr,row,'x70'):return None
            b = compatibility_columns(rr,row,'other')
            aw,bw = int.from_bytes(lr(a,4),'little'),int.from_bytes(rr(b,4),'little')
            return dict(name=hook['name'],symbol=COMPATIBILITY,kind=3,offset=b-int(row['other_address'],0),
                x70_address=a,address=b,other_unit=row.get('other_unit','main'),x70_word=aw,
                stock_word=bw,expected_word=bw,normalized=None,
                semantic_site=dict(film_compatibility_columns=dict(reference_site=hex(a),site=hex(b))))
        if hook['kind'] != 3 or hook['site'][0] != ROOT or hook['expected_symbol']:
            return None
        if context is None:
            slot = rows.get(CONVERSION)
            if not slot or slot['kind'] != 'data':
                raise stock_code.SymbolError('Film enum sites require the located conversion table')
            document = json.loads(stock_facts.firmware_file(maps.registry.load(target['firmware']), 'facts.json').read_text())
            value = document['facts']['mod_symbols']['value']['symbols'][CONVERSION]
            if value.get('fact') != 'menu_symbol_tables':
                raise stock_code.SymbolError('Film enum sites require checked setting-table roles')
            source_setting = int(value['reference_field'].split('.')[1])
            target_setting = int(value['field'].split('.')[1])
            # The native film count is the setting's located code-row count,
            # the value its availability asks about the whole setting with.
            reference = json.loads(stock_facts.firmware_file(maps.registry.load('x70-110'), 'facts.json').read_text())
            source_native = reference['facts']['menu_symbol_tables']['value']['code'][str(source_setting)]['count']
            native = document['facts']['menu_symbol_tables']['value']['code'][str(target_setting)]['count']
            source = dispatch(lr,int(row['x70_address'],0))
            other = dispatch(rr,int(row['other_address'],0))
            context = source,other,source_setting,target_setting,source_native,native
        source,other,source_setting,target_setting,source_native,native = context
        if not (source['first'] <= source_setting < source['first']+len(source['targets']) and
                other['first'] <= target_setting < other['first']+len(other['targets'])):
            raise stock_code.SymbolError('Film setting role is outside the checked dispatch')
        source_case = source['targets'][source_setting-source['first']]
        target_case = other['targets'][target_setting-other['first']]
        register_mask = None
        if a == source_case:
            b = target_case
            left,right = instruction(lr,a),instruction(rr,b)
            if (left[0] != 'cmp' or right[0] != 'cmp' or left[1] != f'r6, #{source_native:#x}'
                    or right[1] not in (f'r6, #{native:#x}',f'r7, #{native:#x}')):
                raise stock_code.SymbolError('Film setting-level enum comparison differs')
            # The two initial saves preserve the incoming value in R6/R7;
            # require that the selected comparison register actually has it.
            reg = right[1].split(',')[0]
            if not any(instruction(rr,pc)==('mov',reg+', r1')
                       for pc in range(other['entry']+12,other['table']-8,4)):
                raise stock_code.SymbolError('Film comparison register lacks the incoming enum')
            register_mask = 0xf0000
        else:
            source_queries = queries(lr,source,source_setting,source_native)
            if a not in source_queries:return None
            b = queries(rr,other,target_setting,native)[source_queries.index(a)]
        aw,bw = int.from_bytes(lr(a,4),'little'),int.from_bytes(rr(b,4),'little')
        return dict(name=hook['name'],symbol=ROOT,kind=3,offset=b-other['entry'],
            x70_address=a,address=b,other_unit=row.get('other_unit','main'),x70_word=aw,
            stock_word=bw,expected_word=bw,normalized=None,
            semantic_site=dict(film_enum=dict(reference_setting=source_setting,setting=target_setting,
                source={k:v for k,v in source.items() if k not in ('targets','result')},
                target={k:v for k,v in other.items() if k not in ('targets','result')})),
            **(dict(replacement_register_mask=register_mask) if register_mask else {}))
    return verify
