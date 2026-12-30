"""Guides for menu choices or components that only some builds link.

A guide marked `needs(item, *labels)` runs only on a build whose menu manifest
links that row and every named choice of it: a linked choice of an
X70_MENU_LINKED_CHOICE row, or one of the declared options a row's compiled
choices list (which a selection's options can shorten). Naming a caption of a
row that declares neither is an error, not a skip. `needs_built(*components)` names mods or libraries
('lib-NAME') of another feature the guide uses; it runs only where the build
manifest contains them. `needs_linked(*symbols)` names a feature's entry points,
such as the SD card film loader, that a selection's options can leave out; it
runs only where the build's link map has them. A module's `WALKTHROUGH_NEEDS_LINKED`
tuple applies the same to every guide it defines. `needs_stock(*symbols)` names stock
functions or tables the body's walkthrough catalog must locate. `needs_capability(*names)` names
hardware the guide drives (`touchscreen`): it runs only on a body whose checked
capability record (`tools/bringup/body_capabilities.json`) has them, so a body
without a touch panel does not run a guide that taps the screen. Every choice a
build does link still needs a passing guide (the option requirements of `check`).
"""
from fujimod.walkthroughs import MenuReference


def needs(item, *labels):
    """Mark a guide as needing a linked menu row and these captions of it, if any."""
    if not isinstance(item, MenuReference) or not isinstance(item.menu, str) or not all(
            isinstance(label, str) and label for label in labels):
        raise ValueError('needs() takes a menu item reference and the choice captions it needs')

    def mark(guide):
        guide.walkthrough_needs = (*getattr(guide, 'walkthrough_needs', ()), (item.menu, None),
                                   *((item.menu, label) for label in labels))
        return guide
    return mark


def needs_binding_action(action):
    """Require an action in the linked controls FUNCTION picker."""
    if not isinstance(action, str) or not action:
        raise ValueError('needs_binding_action() takes a saved action name')

    def mark(guide):
        guide.walkthrough_needs_binding_action = action
        return guide
    return mark


def needs_built(*components):
    """Mark a guide as using these mods or libraries ('lib-NAME') of another feature."""
    if not components or not all(isinstance(name, str) and name for name in components):
        raise ValueError('needs_built() takes mod or library names')

    def mark(guide):
        guide.walkthrough_needs_built = (*getattr(guide, 'walkthrough_needs_built', ()), *components)
        return guide
    return mark


def needs_linked(*symbols):
    """Mark a guide as needing these linked entry points."""
    if not symbols or not all(isinstance(name, str) and name for name in symbols):
        raise ValueError('needs_linked() takes linked symbol names')

    def mark(guide):
        guide.walkthrough_needs_linked = (*getattr(guide, 'walkthrough_needs_linked', ()), *symbols)
        return guide
    return mark


def linked_needs(guide):
    """The entry points a guide needs: its own `needs_linked`, then those its module
    declares for every guide it defines (`WALKTHROUGH_NEEDS_LINKED`), for a module whose
    guides all exercise one design, such as the sectioned SHOOTING MENU."""
    import sys
    module = sys.modules.get(getattr(guide, '__module__', None))
    return (*getattr(guide, 'walkthrough_needs_linked', ()), *getattr(module, 'WALKTHROUGH_NEEDS_LINKED', ()))


def needs_stock(*symbols):
    """Mark a guide as using stock symbols the body's walkthrough catalog locates
    (`addresses`): a body whose stock firmware has no such function or table
    (the X-E2's ISO AUTO has no columns node) does not offer the guide."""
    if not symbols or not all(isinstance(name, str) and name for name in symbols):
        raise ValueError('needs_stock() takes stock symbol names')

    def mark(guide):
        guide.walkthrough_needs_stock = (*getattr(guide, 'walkthrough_needs_stock', ()), *symbols)
        return guide
    return mark


def needs_firmware_path(*keys):
    """Mark a guide as reading these path fields of the body's firmware record
    (`menu_parity`): a body without them does not offer the guide."""
    if not keys or not all(isinstance(name, str) and name for name in keys):
        raise ValueError('needs_firmware_path() takes firmware path keys')

    def mark(guide):
        guide.walkthrough_needs_firmware_path = (*getattr(guide, 'walkthrough_needs_firmware_path', ()), *keys)
        return guide
    return mark


def needs_capability(*names):
    """Mark a guide as driving body hardware: a capability name of the checked
    body table (`touchscreen`), `control:ID` for a physical control, or
    `key:NAME` for whichever control presses the stock key NAME (`key:DELETE`)."""
    from tools.bringup.applicability import CAPABILITY_NAMES, CONTROL, KEY
    if not names or not all(name in CAPABILITY_NAMES
                            or any(name.startswith(form) and len(name) > len(form) for form in (CONTROL, KEY))
                            for name in names):
        raise ValueError('needs_capability() takes body capability names (' + ', '.join(sorted(CAPABILITY_NAMES))
                         + '), control:ID or key:NAME')

    def mark(guide):
        guide.walkthrough_needs_capability = (*getattr(guide, 'walkthrough_needs_capability', ()), *names)
        return guide
    return mark


def body_of(entry):
    """The catalog body id of a firmware registry entry. The checked capability
    table covers the EXR Processor II bodies; `unoffered` gates any other body
    only by the `control:ID` and `key:NAME` its own catalog controls answer."""
    from tools.bringup.applicability import body_id
    return body_id(entry)


def has_capability(camera, name):
    """Whether the camera's body has this capability or `control:ID`: for a
    guide that works on every body but drives hardware only some have.

    The checked capability table (`tools/bringup/body_capabilities.json`) covers
    the EXR Processor II bodies, and `unoffered` gates those bodies by it. Every
    other body (every X-Processor 4 body) has no checked capability record, so no
    capability is claimed for it, while a `control:ID` is answered from the body's
    own catalog controls. A guide that runs on such a body therefore reads an
    absence here instead of a missing table key.
    """
    from tools.bringup.applicability import CONTROL, KEY, capabilities, capability_present, controls, key_control
    body = camera.catalog.data['body_id']
    body_facts = capabilities()
    if body in body_facts:
        return capability_present(body, name, body_facts, controls)
    if not name.startswith((CONTROL, KEY)):
        return False
    try:
        present = controls(body)
    except OSError:
        return False
    if name.startswith(KEY):
        return key_control(present, name[len(KEY):]) is not None
    return name[len(CONTROL):] in present


def unoffered(guide, menu_rows, built=None, linked=None, body=None, stock=None, paths=None):
    """Why this build does not offer what the guide needs, or None when it does.
    `menu_rows` indexes the linked rows by name. `built` holds the build's
    components (mods and lib-NAME libraries), and `linked` its symbol names.
    `body` is the catalog body id (`body_of`); a body outside the checked
    capability table is gated only by `control:ID` and `key:NAME`. `stock` holds the stock symbol names the body's
    catalog locates, and `paths` the path fields of the body's firmware record;
    None means unknown, which gates nothing.
    A guide's optional `walkthrough_environment` check can report an unmet
    emulator prerequisite after these build and body checks.
    """
    if body is not None:
        from tools.bringup.applicability import CONTROL, KEY, capabilities, capability_present, controls
        body_facts = capabilities()
        needed = getattr(guide, 'walkthrough_needs_capability', ())
        if body not in body_facts:
            # No checked capability record: only the body's own catalog controls answer.
            needed = [name for name in needed if name.startswith((CONTROL, KEY))]
        try:
            absent = [name for name in needed if not capability_present(body, name, body_facts, controls)]
        except OSError:
            absent = []  # a body with no catalog controls is not gated
        if absent:
            return 'the body has no ' + ', '.join(absent)
    missing = [name for name in getattr(guide, 'walkthrough_needs_built', ()) if built is None or name not in built]
    if missing:
        return 'the build has no ' + ', '.join(missing)
    unlinked = [name for name in linked_needs(guide) if linked is None or name not in linked]
    if unlinked:
        return 'the build links no ' + ', '.join(unlinked)
    no_path = [name for name in getattr(guide, 'walkthrough_needs_firmware_path', ())
               if paths is not None and name not in paths]
    if no_path:
        return 'the firmware record has no ' + ', '.join(no_path)
    unlocated = [name for name in getattr(guide, 'walkthrough_needs_stock', ())
                 if stock is not None and name not in stock and name not in (linked or ())]
    if unlocated:
        return 'the body locates no stock ' + ', '.join(unlocated)
    for name, label in getattr(guide, 'walkthrough_needs', ()):
        row = menu_rows.get(name)
        if row is None:
            return f'{name} is not linked'
        if row.get('linked_choices') and row.get('surfaces') == []:
            return f'{row["label_text"]} has no visible choice row in this build'
        if label is None:
            continue
        if row.get('linked_choices'):
            choices = {choice['label']: choice['linked'] for choice in row['linked_choices']}
            if label not in choices:
                raise ValueError(f'{name} has no linked choice {label!r}')
            offered = choices[label]
        elif row.get('options'):
            offered = label in {option['name'] for option in row['options']}
        else:
            raise ValueError(f'{name} declares no choices: needs() names choices whose presence '
                             'depends on the build')
        if not offered:
            return f'{row["label_text"]} offers no {label} in this build'
    if action := getattr(guide, 'walkthrough_needs_binding_action', None):
        from .target import linked_menu_manifest
        from decomp.mods.controls.walkthroughs.picker import binding_action_names

        manifest = linked_menu_manifest()
        owner = menu_rows.get('bindings_action_row')
        if owner is None:
            return 'the build has no linked controls FUNCTION picker'
        # Only the EXR Processor II build reads the picker's compiled choices (mod_menu_manifest.py).
        choices = manifest['walkthrough'].get('binding_choices', {}).get(str(owner['address']))
        if choices is None:
            return "the build does not record the controls FUNCTION picker's choices"
        if action not in binding_action_names(choices, {row['address']: row for row in menu_rows.values()}):
            return f'the compiled controls FUNCTION picker offers no {action}'
    environment = getattr(guide, 'walkthrough_environment', None)
    return environment() if environment is not None else None
