#!/usr/bin/env python3
"""Generate each processor's CUSTOM SETTINGS registry from recipe.schema.json.

Generate only the processor libraries selected by lib.json's soc_libs.
A catalog body can exist before its processor has a settings library.

    generate.py [--check]
"""
import argparse
import json
from pathlib import Path
import re

COMPONENT = Path(__file__).resolve().parent
REPOSITORY = COMPONENT.parents[3]
SCHEMA = COMPONENT.parent / 'settings/schemas/recipe.schema.json'
BODIES = REPOSITORY / 'fujimod/catalog/bodies'


class GenerationError(ValueError):
    pass


def processors():
    catalog = {json.loads(path.read_text())['soc_id'] for path in BODIES.glob('*/body.json')}
    libraries = json.loads((COMPONENT / 'lib.json').read_text())['soc_libs']
    return sorted(catalog.intersection(libraries))


def custom_setting_properties(properties, parent=''):
    for key,node in properties.items():
        path=f'{parent}.{key}' if parent else key
        if 'x-custom-setting' in node:
            yield path,node
        yield from custom_setting_properties(node.get('properties',{}),path)


def custom_settings(schema, processor):
    """Settings mods own that CUSTOM SETTINGS carries on one processor (DESIGN.md).

    recipe.schema.json lists them in x-custom-settings, in SETTING CONTROL
    order, each with the processors it exists on, and marks each value's
    property with x-custom-setting. Returns the C header for mods, the header
    with the typed recipe accessors and the source."""
    every=schema.get('x-custom-settings',[])
    if len({entry['id'] for entry in every})!=len(every):raise GenerationError('Duplicate custom setting id')
    settings=[entry for entry in every if processor in entry['processors']]
    ids=[entry['id'] for entry in settings]
    if len(ids)>12:raise GenerationError(f'CUSTOM SETTINGS tracks at most twelve enrolled settings on {processor}')
    values={name:[] for name in ids}
    optional_enums=set()
    for key,node in custom_setting_properties(schema['properties']):
        owner=node['x-custom-setting']
        if owner not in values:
            if any(entry['id']==owner for entry in every):continue
            raise GenerationError(f'{key}: unknown custom setting {owner}')
        if node.get('x-custom-ratio'):
            low=high=initial=0
            kind='ratio'
        elif 'enum' in node:
            choices=node['enum']
            if 'x-custom-missing' in node:
                if len(choices)<2 or not choices[0]==node['default']==node['x-custom-missing']:
                    raise GenerationError(f'{key}: the first choice must be the missing-value default')
                low,high,initial=0,len(choices)-2,0
                kind='optional-enum'
                optional_enums.add(key)
            else:
                low,high,initial=0,len(choices)-1,choices.index(node['default'])
                kind='enum'
        elif node.get('type')=='integer':
            low,high,initial=node['minimum'],node['maximum'],node['default']
            kind='integer'
        elif node.get('type')=='boolean':
            low,high,initial=0,1,int(node['default'])
            kind='boolean'
        else:raise GenerationError(f'{key}: a custom setting value is an enum, boolean, integer or ratio')
        if kind!='ratio' and not -127<=low<=initial<=high<=127:
            raise GenerationError(f'{key}: a custom setting value must fit a signed byte')
        values[owner].append((key,low,high,initial,kind))
    for entry in settings:
        if not re.fullmatch(r'[a-z][a-z0-9_]*',entry['id']):raise GenerationError('Invalid custom setting id '+entry['id'])
        if entry['control'] not in ('global','from_custom_setting'):raise GenerationError(entry['id']+': control is global or from_custom_setting')
        if not values[entry['id']]:raise GenerationError(entry['id']+': no property is marked x-custom-setting')
        if sum(kind!='ratio' for *_,kind in values[entry['id']])>4:
            raise GenerationError(entry['id']+': at most four byte-sized values fit a snapshot word')
        if sum(kind=='ratio' for *_,kind in values[entry['id']])>1:
            raise GenerationError(entry['id']+': only one ratio picker can be declared per setting')
        if entry.get('preserve_if_missing') and values[entry['id']][0][0] not in optional_enums:
            raise GenerationError(entry['id']+': the first value must be an optional enum')
    flat=[(owner,)+value for owner in ids for value in values[owner]]
    narrow=wide=0
    offsets=[]
    for *_,kind in flat:
        if kind=='ratio':
            offsets.append(128+wide)
            wide+=1
        else:
            offsets.append(narrow)
            narrow+=1
    if max(narrow,wide)>128:
        raise GenerationError('Too many custom setting values for the packed storage index')
    value_ids={key:'FM_CUSTOM_VALUE_'+key.replace('.','_').upper() for _,key,*_ in flat}
    if len(set(value_ids.values()))!=len(value_ids):
        raise GenerationError('Duplicate custom setting value identifier')
    guard='/* Generated by lib/custom-settings/generate.py from recipe.schema.json; do not edit. */\n'
    header=guard+'#ifndef FM_CUSTOM_SETTINGS_GENERATED_H\n#define FM_CUSTOM_SETTINGS_GENERATED_H\n'
    header+='enum fm_custom_setting_id {\n'+''.join(f'    FM_CUSTOM_{name.upper()},\n' for name in ids)+'    FM_CUSTOM_SETTINGS\n};\n'
    header+=('/* X(id, title) for every setting, in SETTING CONTROL order. */\n'
             '#define FM_CUSTOM_SETTING_IDS(X) '+' '.join(f'X({entry["id"]}, {json.dumps(entry["title"])})' for entry in settings)+'\n')
    header+=''.join(f'#define FM_CUSTOM_SETTING_ID_{name} FM_CUSTOM_{name.upper()}\n' for name in ids)
    header+='enum fm_custom_value_id {\n'+''.join(f'    {value_ids[key]},\n' for _,key,*_ in flat)+'    FM_CUSTOM_VALUES\n};\n'
    header+=f'#define FM_CUSTOM_SETTING_VALUES_MAX {max(map(len,values.values()),default=1)}\n'
    header+=f'#define FM_CUSTOM_NARROW_VALUES {narrow}\n#define FM_CUSTOM_WIDE_VALUES {wide}\n'
    header+=f'#define FM_CUSTOM_INTEGER_VALUES {sum(kind=="integer" for *_,kind in flat)}\n'
    header+=('/* A value as CUSTOM SETTINGS holds it: an enum as its zero-based index in\n'
             ' * schema order, an integer as itself. initial is what a file without the\n'
             ' * key holds. */\n'
             'struct fm_custom_value_format { const char *key; short minimum, maximum, initial; unsigned char setting, storage; };\n'
             '/* One SETTING CONTROL row: its values are first..first+count-1. global is\n'
             ' * the row\'s default. */\n'
             'struct fm_custom_setting_format { const char *id, *title; unsigned char first, count, global, preserve_if_missing; };\n'
             'extern const struct fm_custom_value_format fm_custom_value_formats[FM_CUSTOM_VALUES];\n'
             'extern const struct fm_custom_setting_format fm_custom_setting_formats[FM_CUSTOM_SETTINGS];\n'
             '#endif\n')
    fields=guard+('#ifndef FM_CUSTOM_SETTING_FIELDS_GENERATED_H\n#define FM_CUSTOM_SETTING_FIELDS_GENERATED_H\n'
                  '#include <target/fm_custom_setting_ids.h>\n#include "recipe.h"\n'
                  '/* A parsed recipe file\'s field for a value, in the form above. */\n'
                  'int fm_custom_value_read(const settings_recipe_t *recipe, unsigned int value);\n'
                  'void fm_custom_value_write(settings_recipe_t *recipe, unsigned int value, int stored);\n'
                  '#endif\n')
    source=guard+(f'#include "custom_settings_{processor}.generated.h"\n'
                  '#include "recipe.h"\n')
    source+='const struct fm_custom_value_format fm_custom_value_formats[FM_CUSTOM_VALUES] = {\n'
    for (owner,key,low,high,initial,_),offset in zip(flat,offsets):
        source+=f'    {{{json.dumps(key)}, {low}, {high}, {initial}, FM_CUSTOM_{owner.upper()}, {offset}}},\n'
    source+='};\nconst struct fm_custom_setting_format fm_custom_setting_formats[FM_CUSTOM_SETTINGS] = {\n'
    first=0
    for entry in settings:
        count=len(values[entry['id']])
        source+=f'    {{{json.dumps(entry["id"])}, {json.dumps(entry["title"])}, {first}, {count}, {int(entry["control"]=="global")}, {int(entry.get("preserve_if_missing",False))}}},\n'
        first+=count
    enum_bias={'enum':1,'optional-enum':2}
    source+='};\nint fm_custom_value_read(const settings_recipe_t *recipe, unsigned int value)\n{\n    switch (value) {\n'
    for _,key,_,_,_,kind in flat:
        if kind=='ratio':
            source+=f'    case {value_ids[key]}: return (int)((uint32_t)recipe->{key}.width << 16 | (uint32_t)recipe->{key}.height);\n'
        else:
            bias=f' - {enum_bias[kind]}' if kind in enum_bias else ''
            source+=f'    case {value_ids[key]}: return (int)recipe->{key}{bias};\n'
    source+='    default: return 0;\n    }\n}\nvoid fm_custom_value_write(settings_recipe_t *recipe, unsigned int value, int stored)\n{\n    switch (value) {\n'
    for _,key,_,_,_,kind in flat:
        if kind=='ratio':
            source+=f'    case {value_ids[key]}:\n        recipe->{key}.width = (uint32_t)stored >> 16;\n        recipe->{key}.height = (uint16_t)stored;\n        break;\n'
        else:
            bias=f' + {enum_bias[kind]}' if kind in enum_bias else ''
            source+=f'    case {value_ids[key]}: recipe->{key} = stored{bias}; break;\n'
    source+='    default: break;\n    }\n}\n'
    return header,fields,source


def outputs(schema=None):
    """Repository-relative path -> text of every generated file."""
    schema=json.loads(SCHEMA.read_text()) if schema is None else schema
    known=processors()
    for entry in schema.get('x-custom-settings',[]):
        names=entry.get('processors')
        if (not isinstance(names,list) or not names or len(set(names))!=len(names)
                or any(name not in known for name in names)):
            raise GenerationError(f"{entry.get('id')}: processors is a nonempty list of catalog SoC IDs ({', '.join(known)})")
    files={}
    for processor in known:
        header,fields,source=custom_settings(schema,processor)
        files[f'{processor}/include/custom_settings_{processor}.generated.h']=header
        files['include/fm_custom_setting_fields.generated.h']=fields
        files[f'{processor}/custom_settings.generated.c']=source
    return files


def main():
    parser=argparse.ArgumentParser(description=__doc__,formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--check',action='store_true')
    args=parser.parse_args()
    try:
        files=outputs()
    except GenerationError as error:
        parser.exit(1,str(error)+'\n')
    stale=[name for name,text in files.items()
           if not (COMPONENT/name).is_file() or (COMPONENT/name).read_text()!=text]
    if args.check:
        if stale:parser.exit(1,'Generated files differ; run decomp/mods/lib/custom-settings/generate.py: '+', '.join(stale)+'\n')
        return
    for name in stale:
        path=COMPONENT/name
        path.parent.mkdir(parents=True,exist_ok=True)
        path.write_text(files[name])


if __name__=='__main__':main()
