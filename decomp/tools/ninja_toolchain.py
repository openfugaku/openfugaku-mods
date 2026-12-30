"""Provision compiler prerequisites through a bounded Ninja bootstrap graph.

Compiler queries configure the main graphs, so their producer runs first in a
separate workspace. Actual executable outputs let Ninja repair a removed tool
without trusting a surviving installation stamp.
"""
import hashlib
from pathlib import Path
import shlex
import subprocess
import sys

from decomp.tools import build_toolchain
from decomp.tools.ninja_graph import Graph, NinjaWorkspace, PYTHON
from tools.compute import cpu


def register(run, family, repository, prefix):
    """Declare one installation and its verified executable members."""
    from decomp.toolchain import ensure, recipe

    repository, prefix = Path(repository).resolve(), Path(prefix).absolute()
    stamp = run.directory / 'installed.stamp'
    outputs = recipe.outputs(family, prefix)
    if family == 'gcc4':
        outputs = (*outputs, ensure.runtime_path(repository, prefix))
    # Checkouts that share an installation also share its Ninja command.
    command = [PYTHON.resolve(), '-m', 'decomp.toolchain.ensure', family,
               '--repository', repository, '--prefix', prefix, '--stamp', stamp]
    graph = Graph(repository)
    # Checkouts and rebases give these files new times. Only new names or
    # contents ask for provisioning: the copy keeps its time while they are the same.
    # The command runs the installation's checkout, so its modules are these
    # sources, not those of the checkout writing this graph.
    contents = run.directory / 'recipe.contents'
    graph.rule('copy_recipe', '{ echo $in; cat $in; } > $out.new && if cmp -s $out.new $out; then rm $out.new; '
                              'else mv $out.new $out; fi')
    graph.rule('provision_compiler', shlex.join(map(str, command)), console=True, audit=True, python_inputs=False)
    sources = [repository / 'decomp/tools/ninja_toolchain.py',
               repository / 'decomp/toolchain/ensure.py',
               repository / 'decomp/toolchain/github_artifacts.py',
               *recipe.inputs(repository, family)]
    graph.edge([contents], 'copy_recipe', inputs=sources)
    graph.edge([stamp], 'provision_compiler', inputs=[contents], implicit_outputs=outputs)
    run.register('compiler', graph)
    return (stamp, *outputs)


def ensure_compiler(identifier, repository, root=None):
    """Build the compiler producer before any configure-time compiler queries."""
    if identifier not in build_toolchain.ENSURE_FAMILIES:
        return
    from decomp.toolchain import ensure

    repository = Path(repository).resolve()
    tools = build_toolchain.resolve(identifier, repository,
                                    Path(root) if root is not None else build_toolchain.native_root(repository))
    family = build_toolchain.ENSURE_FAMILIES[identifier]
    # Keep the configured prefix spelling: resolving an existing Nix symlink
    # would make provisioning target the immutable store instead of its link.
    prefix = tools.root.absolute()
    if family == 'gcc4':
        alias = build_toolchain.native_root(repository).absolute()
        if prefix == alias.resolve():
            prefix = alias
    repository = ensure.installation_repository(repository, prefix)
    owner_prefix = repository / '.tools' / prefix.name
    if owner_prefix.resolve() == prefix.resolve():
        prefix = owner_prefix
    key = hashlib.sha256(str(prefix).encode()).hexdigest()[:20]
    workspace = NinjaWorkspace(repository / '.tools/ninja/toolchains' / family / key)
    with cpu.slots(1, label='compiler provisioning'), workspace.locked() as run:
        targets = register(run, family, repository, prefix)
        try:
            result = run.build(*targets, jobs=1, capture_output=True)
        except subprocess.CalledProcessError as error:
            sys.stderr.write((error.stdout or '') + (error.stderr or ''))
            raise
        if result.stdout != 'ninja: no work to do.\n':
            sys.stderr.write(result.stdout)
        sys.stderr.write(result.stderr)


def ensure_path(compiler, repository):
    """Provision a known profile used by an explicit freestanding object recipe."""
    repository = Path(repository).resolve()
    compiler = Path(compiler).absolute()
    for identifier in build_toolchain.ENSURE_FAMILIES:
        tools = build_toolchain.resolve(identifier, repository, build_toolchain.native_root(repository))
        if compiler == tools.cc.absolute():
            ensure_compiler(identifier, repository)
            return
