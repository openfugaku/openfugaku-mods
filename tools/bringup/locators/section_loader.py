"""Bind the application section loader through the checked SD-boot reader facts.

Each EXR II application loads section 5 and the overlay arena itself, from
functions that first ask the preloaded-section reader (update-load-map.json
``flash_reads.preloaded_readers``) whether a full image already holds them.
``load_overlay_sections`` is the function whose direct reader call follows its
section-6 descriptor lookup (``mov r0, #6`` then ``bl`` the descriptor getter
that the section-5 loader calls with ``#5``). ``flashloader_task`` is its
unique direct caller. The same byte rule runs on the reference, where it must
reproduce the maintained names, and on the target. Static only.
"""
import json

SYMBOLS = ('load_overlay_sections', 'flashloader_task')
OVERLAY_SECTION = 6
SECTION5 = 5


def _branch_target(instruction):
    if instruction.mnemonic != 'bl' or not instruction.op_str.startswith('#'):
        return None
    return int(instruction.op_str[1:], 16)


def _section_lookup(code):
    """(section, descriptor getter) of the last ``mov r0, #N; bl D`` pair, or None."""
    found = None
    for first, second in zip(code, code[1:]):
        target = _branch_target(second)
        if (target is not None and first.mnemonic == 'mov'
                and first.op_str.startswith('r0, #')):
            found = int(first.op_str.split('#', 1)[1], 0), target
    return found


def locate(image):
    """Return the loader roles of one firmware image, or raise ValueError."""
    document = json.loads((image.entry['_dir'] / 'update-load-map.json').read_text())
    if document['firmware_id'] != image.entry['id']:
        raise ValueError('section loader: SD-boot facts belong to another firmware')
    readers = document['facts']['flash_reads']['value']['preloaded_readers']
    if len(readers) != 1:
        raise ValueError('section loader: expected one preloaded-section reader')
    reader = readers[0]['entry']
    sites = []
    for site in readers[0]['direct_call_sites']:
        owner, _ = image.function_at(site)
        code = image.instructions(owner, site - owner + 12)
        if len(code) * 4 != site - owner + 12 or _branch_target(code[-3]) != reader or code[-3].address != site:
            raise ValueError(f'section loader: no bl reader at {site:#x}')
        # A section loader branches to its preloaded path when the reader returns nonzero.
        branches = (code[-2].mnemonic, code[-2].op_str, code[-1].mnemonic) == ('cmp', 'r0, #0', 'bne')
        sites.append(dict(site=site, owner=owner, lookup=_section_lookup(code[:-3]) if branches else None))
    overlay = [s for s in sites if s['lookup'] and s['lookup'][0] == OVERLAY_SECTION]
    section5 = [s for s in sites if s['lookup'] and s['lookup'][0] == SECTION5]
    if len(overlay) != 1 or len(section5) != 1 or overlay[0]['lookup'][1] != section5[0]['lookup'][1]:
        raise ValueError('section loader: need one section-5 and one section-6 reader call '
                         'through the same descriptor getter')
    loader = overlay[0]['owner']
    callers = list(image.direct_call_sites(loader))
    if len(callers) != 1:
        raise ValueError(f'section loader: {len(callers)} direct callers of the overlay loader, need one')
    task, _ = image.function_at(callers[0])
    return dict(load_overlay_sections=loader, flashloader_task=task, call_site=callers[0],
                reader=reader, reader_site=overlay[0]['site'], section5_loader=section5[0]['owner'],
                section5_reader_site=section5[0]['site'],
                descriptor_getter=overlay[0]['lookup'][1])


def resolve(resolver, name, reference, address):
    from .symbol_resolution import reference_symbols
    source = resolver.target.cached('section_loader_source', lambda: locate(resolver.source))
    symbols = reference_symbols()
    if any(source[role] != symbols.get(role) for role in SYMBOLS):
        raise ValueError('section loader: the byte rule does not reproduce the reference names')
    if source[name] != address:
        raise ValueError('section loader: reference address differs from the canonical symbol')
    target = resolver.target.cached('section_loader', lambda: locate(resolver.target))
    result = dict(unit='main', address=target[name], reference_address=address,
                  kind='function', grade='weak')
    resolver.target.diagnostics.append(dict(locator='section_loader', symbol=name, result=result,
        source={k: hex(v) for k, v in source.items()}, target={k: hex(v) for k, v in target.items()},
        interpretation='Role from checked SD-boot reader facts and A32 bytes; weak semantic binding.'))
    return result
