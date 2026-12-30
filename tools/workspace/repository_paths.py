"""Resolve repository inputs while preserving their registered path names."""
import os
from pathlib import Path


def repository_input_name(root, value):
    """Return a repository-relative input name, including supported .tools links."""
    root = Path(root).resolve()
    path = Path(value)
    if not path.is_absolute() and '..' in path.parts:
        raise ValueError('Repository input must not traverse parent paths: ' + str(value))
    candidate = path if path.is_absolute() else root / path
    lexical = Path(os.path.normpath(candidate))
    if lexical.is_relative_to(root) and lexical.exists():
        return lexical.relative_to(root).as_posix()
    resolved = candidate.resolve()
    if resolved.is_relative_to(root):
        return resolved.relative_to(root).as_posix()

    tools = root / '.tools'
    aliases = []
    if tools.is_symlink():
        aliases.append(tools)
    elif tools.is_dir():
        for category in ('firmware', 'corpus', 'viewer-candidates',
                         'firmware-sources', 'boot-roms'):
            branch = tools / category
            if branch.is_symlink():
                aliases.append(branch)
            elif branch.is_dir():
                for entry in branch.iterdir():
                    if entry.is_symlink():
                        aliases.append(entry)
                    elif entry.is_dir():
                        aliases.extend(child for child in entry.iterdir() if child.is_symlink())
    for alias in sorted(aliases, key=lambda item: len(item.parts), reverse=True):
        target = alias.resolve()
        if resolved.is_relative_to(target):
            return (alias.relative_to(root) / resolved.relative_to(target)).as_posix()
    raise ValueError(f'Repository input resolves outside repository and its .tools links: {value}')
