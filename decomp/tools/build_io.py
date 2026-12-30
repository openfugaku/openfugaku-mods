"""Filesystem helpers shared by build frontends and Ninja steps."""
import os
import shutil
import subprocess
from pathlib import Path

# The tree these modules are part of, which no build output may be written into.
SOURCE_TREE = Path(__file__).resolve().parents[1]


def write_if_changed(path, text):
    """Keep a file's mtime unless its content changes (Ninja compares mtimes)."""
    path = Path(path)
    data = text.encode() if isinstance(text, str) else text
    try:
        if path.read_bytes() == data:
            return False
    except OSError:
        pass
    path.parent.mkdir(parents=True, exist_ok=True)
    temporary = path.with_name(f".{path.name}.{os.getpid()}")
    temporary.write_bytes(data)
    os.replace(temporary, path)
    return True


def symlink(source, target, *, tree=SOURCE_TREE):
    """Point `target` at `source`, replacing what is there. A target whose
    directory resolves into the source tree `tree` is refused: it would be
    written through an alias into tracked sources."""
    source, target = Path(source), Path(target)
    if target.is_symlink():
        existing = Path(os.readlink(target))
        if not existing.is_absolute():
            existing = target.parent / existing
        if os.path.normpath(os.path.abspath(existing)) == \
                os.path.normpath(os.path.abspath(source)):
            return
    parent = target.parent.resolve()
    tree = Path(tree).resolve()
    if parent == tree or tree in parent.parents:
        raise ValueError(f"refusing to write through a source-tree alias: {target}")
    if target.is_dir() and not target.is_symlink():
        try:
            target.rmdir()
        except OSError:
            shutil.rmtree(target)
    elif target.exists() or target.is_symlink():
        target.unlink()
    target.parent.mkdir(parents=True, exist_ok=True)
    temporary = target.with_name(f".{target.name}.{os.getpid()}")
    temporary.unlink(missing_ok=True)
    try:
        temporary.symlink_to(source)
    except OSError:
        if not source.exists():
            return
        if source.is_dir():
            subprocess.run(["cmd.exe", "/c", "mklink", "/J", str(temporary), str(source)],
                           check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        else:
            shutil.copyfile(source, temporary)
    os.replace(temporary, target)
