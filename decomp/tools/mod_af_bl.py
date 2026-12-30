"""Body-specific AF BL-hook selection for x100t-111.

The 13 ``X70_HOOK_BL`` sites below move inside their caller bodies on
x100t-111, so the generic paired-offset relocation (which preserves the X70
in-body offset) lands on the wrong instruction. Each selector decodes the
source BL and re-selects the matching direct BL in the paired target body:

* direct-callee sites map the source BL's callee to x100t through the symbol
  map and pick the same-ordinal BL to that callee in the target body, exactly
  the Nth-direct-BL correspondence ``verify_call`` proves for ``X70_HOOK_CALL``;
* the two ``operation_dispatch_loader_request`` dispatch sites carry their
  handler in the ``movw/movt r1`` pair just before the BL, so they select by
  the mapped handler pointer instead of the shared loader callee.

The immutable X70 body supplies the expected ordinal in both cases; the target
must hold at least as many matching BLs. The hook set is closed: every other BL
hook of lib/focus/exr2 keeps its X70 offset and falls through to the generic path.
"""
import json

from decomp.tools import mod
from decomp.tools import mod_symbols, stock_code

AF_OWNER = 'lib-focus/exr2/'     # the implementations that own the hooks
FIRMWARE = 'x100t-111'

# Every paf_task dispatch BL targets this loader. Its dispatch BLs are selected
# by the handler pointer in the preceding movw/movt r1 pair, not the shared
# callee, so they are treated separately.
LOADER_CALLEE = 'operation_dispatch_loader_request'

# Reviewed handler pins for the two paf_task dispatch sites. paf_correlate_group
# is already in the symbol map; paf_combine_area_result is not yet, so its
# target entry is pinned from the reviewed dispatch evidence (movw/movt r1
# 0x13364b0 precedes the loader BL in x100t paf_task).
HANDLER_PINS = {
    0x134A20C: 0x1335DC0,   # paf_correlate_group
    0x134AC34: 0x13364B0,   # paf_combine_area_result
}

# The 13 divergent BL hooks, keyed by (caller, source in-body offset) -> name.
AF_BL_SITES = {
    ('paf_task', 0x0DC): 'FM_FocusExr2_measureStart',
    ('paf_task', 0x424): 'FM_FocusExr2_job',
    ('paf_task', 0x588): 'FM_FocusExr2_groupRead',
    ('paf_task', 0x6A0): 'FM_FocusExr2_combine',
    ('paf_correlate_group', 0x2A4): 'af_donor_minimum_hook',
    ('paf_correlate_group', 0x2C0): 'af_donor_minimum_hook',
    ('paf_correlate_group', 0x524): 'af_donor_minimum_hook',
    ('paf_correlate_group', 0x53C): 'af_donor_minimum_hook',
    ('paf_correlate_group', 0x31C): 'af_donor_quality_hook',
    ('paf_correlate_group', 0x678): 'af_donor_quality_hook',
    ('s54_build_display_selection_packet', 0xDF8): 'FM_FocusExr2_scanReport',
    ('s54_publish_s1_contrast_focus_result', 0x14C): 'FM_FocusExr2_scanReport',
    ('s54_publish_s1_sweep_trajectory', 0x24C): 'FM_FocusExr2_scanFit',
}


def _direct_bls(read, ranges, destination):
    """(address, word, cond) of each direct BL to ``destination``, in order."""
    found = []
    for lo, hi in ranges:
        if lo % 4 or hi % 4:
            raise stock_code.SymbolError('AF BL selector requires aligned A32 body ranges')
        for address in range(lo, hi, 4):
            word = int.from_bytes(read(address, 4), 'little')
            branch = mod.decode_branch(word, address)
            if branch and branch['link'] and branch['target'] == destination:
                found.append((address, word, branch['cond']))
    return sorted(set(found))


def _r1_handler(read, address):
    """The 32-bit value a movw/movt r1 pair builds just before ``address``."""
    for step in range(1, 9):
        pair = stock_code.mov_pointer(read, address - 4 * step)
        if pair and pair[1] == '1':
            return pair[3]
    return None


def _handler_bls(read, ranges, handler):
    """(address, word, cond) of each direct BL whose movw/movt r1 builds ``handler``."""
    found = []
    for lo, hi in ranges:
        for address in range(lo, hi, 4):
            word = int.from_bytes(read(address, 4), 'little')
            branch = mod.decode_branch(word, address)
            if branch and branch['link'] and _r1_handler(read, address) == handler:
                found.append((address, word, branch['cond']))
    return sorted(set(found))


def _target_entry(rows, x70_address, kind):
    """The unique target address for a reference address of ``kind``, or None."""
    if isinstance(rows, mod_symbols.SymbolRows):
        peers = rows.at_reference_address(x70_address, kind)
    else:
        peers = tuple(row for row in rows.values() if row.get('kind') == kind
                      and row.get('x70_address') and int(row['x70_address'], 0) == x70_address)
    destinations = {int(r['other_address'], 0) for r in peers if r.get('other_address')}
    if len(destinations) == 1:
        return destinations.pop()
    if len(destinations) > 1:
        raise stock_code.SymbolError(f'AF BL selector: 0x{x70_address:x} maps to conflicting targets')
    return None


def site_policy(target, rows):
    def verify(hook, row, source_read, target_read, source_address):
        if target.get('firmware') != FIRMWARE or not str(hook.get('mod')).startswith(AF_OWNER) or hook.get('kind') != 1:
            return None
        site = hook.get('site')
        if not site or AF_BL_SITES.get(tuple(site)) != hook.get('name'):
            return None
        caller, offset = site
        cr = rows[caller]
        if cr.get('kind') != 'function':
            raise stock_code.SymbolError('AF BL selector requires a function caller mapping')
        if source_address != int(cr['x70_address'], 0) + offset:
            raise stock_code.SymbolError('AF BL hook source address differs from its declared site')
        source_word = int.from_bytes(source_read(source_address, 4), 'little')
        branch = mod.decode_branch(source_word, source_address)
        if not branch or not branch['link']:
            raise stock_code.SymbolError('AF BL hook stock word is not a direct BL')
        source_ranges = json.loads(cr['x70_ranges'])
        target_ranges = json.loads(cr['other_ranges'])
        loader_x70 = int(rows[LOADER_CALLEE]['x70_address'], 0)
        callee_x70 = branch['target']
        contract = {}
        if callee_x70 == loader_x70:
            # Dispatched-handler site: select by the handler pointer, not the loader callee.
            handler_x70 = _r1_handler(source_read, source_address)
            handler_target = _target_entry(rows, handler_x70, 'function')
            if handler_target is None:
                handler_target = HANDLER_PINS.get(handler_x70)
            if handler_target is None:
                raise stock_code.SymbolError(f'AF BL handler 0x{handler_x70:x} has no target mapping')
            source_bls = _handler_bls(source_read, source_ranges, handler_x70)
            target_bls = _handler_bls(target_read, target_ranges, handler_target)
            contract = dict(handler=hex(handler_target))
        else:
            destination = _target_entry(rows, callee_x70, 'function')
            if destination is None:
                raise stock_code.SymbolError(f'AF BL callee 0x{callee_x70:x} has no target mapping')
            source_bls = _direct_bls(source_read, source_ranges, callee_x70)
            target_bls = _direct_bls(target_read, target_ranges, destination)
            contract = dict(callee=hex(destination))
        try:
            index = [address for address, _, _ in source_bls].index(source_address)
        except ValueError as error:
            raise stock_code.SymbolError('AF BL source site is not a direct BL in its declared body') from error
        if index >= len(target_bls):
            raise stock_code.SymbolError('AF BL target body has fewer matching BLs than the declared ordinal')
        b, bw, bc = target_bls[index]
        ac = branch['cond']
        if ac != bc:
            raise stock_code.SymbolError('AF BL selected call branch condition changed')
        selector = dict(caller=caller, ordinal=index + 1,
                        expected_count=len(source_bls), target_count=len(target_bls),
                        x70_address=hex(source_address), address=hex(b),
                        x70_unit=cr.get('x70_unit', 'main'), other_unit=cr.get('other_unit', 'main'),
                        **contract)
        return dict(name=hook['name'], symbol=caller,
                    offset=b - int(cr['other_address'], 0),
                    x70_address=source_address, address=b,
                    other_unit=cr.get('other_unit', 'main'),
                    x70_word=source_word, stock_word=bw, expected_word=bw,
                    normalized=None, kind=1,
                    semantic_site=dict(af_bl=selector))

    return verify
