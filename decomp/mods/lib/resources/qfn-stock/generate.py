#!/usr/bin/env python3
"""Compile stock choice data for Q/Fn from the shared stock action table.

The selected target supplies checked menu/code tables and operation contracts;
no generated output is maintained in Git and no camera is accessed.
"""
import argparse
import json
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[4]
from decomp.mods.lib.resources import stock_choices
from decomp.mods.lib.resources.stock_assignment_catalog import added_surfaces
from decomp.mods.lib.resources.stock_choice_inputs import generate_target_facts

ARTWORK_FACTS = {'iso_auto_artwork': ('FM_STOCK_ISO_AUTO_ARTWORK', 0xff000000, 0xffffffff, 1)}


def _popup_tables_for_setting(firmware, setting):
    chosen = None
    for pointer, node in sorted(firmware.graph.nodes.items()):
        if node['setting'] != setting or len(node['rows']) < 2:
            continue
        if node['kind'] != 4 and any(row['child'] for row in node['rows']):
            continue
        if chosen is None or (node['kind'] == 4 and chosen[1]['kind'] != 4):
            chosen = (pointer, node)
    pinned = stock_choices.popup_pins(firmware.firmware_id).get(setting)
    if pinned is not None:
        chosen = (pinned, firmware.graph.nodes[pinned])
    if chosen is None:
        raise stock_choices.StockInputError(f'Missing stock popup for setting {setting:#x}')
    popup = chosen[0]
    popup_node = firmware.native_node(popup)
    q_catalog = firmware.native_node(firmware.symbol('ui_qfn_catalog_node'))
    q_children = q_records = 0
    for row in stock_choices.rows(firmware, q_catalog):
        qnode = firmware.native_node(row['child'])
        if qnode[2] == setting:
            q_children, q_records = qnode[6], qnode[7]
    return popup, popup_node[6], popup_node[7], q_children, q_records


def _tree_popup_sources(firmware):
    graph = firmware.graph
    roles = firmware.fact('menu_roots')['roles']
    q_catalog = firmware.native_node(firmware.symbol('ui_qfn_catalog_node'))
    q_nodes = {}
    q_counts = {}
    for row in stock_choices.rows(firmware, q_catalog):
        qnode = firmware.native_node(row['child'])
        q_nodes[qnode[2]] = qnode
        q_counts[qnode[2]] = len(firmware.graph.nodes[row['child']]['rows'])

    candidates = {}
    for priority, role in enumerate(('shooting', 'setup')):
        if role not in roles or not 0 <= roles[role] < len(graph.roots):
            raise stock_choices.StockInputError(f'Missing native {role} menu root')
        pending = [graph.roots[roles[role]]]
        visited = set()
        while pending:
            pointer = pending.pop()
            if pointer in visited or pointer not in graph.nodes:
                continue
            visited.add(pointer)
            pending.extend(row['child'] for row in graph.nodes[pointer]['rows']
                           if row['child'])

        for pointer in sorted(visited):
            node = graph.nodes[pointer]
            if (node['setting'] == 5 or len(node['rows']) < 2 or
                    (node['kind'] != 4 and any(row['child'] for row in node['rows']))):
                continue
            setting = node['setting']
            if setting not in firmware.setting_names:
                raise stock_choices.StockInputError(
                    f'Popup {pointer:#x} lacks a setting name')
            q_rows = ({row['key']: row['record'][:2]
                       for row in stock_choices.rows(firmware, q_nodes[setting])}
                      if setting in q_nodes else {})
            signature = tuple((row['key'], row['record'][1],
                               *q_rows.get(row['key'], (0, 0)))
                              for row in node['rows'])
            prior = candidates.get(setting)
            if prior and prior[3] != signature:
                raise stock_choices.StockInputError(
                    f'Popup rows for setting {setting:#x} differ between menu trees')
            if prior is None or (priority, pointer) < (prior[0], prior[1]):
                native = firmware.native_node(pointer)
                qnode = q_nodes.get(setting)
                q_children, q_records = ((qnode[6], qnode[7]) if qnode else (0, 0))
                candidates[setting] = (
                    priority, pointer,
                    (pointer, native[6], native[7], q_children, q_records),
                    signature, len(node['rows']), q_counts.get(setting, 0))

    return [dict(setting=setting, tables=row[2], count=row[4], q_count=row[5])
            for setting, row in sorted(candidates.items())]


# The row icons of the actions that have no stock caption to take one from: a
# glyph of the camera's icon font, or a drawing in qfn-stock-menu/icons.
ACTION_ICONS = {
    'aperture': 0xf1c1,
    'drive': 0xf2a6,
    'exposure_compensation': 0xf03c,
    'focus_mode': 'focus_mode',
    'shutter_speed': 'shutter_speed',
    'wb_kelvin': 0xf1c4,
    'wb_tuning_b': 'wb_shift_b',
    'wb_tuning_r': 'wb_shift_r',
}


def _action_icon(firmware, action):
    """An action's row icon: (declarations, its menu item field).

    A stock caption starts with its own icon, so those actions need none here."""
    if action['caption']:
        return [], ''
    icon = ACTION_ICONS.get(action['id'])
    if icon is None:
        raise stock_choices.StockInputError(
            f'Action {action["id"]} has no stock caption and no entry in ACTION_ICONS')
    if isinstance(icon, int):
        return [], f'    .icon_resource={icon:#x},'
    from hashlib import sha256
    from tools.gvff_from_svg import compile_svg
    source = HERE.parent / 'qfn-stock-menu/icons' / f'{icon}.svg'
    firmware.inputs[str(source.relative_to(ROOT))] = sha256(source.read_bytes()).hexdigest()
    vector = compile_svg(source)
    width, height = (int(value) for value in vector.size)
    name = f'icon_{action["id"]}'
    data = ','.join(str(value) for value in vector.serialize())
    return ([f'static const unsigned char {name}_gvff[] __attribute__((aligned(4))) = {{{data}}};',
             f'static X70_BITMAP_RESOURCE({name}) = {{X70_BITMAP_RESOURCE_MAGIC, {width}, {height}, '
             f'{name}_gvff, sizeof {name}_gvff}};'], f'    .icon_resource=X70_RESOURCE_ID({name}),')


def _pointer_initializers(tables):
    kinds = ('struct x70_menu_node', 'struct x70_menu_child',
             'struct x70_menu_record', 'struct x70_menu_child',
             'struct x70_menu_record')
    return ', '.join(f'(const {kind} *){hex(pointer)}' if pointer else '0'
                     for kind, pointer in zip(kinds, tables))


def _action_callbacks(action):
    current = ('qfn_stock_dial_current' if action['source'] == 'dial' else
               {'drive': 'qfn_stock_drive_current'}.get(
                   action['source'],
                   'qfn_stock_iso_current' if action['setting_name'] == 'UI_SETP_ISO'
                   else 'qfn_stock_current'))
    apply = {'drive': 'qfn_stock_drive_apply'}.get(action['source'], 'qfn_stock_apply')
    return current, apply


def _generation_inputs(firmware_id):
    firmware = stock_choices.inputs(firmware_id)
    actions = stock_choices.curated(firmware_id)
    popup_sources = _tree_popup_sources(firmware)
    catalog = {action['id']: action for action in stock_choices.catalog(firmware_id)}
    field_groups = [catalog[name] for name in stock_choices.curated_names()['stock']
                    if name in catalog and catalog[name].get('fields')]
    field_group_popups = [(action, _popup_tables_for_setting(firmware, action['setting']))
                          for action in field_groups]
    names = {name: key for key, name in firmware.setting_names.items()}
    from hashlib import sha256
    source = HERE.parent/'stock_assignment_catalog.py'
    firmware.inputs[str(source.relative_to(ROOT))] = sha256(source.read_bytes()).hexdigest()
    generator = HERE/'generate.py'
    firmware.inputs[str(generator.relative_to(ROOT))] = sha256(generator.read_bytes()).hexdigest()
    return firmware, actions, popup_sources, field_group_popups, names


def _target_header(firmware, popup_count):
    return ['/* Generated from selected target stock choice inputs. */',
            '#ifndef QFN_STOCK_CATALOG_H', '#define QFN_STOCK_CATALOG_H',
            f'#define QFN_STOCK_POPUP_COUNT {popup_count}',
            f'#define QFN_STOCK_LAST_CAPTION {firmware.supplementary["last_id"]}',
            f'#define QFN_STOCK_LITERAL_LIMIT {firmware.profile["literal_limit"]}', '#endif']


def _value_arrays(actions):
    code = []
    for action in actions:
        name = action['id']
        if action['source'] == 'menu' and not action.get('excluded_keys'):
            continue
        for index, value in enumerate(action['values']):
            if value['flag']:
                code += [f'X70_TEXT_RESOURCE(qvalue_{name}_{index}) = {{',
                         f'    .magic=X70_TEXT_RESOURCE_MAGIC, .text={json.dumps(value["text"])}, .fit_width=96',
                         '};']
        code.append(f'static const struct qfn_stock_value values_{name}[] = {{')
        for index, value in enumerate(action['values']):
            primary = f'X70_RESOURCE_ID(qvalue_{name}_{index})' if value['flag'] else hex(value['primary'])
            fields = [hex(value['key']), hex(value['caption']),
                      json.dumps(value['text']) if value['text'] is not None else '0',
                      primary, hex(value['secondary']), json.dumps(value['name']),
                      hex(value['apply_key']), hex(value['flag']),
                      hex(value.get('mode_setting', 0)), hex(value.get('mode_key', 0))]
            code.append('    {%s},' % ', '.join(fields))
        code.append('};')
    return code


def _descriptor_entry(setting, count, values, current, apply, caption, children, records,
                      directional=0):
    child = f'(const struct x70_menu_child *){hex(children)}' if children else '0'
    record = f'(const struct x70_menu_record *){hex(records)}' if records else '0'
    action = f'{{&qfn_stock_action_ops, {directional}}}'
    return f'    {{{action}, {hex(caption)}, {hex(setting)}, {count}, {values}, {current}, {apply}, {child}, {record}}},'


def generate(out, firmware_id, selection=()):
    """Generate stock action descriptors without Q/Fn menu objects."""
    firmware, actions, popup_sources, _, names = _generation_inputs(firmware_id)
    code = ['/* Generated stock action descriptors; no Q/Fn menu objects. */',
            '#include "stock_actions.h"'] + _value_arrays(actions)
    code.append('const struct qfn_stock_action qfn_stock_actions[] = {')
    for action in actions:
        current, apply = _action_callbacks(action)
        values = f'values_{action["id"]}' if action['source'] != 'menu' or action.get('excluded_keys') else '0'
        tables = (_popup_tables_for_setting(firmware, action['setting'])
                  if action['source'] == 'menu' and not action.get('excluded_keys') else (0, 0, 0, 0, 0))
        _, children, records, _, _ = tables
        if tables[0] and len(action['values']) != len(firmware.graph.nodes[tables[0]]['rows']):
            raise stock_choices.StockInputError(
                f'Popup {tables[0]:#x} rows differ from action {action["id"]} values')
        code.append(_descriptor_entry(action['setting'], len(action['values']), values,
                                      current, apply, action['caption'], children, records,
                                      int(action['ordering'] == 'DIRECTIONAL')))
    code += ['};', f'const unsigned int qfn_stock_action_count = {len(actions)};',
             'const char *qfn_stock_action_name_for_setting(unsigned int setting)',
             '{', '    switch (setting) {']
    names_by_setting = {}
    for action in actions:
        names_by_setting.setdefault(action['setting'], action['id'])
    for setting, name in names_by_setting.items():
        code.append(f'    case {hex(setting)}: return {json.dumps(name)};')
    code += ['    default: return 0;', '    }', '}']
    curated_settings = {action['setting'] for action in actions}
    popup_actions = [source for source in popup_sources if source['setting'] not in curated_settings]
    # Q's brightness setting has its own choice table. The separate LCD and
    # EVF sliders in SCREEN SET-UP do not supply a popup for this setting.
    brightness = names.get('UI_SETP_BRIGHTNESS')
    if brightness is not None and brightness not in curated_settings and not any(
            source['setting'] == brightness for source in popup_actions):
        q_catalog = firmware.native_node(firmware.symbol('ui_qfn_catalog_node'))
        for row in stock_choices.rows(firmware, q_catalog):
            pointer = row['child']
            node = firmware.native_node(pointer)
            if node[2] != brightness:
                continue
            count = len(firmware.graph.nodes[pointer]['rows'])
            if count > 1 and node[6] and node[7]:
                popup_actions.append(dict(setting=brightness, count=count,
                                          tables=(pointer, node[6], node[7], 0, 0)))
            break
    code.append('const struct qfn_stock_action qfn_stock_popup_actions[] = {')
    for source in popup_actions:
        _, children, records, _, _ = source['tables']
        code.append(_descriptor_entry(source['setting'], source['count'], '0', 'qfn_stock_current',
                                      'qfn_stock_apply', 0, children, records))
    if not popup_actions:
        code.append('    {0},')
    code += ['};', f'const unsigned int qfn_stock_popup_action_count = {len(popup_actions)};']
    out.mkdir(parents=True, exist_ok=True)
    (out / 'stock_catalog.c').write_text('\n'.join(code) + '\n')
    (out / 'stock_catalog.h').write_text('\n'.join(_target_header(firmware, len(popup_sources)))+'\n')
    drive_action = int('lib-drive-action' in selection)
    teleconverter = next((action['setting'] for action in actions if action['id'] == 'teleconverter'), 0xffffffff)
    (out / 'qfn_stock_selection.generated.h').write_text(
        f'#define FM_QFN_STOCK_DRIVE_ACTION {drive_action}\n'
        f'#define FM_QFN_STOCK_TELECONVERTER {teleconverter:#x}u\n')
    artwork_header = 'qfn_stock_artwork_facts.generated.h'
    if firmware_id in ('x70-110', 'xe2-411', 'xe2s-111'):
        firmware.inputs.update(generate_target_facts(
            out, firmware_id, facts_dir=HERE / 'target-facts', facts=ARTWORK_FACTS,
            output=artwork_header, guard='QFN_STOCK_ARTWORK_FACTS_GENERATED_H', generator=__file__))
    else:
        # Bodies without a checked substitution keep their stock artwork.
        (out / artwork_header).write_text('#define FM_STOCK_ISO_AUTO_ARTWORK 0u\n')
    return firmware.inputs


def generate_menu(out, firmware_id, selection=()):
    """Generate native Q/Fn menu items, adapters, records and Q artwork refs."""
    firmware, actions, popup_sources, field_group_popups, names = _generation_inputs(firmware_id)
    from decomp.mods.lib.resources.stock_assignment_catalog import added_surfaces
    special_popup_actions = [action for action in actions
        if action['source'] == 'menu' and
        _action_callbacks(action) != ('qfn_stock_current', 'qfn_stock_apply')]
    code = ['/* Generated Q/Fn declarations for selected stock actions. */',
            '#include "stock_menu.h"',
            '#include "fm_event.h"',
            '#include "x70_bitmaps.h"',
            'const struct qfn_stock_menu_popup_source qfn_stock_menu_popup_sources[] = {']
    for source in popup_sources:
        code.append(f'    {{{hex(source["setting"])}, {_pointer_initializers(source["tables"])}, '
                    f'{source["count"]}, {source["q_count"]}}},')
    code += ['};', f'const unsigned int qfn_stock_menu_popup_source_count = {len(popup_sources)};']
    artwork_actions = [action for action in actions if action['source'] == 'menu']
    code.append('const struct qfn_stock_menu_action_artwork qfn_stock_menu_action_artwork[] = {')
    for action in artwork_actions:
        tables = _popup_tables_for_setting(firmware, action['setting'])
        code.append(f'    {{{hex(action["setting"])}, '
                     f'(const struct x70_menu_child *){hex(tables[3])}, '
                     f'(const struct x70_menu_record *){hex(tables[4])}}},')
    if not artwork_actions:
        code.append('    {0},')
    code += ['};', f'const unsigned int qfn_stock_menu_action_artwork_count = {len(artwork_actions)};']
    for ordinal, action in enumerate(actions):
        name, count = action['id'], len(action['values'])
        capacity = f'{count}+X70_STOCK_DRIVE_EXTRA_CHOICES' if action['identifier']=='DRIVE' and {'lib-drive-modes', 'lib-drive-action'} & set(selection) else str(count)
        icon_declarations, icon = _action_icon(firmware, action)
        code += [*icon_declarations, f'X70_MENU_ITEM(qfn_stock_{name}, VALUE) = {{',
                 f'    .label={json.dumps(action["label"])}, .label_text=qfn_stock_menu_label, .context={ordinal},',
                 *filter(None, [icon]),
                 f'    .dynamic_choices=&qfn_stock_menu_choices, .choice_capacity={capacity},',
                 '    .q_assignable=1, .qtile_value=qfn_stock_menu_tile, .fn_column_resource=qfn_stock_menu_column,',
                 '    .choice_resource_fn=qfn_stock_menu_resource',
                 '};', f'X70_SHARED static struct x70_qfn_menu_binding adapter_{name};',
                 f'X70_SHARED static struct x70_menu_record records_{name}[{capacity}+1];',
                 f'X70_TEXT_RESOURCE(label_{name}) = {{.magic=X70_TEXT_RESOURCE_MAGIC, .text={json.dumps(action["label"])}}};']
    # One const row per action and a loop: an unrolled registration per
    # action cost about 130 bytes of code each.
    rows = []
    for action in actions:
        name = action['id']
        surfaces = added_surfaces(firmware, action)
        mask = int('q' in surfaces) | (int('fn' in surfaces)<<1)
        code.append(f'X70_QFN_ACTION_METADATA({action["identifier"]}, qfn_stock_{name}, {mask})')
        rows.append(f'    {{&adapter_{name}, &qfn_stock_{name}, &label_{name}, records_{name}, '
                    f'X70_ACTION_{action["identifier"]}, {hex(action["caption"])}, '
                    f'sizeof(records_{name})/sizeof(records_{name}[0]), {mask}, '
                    f'{int(action["ordering"] == "DIRECTIONAL")}, {int(action["source"] == "menu" or action["identifier"] == "DRIVE")}}},')
    code += ['static const struct qfn_stock_enrollment {',
             '    struct x70_qfn_menu_binding *adapter;',
             '    const struct x70_menu_item *item;',
             '    const struct x70_text_resource *label;',
             '    struct x70_menu_record *records;',
             '    unsigned int action, caption;',
             '    unsigned short records_capacity;',
             '    unsigned char assignments, directional, stock_choice;',
             '} enrollments[] = {', *rows, *([] if rows else ['    {0},']), '};',
             'void qfn_stock_init(void)', '{', '    unsigned int i;',
             f'    for (i = 0; i < {len(rows)}u; ++i) {{',
             '        const struct qfn_stock_enrollment *e = &enrollments[i];',
             '        struct x70_qfn_binding *binding = &e->adapter->binding;',
             '        if (!qfn_stock_status)',
             '            qfn_stock_status = x70_qfn_menu_register(e->adapter, e->item, (x70_action_t)e->action,',
             '                X70_QFN_NO_TILE, X70_RESOURCE_ID(*e->label), (x70_qfn_record *)e->records,',
             '                e->records_capacity, e->assignments);',
             '        binding->directional = e->directional;',
             '        binding->action.directional = e->directional;',
             '        binding->value_name = qfn_stock_menu_value_name;',
             '        if (e->stock_choice) binding->stock_choice = qfn_stock_menu_choice;',
             '        if (e->caption)',
             '            binding->label = binding->assignment_label = binding->q_title_resource = e->caption;',
             '    }']
    code += ['    if (!qfn_stock_status) qfn_stock_status = x70_qfn_native_bind();', '}',
             'const struct x70_qfn_binding *qfn_stock_binding_for_setting(unsigned int setting)',
             '{', '    const struct x70_qfn_binding *popup;',
             '    if (qfn_stock_status) return 0;']
    for action in special_popup_actions:
        name = action['id']
        code += [f'    if (setting == {hex(action["setting"])})',
                 f'        return adapter_{name}.item ? &adapter_{name}.binding : 0;']
    code += ['    popup = qfn_stock_menu_popup_binding_for_setting(setting);',
             '    if (popup) return popup;']
    for action in actions:
        name = action['id']
        code += [f'    if (setting == {hex(action["setting"])})',
                 f'        return adapter_{name}.item ? &adapter_{name}.binding : 0;']
    code += ['    return 0;', '}', 'FM_ON(FM_BootBackground, qfn_stock_init);',
             'const struct qfn_stock_field_group qfn_stock_field_groups[] = {']
    for action, tables in field_group_popups:
        code.append(f'    {{{hex(action["setting"])}, {_pointer_initializers(tables)}}},')
    if not field_group_popups:
        code.append('    {0},')
    code += ['};', f'const unsigned int qfn_stock_field_group_count = {len(field_group_popups)};']
    out.mkdir(parents=True, exist_ok=True)
    (out / 'stock_menu_catalog.c').write_text('\n'.join(code)+'\n')
    (out / 'stock_catalog.h').write_text('\n'.join(_target_header(firmware, len(popup_sources)))+'\n')
    return firmware.inputs


if __name__ == '__main__':
    from decomp.mods.lib.resources.stock_choice_inputs import run_generator
    run_generator(generate, selection=True)
