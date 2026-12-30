"""Compile field offsets from the captured headers; no target code is run."""
from hashlib import sha256
import json
import os
from pathlib import Path
import shlex
import struct
import sys

ROOT=Path(__file__).resolve().parents[6]
from decomp.tools.ninja_graph import Graph, NinjaWorkspace, write_if_changed

ARM_FLAGS = ('-marm', '-march=armv7-a', '-mfloat-abi=soft', '-O0')
SPECS={
 'key_record':('key_record',('key','stable')),
 'item':('x70_menu_item',('page','parent_item','open_page','event')),
 'node':('x70_menu_node',('index_0','value_4','id_8','value_c','value_10','parent_14','children_18','records_1c','value_20')),
 'child':('x70_menu_child',('key','node')),
 'record':('x70_menu_record',('word','word[0]')),
 'cursor':('x70_menu_cursor',('node_0','start_8','filtered_c','value_14','visible_1c','status_20[0]','history_12c0','depth_1360','active_1368')),
 'request':('device_short_request',('value','first','second')),
 'backup':('backup_image',('body','blocks','blocks[0]')),
 'recipe':('recipe',('present','values','values[0]','name','film')),
 'slots':('recipes_slots',('file','file[0]','active')),
 'file':('recipes_file',('file','name','film','folder','protected')),
 'status':('recipes_status',('busy','ready','result','generation','active','count','seen','ev_present','ev_thirds')),
 'document':('recipes_document',('recipe','valid')),
 'animation':('ov48b_callback_state',('enabled','flags','duration','mode','repeat','frame','animation_complete','callback','position_x.current','position_y.current')),
}
ENUMS=('RECIPE_FILM','RECIPE_DR','RECIPE_WB','RECIPE_ISO')


def source():
    values=['0x58474c59','1','sizeof(void *)','sizeof(unsigned int)','sizeof(g_00cc8840)',*ENUMS]
    for typename,fields in SPECS.values():
        values.append('sizeof(struct '+typename+')')
        for field in fields:
            values.extend(('__builtin_offsetof(struct '+typename+','+field+')',
                           'sizeof(((struct '+typename+' *)0)->'+field+')'))
    return ('#include "x70_menu.h"\n#include "settings/backup.h"\n#include "recipes.h"\n#include "ui/render/ov48b_state.h"\n#include "drivers/input/key_event_state.h"\n'
            'const unsigned int gate_layout[] __attribute__((used,section(".x70mod.conformance_layout"))) = {\n'+
            ',\n'.join(values)+'\n};\n')


def decode(data):
    if len(data)%4:raise ValueError('Truncated compiler layout')
    words=iter(struct.unpack('<'+'I'*(len(data)//4),data))
    try:
        if [next(words) for _ in range(4)]!=[0x58474c59,1,4,4]:
            raise ValueError('Gate requires the ARM32 compiler layout')
        result={'word_bytes':4,'saved_settings_bytes':next(words),
                'enums':{name:next(words) for name in ENUMS},'structs':{}}
        for name,(_,fields) in SPECS.items():
            size=next(words);table={}
            for field in fields:
                offset,width=next(words),next(words)
                if not width or offset+width>size:raise ValueError('Invalid compiler field '+name+'.'+field)
                table[field]={'offset':offset,'bytes':width}
            result['structs'][name]={'bytes':size,'fields':table}
        if list(words):raise ValueError('Unexpected compiler layout words')
        return result
    except StopIteration as error:raise ValueError('Incomplete compiler layout') from error


def _include_paths(root, generated, settings_generated, override):
    libs = root / 'decomp/mods/lib'
    includes = [
        root / 'decomp/mods/include', root / 'decomp/app', root / 'decomp/include',
        root / 'decomp/mods/recipes', generated, settings_generated,
        *sorted(libs.glob('*/include')),
    ]
    from decomp.mods.lib.resources import menu_abi_inputs
    position = includes.index(libs / 'menu/include') + 1
    includes[position:position] = menu_abi_inputs.includes('x70-110')
    return ((override,) if override is not None else ()) + tuple(includes)


def _toolchain_paths(build):
    paths = {name: Path(value) for name, value in
             (('cc', build.CC), ('ld', build.LD), ('objcopy', build.OBJCOPY))}
    gcc = paths['cc'].parents[1]
    paths.update({str(path.relative_to(gcc)): path for path in sorted(gcc.rglob('cc1'))})
    return paths


def _write_receipt(recipe, receipt):
    from elftools.elf.elffile import ELFFile
    from tools.ctest.ninja_actions import _compiler_dependencies

    config = json.loads(recipe.read_text())
    root, generated, code, obj, depfile = (Path(config[name]) for name in
                                            ('root', 'generated', 'source', 'object', 'depfile'))
    settings_generated = Path(config['settings_generated'])
    toolchain = {name: sha256(Path(path).read_bytes()).hexdigest()
                 for name, path in config['toolchain'].items()}
    inputs = dict(source=code.read_text(), compiler_sha256=toolchain['cc'],
                  toolchain=toolchain, header_override=config['header_override'])

    def name_for(path):
        if path.is_relative_to(settings_generated):
            return 'generated:settings/' + str(path.relative_to(settings_generated))
        if path.is_relative_to(generated):
            return 'generated:' + str(path.relative_to(generated))
        if path.is_relative_to(root):
            return 'repo:' + str(path.relative_to(root))
        return 'absolute:' + str(path)

    with obj.open('rb') as stream:
        data = ELFFile(stream).get_section_by_name('.x70mod.conformance_layout').data()
    headers = {}
    for path in map(Path.resolve, _compiler_dependencies(depfile)):
        if path != code:
            headers[name_for(path)] = sha256(path.read_bytes()).hexdigest()
    result = dict(schema=3, raw=data.hex(), layout=decode(data), sha256=sha256(data).hexdigest(),
                  inputs=inputs, headers=headers)
    write_if_changed(receipt, json.dumps(result, indent=2, sort_keys=True) + '\n')


def compile_layout(root, out, *, header_directory=None):
    """Request the ARM layout receipt and copy it to the caller's report directory."""
    root, out = Path(root).resolve(), Path(out).resolve()
    override = Path(header_directory).resolve() if header_directory is not None else None
    from decomp.tools import build
    from decomp.tools.build_graph import global_api
    from tools.ctest.ninja import HostTool, register_tool
    from tools.sd_v2_build import settings_codecs

    source_key = sha256(str(root).encode()).hexdigest()[:20]
    workspace = NinjaWorkspace(build.build_root() / 'compiler-layout' / source_key)
    generated = global_api('app', ninja=workspace.ninja).resolve()
    settings_generated = settings_codecs().resolve()
    settings_headers = tuple(settings_generated / name for name in
                             ('actions.generated.h', 'bindings.generated.h'))
    variant = sha256(str(override).encode()).hexdigest()[:20] if override is not None else 'stock'
    with workspace.locked() as run:
        directory = run.directory / variant
        code, obj, depfile, recipe, receipt = (directory / name for name in
            ('contract.c', 'contract.o', 'headers.d', 'receipt-inputs.json', 'contract.json'))
        write_if_changed(code, source())
        paths = _toolchain_paths(build)
        config = dict(root=str(root), generated=str(generated), settings_generated=str(settings_generated),
                      source=str(code), object=str(obj),
                      depfile=str(depfile), header_override=override is not None,
                      toolchain={name: str(path) for name, path in paths.items()})
        write_if_changed(recipe, json.dumps(config, sort_keys=True) + '\n')

        # The compiler names only selected headers. A new override member can
        # change the winner even if the previous header itself did not change.
        inputs = [code]
        if override is not None:
            members = directory / 'override-members.json'
            names = sorted((str(path.relative_to(override)), str(path.resolve()))
                           for path in override.rglob('*') if path.is_file())
            write_if_changed(members, json.dumps(names) + '\n')
            inputs.append(members)

        tool = register_tool(run, root, HostTool(
            'arm32-depfile', root / 'decomp/tools/mod_ninja_depfile.c', ('-std=c99', '-O2')))
        compiler_inputs = tuple(dict.fromkeys(
            candidate for name, path in paths.items() if name not in ('ld', 'objcopy')
            for candidate in (path, path.resolve())))
        toolchain_inputs = tuple(dict.fromkeys(
            candidate for path in paths.values() for candidate in (path, path.resolve())))
        compiler = shlex.join([str(paths['cc']), *ARM_FLAGS, '-MD', '-MF'])
        includes = _include_paths(root, generated, settings_generated, override)
        arguments = shlex.join(['-MT', 'object', *('-I' + str(path) for path in includes),
                                '-c', str(code), '-o'])
        cleanup = 'rm -f -- "$stage/contract.o" "$stage/compiler.d"; rmdir -- "$stage"'
        ninja_depfile = str(obj) + '.d'
        command = ' && '.join((
            f'stage=$(mktemp -d {shlex.quote(str(directory / ".layout.XXXXXXXX"))})',
            f'trap {shlex.quote(cleanup)} EXIT',
            f'{compiler} "$stage/compiler.d" {arguments} "$stage/contract.o"',
            f'{shlex.quote(str(tool))} "$stage/compiler.d" {shlex.join([ninja_depfile, str(obj)])}',
            f'mv -f -- "$stage/compiler.d" {shlex.quote(str(depfile))}',
            f'mv -f -- "$stage/contract.o" {shlex.quote(str(obj))}',
        ))
        graph = Graph(root)
        graph.rule('arm_layout_compile', '$action', depfile='$layout_depfile', audit=True)
        graph.edge([obj], 'arm_layout_compile', inputs, implicit=(tool, *compiler_inputs, *settings_headers),
                   implicit_outputs=[depfile],
                   variables={'action': command, 'layout_depfile': ninja_depfile})
        graph.rule('arm_layout_receipt', '$action', audit=True)
        script = root / 'decomp/mods/lib/menu/tests/conformance/compiler_layout.py'
        action = shlex.join([sys.executable, str(script), '--emit-receipt', str(recipe), str(receipt)])
        graph.edge([receipt], 'arm_layout_receipt', [obj, depfile, recipe, code],
                   implicit=(script, root / 'tools/ctest/ninja_actions.py',
                             root / 'decomp/tools/ninja_graph.py', Path(sys.executable), *toolchain_inputs),
                   variables={'action': action})
        run.register('layout-' + variant, graph)
        run.build('--quiet', receipt, env=dict(os.environ, **build.CCACHE_ENV))
        payload = receipt.read_bytes()
        write_if_changed(out / 'contract.json', payload)
        return json.loads(payload)


def field(layout,typename,name):
    return layout['structs'][typename]['fields'][name]


if __name__ == '__main__':
    import argparse

    parser = argparse.ArgumentParser(description=__doc__)
    actions = parser.add_mutually_exclusive_group(required=True)
    actions.add_argument('--out', type=Path)
    actions.add_argument('--emit-receipt', type=Path, nargs=2, help=argparse.SUPPRESS)
    args = parser.parse_args()
    if args.emit_receipt is not None:
        _write_receipt(*args.emit_receipt)
    else:
        result = compile_layout(ROOT, args.out)
        print(json.dumps({'contract': str(args.out / 'contract.json'), 'sha256': result['sha256']}))
