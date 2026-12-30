#!/usr/bin/env python3
"""Generate C codecs for every OTA JSON document from its JSON Schema.

The release and system manifest schemas are published mechanism and live in
the FujiMod submodule. The boot-state and saved-network schemas are private to
this repository. Upstream json-schema-to-c generates the base parsers; this
script adapts the schemas, adds object-map support for the manifest fs tables,
and emits the bounded readers and writers used by the camera code.
"""
import argparse
import copy
import hashlib
import json
import re
from pathlib import Path
import subprocess
import sys
import tempfile


COMPONENT = Path(__file__).resolve().parent
REPOSITORY = COMPONENT.parents[3]
UPSTREAM = REPOSITORY / 'repos/json-schema-to-c'
SCHEMAS = COMPONENT / 'schemas'
COMMITTED = COMPONENT / 'generated'
GENERATOR_REVISION = '570075656a080a6756add4dc209d8f8d5ed4c0da'
JSMN_REVISION = '85695f3d5903b1cd5b4030efe50db3b4f5f3c928'

DOCUMENTS = (
    (REPOSITORY / 'fujimod/catalog/schemas/ota-release-manifest.schema.json',
     'ota-release-manifest'),
    (REPOSITORY / 'fujimod/catalog/schemas/ota-system-manifest.schema.json',
     'ota-system-manifest'),
    (SCHEMAS / 'boot-state.schema.json', 'ota-state'),
    (SCHEMAS / 'boot-health.schema.json', 'ota-health'),
    (SCHEMAS / 'networks.schema.json', 'ota-networks'),
)


class GenerationError(ValueError):
    pass


def checked_revision(directory, expected):
    try:
        actual = subprocess.check_output(
            ['git', '-C', str(directory), 'rev-parse', 'HEAD'], text=True).strip()
        dirty = subprocess.check_output(
            ['git', '-C', str(directory), 'status', '--porcelain',
             '--untracked-files=no'], text=True).strip()
    except (OSError, subprocess.CalledProcessError) as error:
        raise GenerationError(
            'Initialize the json-schema-to-c submodule recursively') from error
    if actual != expected or dirty:
        raise GenerationError(
            f'{directory.name}: expected clean revision {expected}; got {actual}')


def deep_get(node, path):
    current = node
    for part in path.split('.'):
        current = current[part]
    return current


def resolve_refs(node, root):
    """Resolve local $defs references so the writer and map code see fields."""
    if isinstance(node, dict):
        if '$ref' in node:
            reference = node['$ref']
            if not reference.startswith('#/$defs/'):
                raise GenerationError('Unsupported schema reference ' + reference)
            name = reference[len('#/$defs/'):]
            resolved = resolve_refs(copy.deepcopy(root['$defs'][name]), root)
            for key, value in node.items():
                if key != '$ref':
                    resolved[key] = resolve_refs(value, root)
            return resolved
        return {key: resolve_refs(value, root)
                for key, value in node.items() if key != '$defs'}
    if isinstance(node, list):
        return [resolve_refs(value, root) for value in node]
    return node


def c_identifier(output):
    return output.replace('-', '_')


def is_map(node):
    return (isinstance(node, dict) and node.get('type') == 'object'
            and isinstance(node.get('additionalProperties'), dict))


def map_metadata(doc_id, output, field, node):
    value = node['additionalProperties']
    map_type = f'{doc_id}_{field}_t'
    value_id = doc_id.removesuffix('_manifest') + '_file'
    value_output = output.replace('-manifest', '-file')
    metadata = {
        'field': field,
        'type': map_type,
        'max': int(node.get('maxProperties', 32)),
        'key': node.get('x-c-key', 'path'),
        'key_max': int(node.get('propertyNames', {}).get(
            'maxLength', 127)),
        'kind': value.get('type'),
        'value_id': value_id,
        'value_output': value_output,
        'value_header': value_output + '.generated.h',
    }
    if metadata['kind'] == 'string':
        metadata['value_max'] = int(value.get('maxLength', 64))
        metadata['value_min'] = int(value.get('minLength', 0))
    elif metadata['kind'] == 'object':
        metadata['value_schema'] = value
    else:
        raise GenerationError(
            f'{doc_id}.{field}: unsupported map value type '
            f'{metadata["kind"]}')
    return metadata


def annotate_maps(schema, doc_id, output):
    maps = {}

    def visit(node):
        if not isinstance(node, dict) or node.get('type') != 'object':
            return
        for field, child in node.get('properties', {}).items():
            if is_map(child):
                metadata = map_metadata(doc_id, output, field, child)
                child['x-map'] = metadata
                maps[field] = metadata
            else:
                visit(child)

    visit(schema)
    return maps


def clean_for_c(node, map_schemas):
    if isinstance(node, dict):
        if node.get('x-map'):
            metadata = node['x-map']
            raw = {'type': 'object', 'js2cType': 'raw'}
            if node.get('description'):
                raw['description'] = node['description']
            return raw
        result = {}
        for key, value in node.items():
            if key in ('$schema', '$id', '$defs', 'x-c-id', 'x-c-key',
                       'x-presence',
                       'propertyNames', 'maxProperties', 'pattern', 'x-map'):
                continue
            if key == 'additionalProperties' and isinstance(value, dict):
                continue
            result[key] = clean_for_c(value, map_schemas)
        if result.get('type') == 'integer' and 'js2cType' not in result:
            minimum = result.get('minimum')
            maximum = result.get('maximum')
            if minimum is not None and minimum >= 0 \
                    and maximum is not None and maximum <= 4294967295:
                result['js2cType'] = 'uint32_t'
            elif (minimum is None or minimum >= -2147483648) \
                    and (maximum is None or maximum <= 2147483647):
                result['js2cType'] = 'int32_t'
        return result
    if isinstance(node, list):
        return [clean_for_c(value, map_schemas) for value in node]
    return node


def upstream_schema(schema, identifier, map_schemas):
    result = clean_for_c(schema, map_schemas)
    # json-schema-to-c requires every field to be required or defaulted.
    # The custom parser below removes the synthetic requirement so older state
    # documents without last_boot continue to parse.
    if identifier == 'ota_state':
        result['required'] = list(result.get('required', [])) + ['last_boot']
    if identifier == 'ota_release_manifest':
        properties = result.get('properties', {})
        for key in ('date', 'commit'):
            if key in properties:
                properties[key]['default'] = ''
        if 'notes' in properties:
            properties['notes']['default'] = []

    def adapt_nullable(node):
        if isinstance(node, dict):
            if (len(node.get('anyOf', [])) == 2
                    and {option.get('type') for option in node['anyOf']}
                    == {'string', 'null'}):
                for option in node['anyOf']:
                    if option.get('type') == 'null':
                        option.clear()
                        option.update({'type': 'boolean', 'default': False})
            for value in node.values():
                adapt_nullable(value)
        elif isinstance(node, list):
            for value in node:
                adapt_nullable(value)

    adapt_nullable(result)
    result['$id'] = identifier
    result['js2cSettings'] = {
        'includeExternalBuiltinsFile': 'x70_json_builtins.h'
    }
    return result


def run_upstream(schema, output, directory):
    source = directory / ('schema-' + output + '.json')
    source.write_text(json.dumps(schema))
    c_path = directory / (output + '.generated.c')
    h_path = directory / (output + '.generated.h')
    subprocess.run(
        [sys.executable, str(UPSTREAM / 'json_schema_to_c.py'),
         str(source), str(c_path), str(h_path)],
        check=True)
    return c_path.read_text(), h_path.read_text()


def c_key(key):
    return 'slot_' + key if key.isdecimal() else key


def zero_default(node, maps):
    if node.get('x-map'):
        return True
    kind = node.get('type')
    if kind == 'object':
        return all(zero_default(value, maps)
                   for value in node.get('properties', {}).values())
    if kind == 'array':
        return True
    if not kind or 'enum' in node or node.get('x-action') or node.get('x-binding'):
        return False
    if 'default' not in node:
        return False
    value = node['default']
    if kind == 'string':
        return value == ''
    if kind == 'boolean':
        return value is False
    if kind == 'integer':
        return value == 0
    if kind == 'number':
        return value == 0 and not str(value).startswith('-')
    return False


def zero_literal(text):
    """True when a C initializer from literal() sets every member to zero."""
    values = re.sub(r'[{},]', ' ', re.sub(r'\.\w+=', '', text)).split()
    return all(value in ('0', '""', 'false') for value in values)


def writer_code(schema, maps):
    name = schema['$id']
    lines = []
    serial = [0]

    def line(text):
        lines.append('    ' + text)

    def literal(node):
        if 'anyOf' in node:
            return '{0}'
        if node.get('x-map'):
            return '{0}'
        if node['type'] == 'object':
            return ('{' + ','.join(
                '.' + c_key(key) + '=' + literal(value)
                for key, value in node.get('properties', {}).items()) + '}')
        if node['type'] == 'array':
            return '{0}'
        if node.get('x-action'):
            return 'X70_ACTION_' + node['default'].upper()
        if node.get('x-binding'):
            return 'FUJIMOD_BINDING_' + node['default'].upper()
        if 'enum' in node:
            if 'default' not in node:
                return '0'
            return str(node['enum'].index(node['default']) + 1)
        if 'default' not in node:
            if node['type'] == 'string':
                return '""'
            if node['type'] == 'boolean':
                return 'false'
            return '0'
        value = node['default']
        if isinstance(value, bool):
            return 'true' if value else 'false'
        return json.dumps(value, ensure_ascii=True)

    zero = zero_default(schema, maps)

    def differs(node, expr, base):
        if node.get('x-map'):
            metadata = node['x-map']
            count = f'(base ? {base}.n : 0)' if zero else f'{base}.n'
            compare = (f'memcmp({expr}.items,{base}.items,'
                       f'{expr}.n * sizeof {expr}.items[0])')
            if zero:
                compare = '(base && ' + compare + ')'
            return (f'({expr}.n > {metadata["max"]} || '
                    f'{expr}.n != {count} || {compare})')
        if 'anyOf' in node:
            return f'({expr}.type != {base}.type || ({expr}.type == OTA_STATE_LAST_BOOT_ERROR_OPTION_OTA_STATE_LAST_BOOT_ERROR_OPTION_0 && strncmp({expr}.option_ota_state_last_boot_error_option_0,{base}.option_ota_state_last_boot_error_option_0,256)))'
        kind = node['type']
        if node.get('x-presence'):
            field = expr.rsplit('.', 1)[1]
            value = expr.rsplit('.', 1)[0]
            base_value = base.rsplit('.', 1)[0]
            return (f'({value}.has_{field} != {base_value}.has_{field} || '
                    f'({value}.has_{field} && {expr} != {base}))')
        if kind == 'object':
            return '(' + ' || '.join(
                differs(value, expr + '.' + c_key(key),
                        base + '.' + c_key(key))
                for key, value in node.get('properties', {}).items()) + ')'
        if kind == 'array':
            count = f'(base ? {base}.n : 0)' if zero else f'{base}.n'
            compare = (f'memcmp({expr}.items,{base}.items,'
                       f'{expr}.n * sizeof {expr}.items[0])')
            if zero:
                compare = '(base && ' + compare + ')'
            return (f'({expr}.n > {node["maxItems"]} || '
                    f'{expr}.n != {count} || {compare})')
        if kind == 'string' and 'enum' not in node:
            inherited = f'(base ? {base} : "")' if zero else base
            return f'strncmp({expr},{inherited},{node["maxLength"] + 1})'
        return f'{expr} != ' + (f'(base ? {base} : 0)' if zero else base)

    def emit(node, expr, base):
        if 'anyOf' in node:
            line(f'switch ({expr}.type) {{')
            line('case OTA_STATE_LAST_BOOT_ERROR_OPTION_OTA_STATE_LAST_BOOT_ERROR_OPTION_0: x70_json_quote(w,' + expr + '.option_ota_state_last_boot_error_option_0,256); break;')
            line('case OTA_STATE_LAST_BOOT_ERROR_OPTION_BOOL: x70_json_text(w,"null"); break;')
            line('default: return -1; }')
            return
        if node.get('x-map'):
            metadata = node['x-map']
            serial[0] += 1
            index = 'i' + str(serial[0])
            line('{ unsigned int ' + index + ';')
            line(f'if ({expr}.n > {metadata["max"]}) return -1;')
            line('x70_json_text(w,"{");')
            line(f'for ({index}=0; {index}<{expr}.n; ++{index}) {{ '
                 f'if ({index}) x70_json_text(w,",");')
            line(f'x70_json_quote(w,{expr}.items[{index}].{metadata["key"]},'
                 f'{metadata["key_max"] + 1});')
            line('x70_json_text(w,":");')
            if metadata['kind'] == 'object':
                line(f'if (json_emit_{metadata["value_id"]}('
                     f'&{expr}.items[{index}].value,0,w)) return -1;')
            else:
                line(f'x70_json_quote(w,{expr}.items[{index}].value,'
                     f'{metadata["value_max"] + 1});')
            line('}')
            line('x70_json_text(w,"}"); }')
            return
        kind = node['type']
        if kind == 'object':
            serial[0] += 1
            first = 'first' + str(serial[0])
            line('{ int ' + first + '=1; x70_json_text(w,"{");')
            for key, value in node.get('properties', {}).items():
                field = expr + '.' + c_key(key)
                inherited = base + '.' + c_key(key)
                condition = (f'{expr}.has_{key}' if value.get('x-presence')
                             else '1' if key in node.get('required', [])
                             else differs(value, field, inherited))
                line('if (' + condition + ') {')
                line(f'if (!{first}) x70_json_text(w,","); {first}=0;')
                line('x70_json_text(w,' + json.dumps(json.dumps(key) + ':')
                     + ');')
                emit(value, field, inherited)
                line('}')
            line('x70_json_text(w,"}"); }')
        elif kind == 'array':
            serial[0] += 1
            index = 'i' + str(serial[0])
            line('{ unsigned int ' + index + ';')
            line(f'if ({expr}.n > {node["maxItems"]}) return -1;')
            line('x70_json_text(w,"[");')
            line(f'for ({index}=0; {index}<{expr}.n; ++{index}) {{ '
                 f'if ({index}) x70_json_text(w,",");')
            emit(node['items'], f'{expr}.items[{index}]',
                 f'{base}.items[{index}]')
            line('}')
            line('x70_json_text(w,"]"); }')
        elif kind == 'boolean':
            line(f'x70_json_text(w,{expr} ? "true" : "false");')
        elif kind == 'string':
            if node.get('x-action'):
                line(f'if (!x70_action_name({expr})) return -22;')
                line(f'x70_json_quote(w,x70_action_name({expr}),64);')
            elif node.get('x-binding'):
                line(f'if (!fujimod_binding_name({expr})) return -22;')
                line(f'x70_json_quote(w,fujimod_binding_name({expr}),64);')
            elif 'enum' in node:
                line(f'switch ({expr}) {{')
                for index, value in enumerate(node['enum']):
                    case = index if node.get('x-action') else index + 1
                    line(f'case {case}: x70_json_text(w,'
                         f'{json.dumps(json.dumps(value))}); break;')
                line('default: return -1; }')
            else:
                line(f'x70_json_quote(w,{expr},{node["maxLength"] + 1});')
        elif kind in ('integer', 'number'):
            line(f'x70_json_{"uint64" if node.get("js2cType") == "uint64_t" else "int" if kind == "integer" else "number"}'
                 f'(w,{expr});')
        else:
            raise GenerationError('Unsupported serialization type ' + kind)

    emit(schema, '(*value)', '(*base)')
    if zero:
        defaults = (f'void json_defaults_{name}({name}_t *value) '
                    '{ memset(value,0,sizeof *value); }')
    elif zero_literal(literal(schema)):
        # Zeroed storage the builder can move out of the mod region.
        defaults = (f'static {name}_t defaults;\n'
                    f'void json_defaults_{name}({name}_t *value) '
                    '{ *value=defaults; }')
    else:
        defaults = (f'static const {name}_t defaults = {literal(schema)};\n'
                    f'void json_defaults_{name}({name}_t *value) '
                    '{ *value=defaults; }')
    inherited = '' if zero else '    if (!base) base=&defaults;\n'
    return f"""
{defaults}
static int emit(const {name}_t *value,const {name}_t *base,
                struct x70_json_writer *w)
{{
{inherited}""" + '\n'.join(lines) + f"""
    return w->error ? -28 : 0;
}}
int json_emit_{name}(const {name}_t *value,const {name}_t *base,
                     struct x70_json_writer *w)
{{ return emit(value,base,w); }}
int json_write_{name}(const {name}_t *value,char *out,int capacity)
{{
    struct x70_json_writer w=X70_JSON_PRETTY_WRITER(out,capacity);
    if (emit(value,0,&w)<0) return -1;
    return x70_json_finish(&w);
}}
"""


def wrapper_code(schema):
    root = schema['$id']
    checks = []

    def constraints(node, expr):
        if node.get('x-map'):
            return
        if 'anyOf' in node:
            return
        if node['type'] == 'object':
            for key, value in node.get('properties', {}).items():
                constraints(value, expr + '.' + key)
        elif node.get('multipleOf'):
            step = node['multipleOf']
            checks.append(f'    if(!x70_json_integral({expr}/{step})) goto fail;')

    constraints(schema, 'candidate')
    return (f"\nbool json_parse_{root}_with_len(const char *text,size_t length,"
            f"{root}_t *out)\n{{\n"
            f"    static {root}_t candidate;\n"
            f"    static volatile int locked;\n"
            f"    if(!x70_json_lock(&locked))return true;\n"
            f"    memset(&candidate,0,sizeof candidate);\n"
            f"    if(json_decode_{root}_with_len(text,length,&candidate))goto fail;\n"
            + '\n'.join(checks) + "\n"
            f"    *out=candidate;x70_json_unlock(&locked);return false;\n"
            f"fail: x70_json_unlock(&locked);return true;\n}}\n"
            f"bool json_parse_{root}(const char *text,{root}_t *out)"
            f"{{return json_parse_{root}_with_len(text,strlen(text),out);}}\n")


def transform_base(c_text, h_text, schema):
    root = schema['$id']
    c_text = c_text.replace('    jsmntok_t token_buffer[',
                            '    static jsmntok_t token_buffer[')
    c_text = c_text.replace('json_parse_' + root, 'json_decode_' + root)
    c_text = c_text.replace('bool json_decode_' + root,
                            'static bool json_decode_' + root)
    if root == 'ota_state':
        pattern = (r'static bool parse_ota_state_last_boot_error_try_1\('
                   r'parse_state_t \*parse_state, bool \*out\) \{\n'
                   r'    if \(builtin_parse_bool\(parse_state, out\)\) \{\n'
                   r'        return true;\n    \}\n    return false;\n\}')
        replacement = '''static bool parse_ota_state_last_boot_error_try_1(parse_state_t *parse_state, bool *out) {
    const jsmntok_t *token = &parse_state->tokens[parse_state->current_token];
    if (token->type != JSMN_PRIMITIVE || CURRENT_STRING_LENGTH(parse_state) != 4 ||
        memcmp(CURRENT_STRING(parse_state), "null", 4)) return true;
    *out = false;
    parse_state->current_token += 1;
    return false;
}'''
        c_text, count = re.subn(pattern, replacement, c_text)
        if count != 1:
            raise GenerationError('Unable to adapt nullable OTA state error')
        c_text, count = re.subn(
            r'    if \(!seen_last_boot\) \{\n'
            r'        TRY_LOG_ERROR\([^\n]+\n        return true;\n    \}\n',
            '', c_text)
        if count != 1:
            raise GenerationError('Unable to keep last_boot optional')
        c_text, count = re.subn(
            r'(static bool parse_ota_state_last_boot_cycles_since_stage1\([^\n]+\) \{.*?'
            r'    const int saved_current_token = parse_state->current_token;)',
            lambda match: match.group(1).replace(
                '    const int saved_current_token',
                '    out->has_stage2 = seen_stage2;\n'
                '    out->has_stage3 = seen_stage3;\n'
                '    out->has_patch = seen_patch;\n'
                '    out->has_rec = seen_rec;\n'
                '    const int saved_current_token'), c_text, count=1,
            flags=re.S)
        if count != 1:
            raise GenerationError('Unable to preserve OTA timing presence')
        c_text, count = re.subn(
            r'(static bool parse_ota_state_last_boot\([^\n]+\) \{.*?'
            r'    const int saved_current_token = parse_state->current_token;)',
            lambda match: match.group(1).replace(
                '    const int saved_current_token',
                '    out->has_slot = seen_slot;\n'
                '    out->has_gen = seen_gen;\n'
                '    out->has_attempt = seen_attempt;\n'
                '    const int saved_current_token'), c_text, count=1,
            flags=re.S)
        if count != 1:
            raise GenerationError('Unable to preserve OTA release presence')
        h_text = h_text.replace(
            '    uint64_t rec;\n} ota_state_last_boot_cycles_since_stage1_t;',
            '    uint64_t rec;\n'
            '    bool has_stage2;\n'
            '    bool has_stage3;\n'
            '    bool has_patch;\n'
            '    bool has_rec;\n'
            '} ota_state_last_boot_cycles_since_stage1_t;')
        h_text = h_text.replace(
            '    ota_state_last_boot_result_t result;\n'
            '    ota_state_last_boot_error_t error;',
            '    ota_state_last_boot_result_t result;\n'
            '    bool has_slot;\n'
            '    bool has_gen;\n'
            '    bool has_attempt;\n'
            '    ota_state_last_boot_error_t error;')
    c_text, count = re.subn(
        r'static bool json_decode_' + root + r'\([^\n]+\) \{\n[^\n]+\n\}\n',
        '', c_text)
    if count != 1:
        raise GenerationError('Upstream parser entry shape changed for ' + root)
    h_text = re.sub(
        r'(typedef enum (\w+)_e\{\n)',
        lambda match: match.group(1) + '    ' +
        match.group(2).removesuffix('_t').upper() + '_UNSET,\n',
        h_text)
    return c_text, h_text


def finish_codec(c_text, h_text, schema, maps, writer_schema=None):
    writer_schema = writer_schema or schema
    root = schema['$id']
    c_text = c_text.replace('#include "' + root + '.generated.h"',
                            '#include "' + root + '.generated.h"')
    c_text += '\n#include "x70_json.h"\n'
    c_text += wrapper_code(schema)
    c_text += writer_code(writer_schema, maps)
    h_text += (f'\nstruct x70_json_writer;\n'
               f'void json_defaults_{root}({root}_t *);\n'
               f'int json_emit_{root}(const {root}_t *, const {root}_t *,'
               f' struct x70_json_writer *);\n'
               f'int json_write_{root}(const {root}_t *, char *, int);\n')
    return c_text, h_text


def expose_value_parser(c_text, h_text, value_id):
    name = value_id + '_parse_value'
    c_text = re.sub(r'\bparse_' + value_id + r'\(', name + '(', c_text)
    c_text = c_text.replace('static bool ' + name + '(', 'bool ' + name + '(')
    h_text = h_text.replace(
        '#include <stdint.h>',
        '#include <stdint.h>\n#include "x70_json_builtins.h"', 1)
    h_text = h_text.replace(
        f'bool json_parse_{value_id}(',
        f'bool {name}(parse_state_t *, {value_id}_t *);\n'
        f'bool json_parse_{value_id}(', 1)
    return c_text, h_text


def map_declaration(metadata):
    base = metadata['type'].removesuffix('_t')
    if metadata['kind'] == 'object':
        value = f'    {metadata["value_id"]}_t value;'
    else:
        value = f'    char value[{metadata["value_max"] + 1}];'
    return (f'typedef struct {base}_item_t_s {{\n'
            f'    char {metadata["key"]}[{metadata["key_max"] + 1}];\n'
            f'{value}\n'
            f'}} {base}_item_t;\n\n'
            f'typedef struct {base}_t_s {{\n'
            f'    unsigned int n;\n'
            f'    {base}_item_t items[{metadata["max"]}];\n'
            f'}} {metadata["type"]};\n\n')


def patch_map_header(h_text, schema, maps):
    identifier = schema['$id']
    includes = sorted({metadata['value_header'] for metadata in maps.values()
                       if metadata['kind'] == 'object'})
    if includes:
        h_text = h_text.replace(
            '#include <stdint.h>',
            '#include <stdint.h>\n' + '\n'.join(
                '#include "' + name + '"' for name in includes), 1)
    h_text = re.sub(
        r'typedef struct \w+_json_ref_t_s \{.*?\} \w+_json_ref_t;\n\n',
        '', h_text, flags=re.S)
    declarations = ''.join(map_declaration(metadata)
                           for metadata in maps.values())
    h_text = h_text.replace(
        f'typedef struct {identifier}_t_s {{',
        declarations + f'typedef struct {identifier}_t_s {{', 1)
    for metadata in maps.values():
        h_text, count = re.subn(
            rf'^([ \t]+)\w+_json_ref_t ({metadata["field"]};.*)$',
            rf'\g<1>{metadata["type"]} \g<2>',
            h_text, flags=re.M)
        if count != 1:
            raise GenerationError('Missing raw map field ' + metadata['field'])
    return h_text


def map_parser(identifier, metadata):
    base = metadata['type'].removesuffix('_t')
    lines = [
        f'static bool parse_{identifier}_{metadata["field"]}(',
        f'    parse_state_t *parse_state, {metadata["type"]} *out)',
        '{',
        '    if (check_type(parse_state, JSMN_OBJECT)) return true;',
        '    const uint64_t n = parse_state->tokens[parse_state->current_token].size;',
        f'    if (n > {metadata["max"]}) {{',
        '        TRY_LOG_ERROR(CURRENT_TOKEN(parse_state).start,',
        "                     \"Too many properties in '%s'\",",
        '                     parse_state->current_key)',
        '        return true;',
        '    }',
        '    parse_state->current_token += 1;',
        '    for (uint64_t i = 0; i < n; ++i) {',
        '        if (CURRENT_TOKEN(parse_state).size > 1) {',
        '            TRY_LOG_ERROR(CURRENT_TOKEN(parse_state).start,',
        "                         \"Missing separator between values in '%s'\",",
        '                         parse_state->current_key)',
        '            return true;',
        '        }',
        '        if (CURRENT_TOKEN(parse_state).size < 1) {',
        '            TRY_LOG_ERROR(CURRENT_TOKEN(parse_state).start,',
        "                         \"Missing value in '%s'\",",
        '                         parse_state->current_key)',
        '            return true;',
        '        }',
        '        if (builtin_parse_string(parse_state, out->items[i].' +
        metadata['key'] + f', 1, {metadata["key_max"]})) {{',
        '            return true;',
        '        }',
    ]
    if metadata['kind'] == 'object':
        lines.extend([
            f'        if ({metadata["value_id"]}_parse_value('
            f'parse_state, &out->items[i].value)) return true;',
        ])
    else:
        lines.extend([
            '        if (builtin_parse_string(parse_state, '
            f'out->items[i].value, {metadata["value_min"]}, '
            f'{metadata["value_max"]})) return true;',
        ])
    lines.extend([
        '    }',
        '    out->n = (unsigned int)n;',
        '    return false;',
        '}',
        '',
    ])
    return '\n'.join(lines)


def token_count(node):
    if node.get('x-map'):
        metadata = node['x-map']
        if metadata['kind'] == 'object':
            value = token_count(metadata['value_schema'])
        else:
            value = 1
        return 1 + metadata['max'] * (1 + value)
    kind = node.get('type')
    if kind == 'object':
        return 1 + sum(1 + token_count(value)
                       for value in node.get('properties', {}).values())
    if kind == 'array':
        return 1 + int(node.get('maxItems', 0)) * token_count(node['items'])
    return 1


def patch_token_buffer(c_text, schema):
    wanted_value = token_count(schema)

    def replace(match):
        current = int(match.group(1))
        wanted = max(current, wanted_value)
        return f'static jsmntok_t token_buffer[{wanted}];'

    c_text, count = re.subn(
        r'static jsmntok_t token_buffer\[(\d+)\];', replace, c_text)
    if count != 1:
        raise GenerationError('Missing token buffer for ' + schema['$id'])
    current = int(re.search(
        r'builtin_parse_json_string\(parse_state, token_buffer, (\d+),',
        c_text).group(1))
    wanted = max(current, wanted_value)
    c_text = re.sub(
        r'builtin_parse_json_string\(parse_state, token_buffer, \d+,',
        f'builtin_parse_json_string(parse_state, token_buffer, {wanted},',
        c_text)
    return c_text


def replace_raw_field(c_text, identifier, metadata):
    field = re.escape(metadata['field'])
    pattern = re.compile(
        rf'(?P<indent>[ \t]*)out->{field}\.index = \(size_t\) '
        rf'CURRENT_TOKEN\(parse_state\)\.start;\n'
        rf'[ \t]*out->{field}\.length = \(size_t\) '
        rf'\(CURRENT_TOKEN\(parse_state\)\.end - '
        rf'CURRENT_TOKEN\(parse_state\)\.start\);\n'
        rf'[ \t]*if \(builtin_skip\(parse_state\)\) \{{\n'
        rf'[ \t]*return true;\n'
        rf'[ \t]*\}}\n')
    replacement = (rf'\g<indent>if (parse_{identifier}_{metadata["field"]}('
                   rf'parse_state, &out->{metadata["field"]})) {{\n'
                   rf'\g<indent>    return true;\n'
                   rf'\g<indent>}}\n')
    c_text, count = pattern.subn(replacement, c_text)
    if count != 1:
        raise GenerationError('Missing raw parser block ' + metadata['field'])
    return c_text


def patch_map_parser(c_text, identifier, maps):
    parsers = ''.join(map_parser(identifier, metadata)
                      for metadata in maps.values())
    marker = f'static bool parse_{identifier}(parse_state_t *parse_state'
    index = c_text.find(marker)
    if index < 0:
        raise GenerationError('Missing root parser ' + identifier)
    c_text = c_text[:index] + parsers + c_text[index:]
    for metadata in maps.values():
        c_text = replace_raw_field(c_text, identifier, metadata)
    return c_text


def generate(directory):
    if sys.version_info < (3, 10):
        raise GenerationError('Generation requires Python 3.10+')
    checked_revision(UPSTREAM, GENERATOR_REVISION)
    checked_revision(UPSTREAM / 'jsmn', JSMN_REVISION)
    directory = Path(directory)
    directory.mkdir(parents=True, exist_ok=True)
    manifest = {
        'generator_revision': GENERATOR_REVISION,
        'jsmn_revision': JSMN_REVISION,
        'schemas': {},
        'outputs': {},
    }
    headers = []
    with tempfile.TemporaryDirectory(prefix='ota-documents-generation-') as tmp:
        temporary = Path(tmp)
        for schema_path, output in DOCUMENTS:
            raw_schema = json.loads(schema_path.read_text())
            schema = resolve_refs(raw_schema, raw_schema)
            identifier = schema.get('x-c-id', c_identifier(output))
            maps = annotate_maps(schema, identifier, output)
            manifest['schemas'][str(schema_path.relative_to(REPOSITORY))] = \
                hashlib.sha256(schema_path.read_bytes()).hexdigest()

            if maps:
                for metadata in maps.values():
                    if metadata['kind'] != 'object':
                        continue
                    value_schema = copy.deepcopy(metadata['value_schema'])
                    value_schema = clean_for_c(value_schema, {})
                    value_schema['$id'] = metadata['value_id']
                    value_schema['js2cSettings'] = {
                        'includeExternalBuiltinsFile': 'x70_json_builtins.h'
                    }
                    value_c, value_h = run_upstream(
                        value_schema, metadata['value_output'], temporary)
                    value_c, value_h = transform_base(
                        value_c, value_h, value_schema)
                    value_c = patch_token_buffer(value_c, value_schema)
                    value_c, value_h = expose_value_parser(
                        value_c, value_h, metadata['value_id'])
                    value_c, value_h = finish_codec(
                        value_c, value_h, value_schema, {})
                    (directory / (metadata['value_output'] +
                                  '.generated.c')).write_text(value_c)
                    (directory / (metadata['value_output'] +
                                  '.generated.h')).write_text(value_h)
                    headers.append(metadata['value_output'])

            adapted = upstream_schema(schema, identifier, maps)
            c_text, h_text = run_upstream(adapted, output, temporary)
            c_text, h_text = transform_base(c_text, h_text, adapted)
            c_text = patch_token_buffer(c_text, schema)
            if maps:
                h_text = patch_map_header(h_text, adapted, maps)
                c_text = patch_map_parser(c_text, identifier, maps)
            writer_schema = copy.deepcopy(schema)
            writer_schema['$id'] = identifier
            c_text, h_text = finish_codec(
                c_text, h_text, adapted, maps, writer_schema)
            (directory / (output + '.generated.c')).write_text(c_text)
            (directory / (output + '.generated.h')).write_text(h_text)
            headers.append(output)

    headers = sorted(set(headers))
    (directory / 'codecs.generated.h').write_text(
        '/* Generated: do not edit. */\n' + '\n'.join(
            '#include "' + name + '.generated.h"' for name in headers) + '\n')
    for path in sorted(directory.iterdir()):
        if path.is_file() and (path.suffix in ('.c', '.h')
                               or path.name.endswith('.json')):
            if path.name == 'generation.generated.json':
                continue
            manifest['outputs'][path.name] = hashlib.sha256(
                path.read_bytes()).hexdigest()
    (directory / 'generation.generated.json').write_text(
        json.dumps(manifest, indent=2) + '\n')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--check', action='store_true')
    parser.add_argument('--out', type=Path, default=COMMITTED)
    arguments = parser.parse_args()
    try:
        if arguments.check:
            with tempfile.TemporaryDirectory(
                    prefix='ota-documents-check-') as temporary:
                generate(Path(temporary))
                wanted = {path.name: path.read_bytes()
                          for path in Path(temporary).iterdir()
                          if path.is_file()}
                actual = {path.name: path.read_bytes()
                          for path in arguments.out.iterdir()
                          if path.is_file()}
                if wanted != actual:
                    raise GenerationError(
                        'Generated files differ; run '
                        'decomp/mods/lib/sd-boot-v2-documents/generate.py')
        else:
            generate(arguments.out)
    except (GenerationError, OSError, subprocess.CalledProcessError) as error:
        parser.exit(1, str(error) + '\n')


if __name__ == '__main__':
    main()
