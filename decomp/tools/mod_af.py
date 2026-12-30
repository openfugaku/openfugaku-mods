"""Body-specific AF call-site selection for the shared gate and policy hooks.

The three X70 ``X70_HOOK_CALL`` sites below diverge on x100t-111 in a way the
generic argument-setup witness (_context_call) cannot follow:

* ``x70_af_gate_read`` (peak_gate_position_valid -> configuration_read_i8,
  ordinal 1): X70's first read_i8 (0x135051c) reads e160
  (add r0,r0,#0xe100; add r0,r0,#0x60). On x100t that factory-gate read
  became configuration_read_byte_wrapper, and the first read_i8 (0x133ace4)
  reads e166 (add r0,r5,#0xe100; add r0,r0,#0x66). Both the base register
  (r0 -> r5) and the key (+0x60 -> +0x66) moved, so the ordinal no longer
  lines up and the two-instruction window holds a register the witness
  cannot normalize.

* ``FM_FocusExr2_readInput`` (s54_prepare_auxiliary_pdaf_request ->
  configuration_read_byte, ordinal 2): the e041 read is byte-identical
  (movw r0,#0xe041) but the body gained two reads (2 -> 4 calls) and the site
  is preceded by a branch, so _context_call returns None.

* ``FM_FocusExr2_readInput`` (s54_decide_s1_hybrid_outcome ->
  configuration_read_byte, ordinal 2): X70 reads fb1c here, but x100t's
  decide body folded that read out entirely (its three reads are e06e, e06f,
  e04f). No target site exists, so the hook is dropped on x100t.

Each selector proves the target site from its own bytes -- the immediate that
names the configuration key -- never from an assumption of equal call counts.
"""
import re

from decomp.tools import stock_code

GATE_HOOK = 'x70_af_gate_read'
GATE_CALLER = 'peak_gate_position_valid'
GATE_CALLEE = 'configuration_read_i8'
# The x100t gate-window read: add r0, r5, #0xe100; add r0, r0, #0x66 -> e166.
GATE_BASE = 0xe100
GATE_OFFSET = 0x66

POLICY_HOOK = 'FM_FocusExr2_readInput'
POLICY_CALLEE = 'configuration_read_byte'
DECIDE_CALLER = 's54_decide_s1_hybrid_outcome'
PREP_CALLER = 's54_prepare_auxiliary_pdaf_request'
PREP_KEY = 0xe041  # movw r0, #0xe041


def matches(hook):
    site = hook.get('site', (None,))
    callee = tuple(hook.get('expected_symbol', ()))
    if hook.get('kind') != 8:
        return False
    if hook.get('name') == GATE_HOOK:
        return site[0] == GATE_CALLER and callee == (GATE_CALLEE, 0)
    if hook.get('name') == POLICY_HOOK:
        return (site[0] in (DECIDE_CALLER, PREP_CALLER)
                and callee == (POLICY_CALLEE, 0))
    return False


def _add_parts(read, address):
    """(rd, rn, imm) of an ``add rd, rn, #imm``, or None."""
    instruction = stock_code.instruction(read, address)
    if instruction.mnemonic != 'add':
        return None
    match = re.fullmatch(r'r(\d+), r(\d+), #(0x[0-9a-f]+|\d+)', instruction.op_str)
    if not match:
        return None
    return int(match.group(1)), int(match.group(2)), int(match.group(3), 0)


def _movw_imm(read, address):
    """(rd, imm) of a ``movw rd, #imm``, or None."""
    instruction = stock_code.instruction(read, address)
    if instruction.mnemonic != 'movw':
        return None
    match = re.fullmatch(r'r(\d+), #(0x[0-9a-f]+|\d+)', instruction.op_str)
    if not match:
        return None
    return int(match.group(1)), int(match.group(2), 0)


def _gate_site(rr, target):
    """The target read_i8 whose two-part add builds e166 from r5."""
    for address, word, _ in target:
        high = _add_parts(rr, address - 8)
        low = _add_parts(rr, address - 4)
        if (high and low and high == (0, 5, GATE_BASE)
                and low == (0, 0, GATE_OFFSET)):
            return address, word
    return None


def _prep_site(rr, target):
    """The target read_byte whose argument setup is movw r0, #0xe041."""
    for address, word, _ in target:
        if _movw_imm(rr, address - 4) == (0, PREP_KEY):
            return address, word
    return None


def select(hook, rows, lr, rr, source, target, *, target_firmware):
    """Resolve an x100t AF call site from its configuration-key immediate.

    Returns None when the declared call has no target site (the fb1c read was
    folded out of the x100t decide body), so the hook is skipped.
    """
    if not matches(hook):
        raise stock_code.SymbolError('AF call selection requires its exact hook identity')
    if target_firmware != 'x100t-111':
        raise stock_code.SymbolError('AF call selection is scoped to x100t-111')
    caller, ordinal = hook['site']
    callee, _ = hook['expected_symbol']
    cr = rows[caller]
    declared = source[ordinal - 1][0]
    if caller == DECIDE_CALLER:
        # fb1c was folded out of the x100t decide body: no site to override.
        return None
    if caller == GATE_CALLER:
        found, key = _gate_site(rr, target), GATE_BASE + GATE_OFFSET
    elif caller == PREP_CALLER:
        found, key = _prep_site(rr, target), PREP_KEY
    else:
        raise stock_code.SymbolError('AF call selection names an unknown caller')
    if found is None:
        raise stock_code.SymbolError(f'{caller} -> {callee}: no x100t site for the declared key')
    address, word = found
    selector = dict(caller=caller, callee=callee, ordinal=ordinal,
                    expected_count=len(source), target_count=len(target),
                    x70_address=hex(declared), address=hex(address),
                    x70_unit=cr.get('x70_unit', 'main'), other_unit=cr.get('other_unit', 'main'),
                    contract='af-configuration-key', key=hex(key))
    return dict(name=hook['name'], symbol=caller,
                offset=address - int(cr['other_address'], 0),
                x70_address=declared, address=address,
                other_unit=cr.get('other_unit', 'main'), x70_word=source[ordinal - 1][1],
                stock_word=word, expected_word=word, normalized=None, kind=1,
                semantic_site=selector)
