"""AArch64 menu-node block: its base, the cursor offset and the terminal field.

ARM32 bodies keep the node pointer, a spare word and the row cursor in the
first twelve bytes of the menu state (cursor = base + 8). AArch64 widens the
node pointer to eight bytes, which moves the cursor to base + 0xc, and pads the
block to an eight-byte multiple, which moves the terminal field from the last
word to the last-but-one word of the block. The block base is derived from the
code rather than assumed: the navigator that steps the cursor first loads the
node pointer from it, and the reset routine zero-fills and snapshots it whole.
"""
from capstone.arm64 import ARM64_OP_MEM
from . import service_session

MAX_EXTENT = 0x10000
POINTER_BYTES = 8


def _node_pointer(corpus, cursor, navigator):
    """Address of the eight-byte pointer load that precedes the cursor word."""
    size = service_session.inspect(corpus).size(navigator)
    found = set()
    for ins, before, _ in corpus.dataflow(navigator, size):
        ops = ins.operands
        if (ins.mnemonic != 'ldr' or len(ops) != 2 or ops[1].type != ARM64_OP_MEM or ops[1].mem.index
                or not ins.reg_name(ops[0].reg).startswith('x')):
            continue
        base = before.get(corpus.register(ins, ops[1].mem.base))
        if base is not None:
            address = base[0] + ops[1].mem.disp
            if 8 <= cursor - address <= 0x20:
                found.add(address)
    if len(found) != 1:
        raise ValueError(f'Menu navigator loads {len(found)} node pointers below the cursor word')
    return found.pop()


def node_layout(corpus):
    """Node base, pointer width and cursor offset, from the cursor navigator."""
    from .state_hints import cursor
    address, proof = cursor(corpus)
    if corpus.arch != 'aarch64' or 'navigator' not in proof:
        raise ValueError('Menu node layout needs the unnamed AArch64 cursor navigator')
    base = _node_pointer(corpus, address, proof['navigator'])
    offset = address - base
    if offset % 4:
        raise ValueError('Menu cursor word is not word-aligned within its node block')
    return dict(base=base, pointer_bytes=POINTER_BYTES, cursor=address, cursor_offset=offset,
                navigator=proof['navigator'])


def _reset_probe(corpus, view, entry, base):
    """Zero-fill of the block, a whole-block snapshot and an inline test of its terminal word."""
    size = view.size(entry)
    if size > 0x400:
        raise ValueError('Not a bounded reset routine')
    calls = list(corpus.call_arguments(entry, size))
    if not calls:
        raise ValueError('Reset lacks calls')
    clear_pc, _, clear = calls[0]
    extent = clear.get('x2', 0)
    if clear.get('x0') != base or clear.get('x1') != 0 or not 0x20 <= extent <= MAX_EXTENT or extent % 8:
        raise ValueError('Reset lacks a bounded full-block zero fill')
    copies = [pc for pc, _, args in calls[1:] if args.get('x1') == base and args.get('x2') == extent
              and args.get('x0') not in (None, base)]
    if not copies:
        raise ValueError('Reset lacks a matching whole-block copy')
    terminal = []
    for load, address in corpus.load_references(entry, size):
        following = next((i for i in corpus.instructions(load.address + 4, 4)), None)
        name = load.reg_name(load.operands[0].reg)
        if (load.mnemonic == 'ldr' and name.startswith('w') and base + extent - 8 <= address < base + extent - 4
                and following is not None and following.mnemonic == 'cmp' and following.op_str == f'{name}, #1'):
            terminal.append((address, load, following))
    if len(terminal) != 1:
        raise ValueError('Reset lacks one inline test of the terminal word')
    address, load, test = terminal[0]
    return address, dict(reset=entry, zero_fill=clear_pc, state_bytes=extent, copy=copies[-1],
                         load_instruction=load.address, load_bytes=load.bytes.hex(), test_instruction=test.address)


def _leaf_getter(corpus, view, address):
    """A three-instruction getter returning the terminal word, if the index has one."""
    found = []
    for row in view.incoming(address):
        entry = row['function']
        if entry is None or entry in found or view.size(entry) != 12:
            continue
        code = corpus.instructions(entry, 12)
        if [i.mnemonic for i in code] == ['adrp', 'ldr', 'ret'] and code[1].op_str.startswith('w0'):
            found.append(entry)
    return found


def terminal_field(corpus):
    """Address of the terminal ("menu active") word of the menu-node block."""
    layout = node_layout(corpus)
    base = layout['base']
    view = service_session.inspect(corpus)
    accepted = {}
    for entry in sorted({row['function'] for row in view.incoming(base) if row['function'] is not None}):
        try:
            address, proof = _reset_probe(corpus, view, entry, base)
        except (ValueError, KeyError, IndexError):
            continue
        accepted.setdefault(address, []).append(proof)
    if len(accepted) != 1:
        raise ValueError(f'Menu reset: {len(accepted)} checked terminal-word results')
    address, proofs = next(iter(accepted.items()))
    if len(proofs) != 1:
        raise ValueError('Menu reset: several routines test the terminal word')
    getters = _leaf_getter(corpus, view, address)
    return address, dict(proofs[0], node=base, cursor_offset=layout['cursor_offset'],
                         pointer_bytes=layout['pointer_bytes'], navigator=layout['navigator'], getters=getters)
