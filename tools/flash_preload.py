"""Compile the loader's mod preload through the shared C mod and hook builder."""
import json
from pathlib import Path
import shlex
import struct
import sys

from tools import firmware_registry as registry
from tools.sd_boot.image import sha


def compile_loader(policy, regions, inverted, mapping, output):
    from decomp.tools import mod
    from decomp.tools import mod_ninja_compile, mod_ninja_link
    from decomp.tools.ninja_graph import write_if_changed
    from toolchains.arm_runtime import archive

    output = Path(output).resolve()
    output.mkdir(parents=True, exist_ok=True)
    library = registry.ROOT / 'decomp/mods/lib/flash-preload/loader.c'
    rows = ','.join('{' + ','.join(str(value) + 'u' for value in row) + '}' for row in regions)
    source = output / 'bindings.c'
    write_if_changed(source, '#include ' + json.dumps(str(library)) + '\n'
        + 'const struct flash_preload_config flash_preload_config = {'
        + f'{len(regions)}u,{policy["alignment"]}u,{policy["loader"]["scratch"]}u,{{{rows}}}' + '};\n')
    target_include = output / 'target-include'
    target_include.mkdir(exist_ok=True)
    target_header = target_include / 'x70mod_target.h'
    write_if_changed(target_header, '/* Freestanding stock-loader ABI. */\n')

    loader = policy['loader']
    bindings = dict(flash_preload_call=loader['call'],
        flash_preload_stock_section4=loader['section4_reader'],
        flash_preload_stock_read=loader['block_reader'])
    hook_word = struct.unpack_from('<I', inverted, mapping['loader_dat'] + loader['call'])[0]
    if hook_word != int(loader['expected_call'], 0):
        raise ValueError('Stock loader preload call differs')

    mod.build.require_toolchain()
    flags = (*shlex.split(mod.matching_flags()), *shlex.split(mod.mod_default_flags()),
             '-O2', '-fomit-frame-pointer')
    includes = (output, mod.DECOMP / 'include', mod.DECOMP / 'app', mod.HEADER.parent,
                output / 'generated', target_include)
    compile_flags = (*flags,
        *(argument for include in includes for argument in ('-I', str(include.resolve()))),
        '-include', str(target_header.resolve()), '-iquote', str(output.resolve()))
    object_path = mod_ninja_compile.build_object(mod_ninja_compile.ObjectEdge(
        Path(mod.build.CC), source.resolve(), compile_flags,
        (library.resolve(), mod.HEADER.resolve(), target_header.resolve())),
        root=mod.build.build_root())
    objects = [('flash-preload', object_path)]
    # This loader links from the standalone GNU link workspace's request
    # directory. Spell the script and response the same way from there so the
    # script's KEEP selectors and the response name each object once.
    request = Path(mod.build.build_root()) / 'ninja/gnu-link/requests/request'
    naming = mod_ninja_link.ScriptSpelling(request, 1, root=mod.ROOT)
    script = mod.linker_script(loader['address'], loader['capacity'], objects, bindings, naming=naming)
    script_path = output / 'loader.ld'
    write_if_changed(script_path, script)
    linked = mod_ninja_link.build(mod_ninja_link.LinkEdge(
        Path(mod.build.LD), script_path.resolve(), (object_path,), archive=archive(), symbols=bindings,
        inputs=(library.resolve(), source.resolve(), target_header.resolve()), spelling=naming),
        root=mod.build.build_root())
    elf_bytes = linked.elf.read_bytes()
    elf = mod.read_elf(elf_bytes)
    summary = mod.object_summary(object_path)
    hooks, strings = elf['sections']['.x70mod.hooks'], elf['sections']['.x70mod.strings']
    records = mod.parse_records((hooks['address'], hooks['data']), (strings['address'], strings['data']),
        [('flash-preload', summary['sizes']['.x70mod.hooks'])])
    patches = mod.plan_words(records, [], lambda address: hook_word, lambda address: hex(address))
    payload, _ = mod.region_image(elf, loader['address'], loader['capacity'])
    if len(patches) != 1 or patches[0]['address'] != loader['call']:
        raise ValueError('Loader preload must declare exactly its verified call hook')
    (output / 'loader.elf').write_bytes(elf_bytes)
    (output / 'loader.bin').write_bytes(payload)
    return payload, patches, sha(library.read_bytes())
