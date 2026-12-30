"""Execute the validated profile graph inside the canonical boot factory.

Constructors and scenario hooks are supplied by boot.py. This module owns no
board constructor, firmware selection, device list or per-body branches.
"""

def select_models(profile, options):
    """Resolve declared model choices before constructing any device."""
    from dataclasses import replace
    from .profile import ProfileError, apply_model_choice, freeze, thaw, validate_graph
    if not any('model_choices' in node for node in profile.board['devices']):
        return profile
    body=thaw(profile.board)
    for node in list(body['devices']):
        choices=node.pop('model_choices',None)
        if choices is None:continue
        option=choices['option']
        if option not in options:raise ProfileError('Missing graph selection input: '+option)
        selected=options[option]
        if selected is None:continue
        if not isinstance(selected,str) or selected not in choices['models']:
            raise ProfileError('Unsupported model selection for '+option+': '+str(selected))
        apply_model_choice(body,node,choices['models'][selected])
    validate_graph(body)
    return replace(profile,board=freeze(body))

def nodes_for_entry(profile, entry):
    if entry not in ('rom', 'loader'):
        raise ValueError('Unknown graph boot entry: ' + str(entry))
    return {node['name']: node for node in profile['devices']
            if entry in node.get('boot_entries', ('rom', 'loader'))}


def wire_graph(board, profile, builders, after_attach, *, instances, entry):
    nodes = nodes_for_entry(profile, entry)
    pending = iter(name for name in profile['attachment_order'] if name in nodes)
    next_attach = next(pending, None)
    for name in profile['construction_order']:
        if name not in nodes:
            continue
        node = nodes[name]
        for reference in node.get('refs', {}).values():
            if reference not in instances:
                raise ValueError('Unconstructed graph dependency: ' + reference)
        try:
            build = builders[node['kind']]
        except KeyError:
            raise ValueError('No constructor for graph kind: ' + node['kind']) from None
        instances[name] = build(**node.get('parameters', {}),
                                **{key:instances[ref] for key,ref in node.get('refs', {}).items()})
        while next_attach in instances:
            device = instances[next_attach]
            board.attach(device)
            after_attach(nodes[next_attach]['kind'], device)
            next_attach = next(pending, None)
    if next_attach is not None:
        raise ValueError('Graph did not construct every attachment')
