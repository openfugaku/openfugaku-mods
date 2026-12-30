"""Migrate the legacy FujiMod hook declarations after rebasing."""
from __future__ import annotations

import argparse
import json
from pathlib import Path
import re
import shutil
import stat
import subprocess
import sys

RENAMES = {
    "XPP_ENTRY_HOOK": "FM_HOOK_ENTRY_ARGS",
    "XPP_SHORT_ENTRY_HOOK": "FM_ARM32_SHORT_ENTRY_ARGS",
    "XPP_LONG_ENTRY_HOOK": "FM_ARM32_LONG_ENTRY_ARGS",
    "XPP_ENTRY_HOOK_WHEN_BYTE": "FM_HOOK_ENTRY_ARGS_WHEN_BYTE",
    "XPP_SHORT_ENTRY_HOOK_WHEN_BYTE": "FM_ARM32_SHORT_ENTRY_ARGS_WHEN_BYTE",
    "XPP_LONG_ENTRY_HOOK_WHEN_BYTE": "FM_ARM32_LONG_ENTRY_ARGS_WHEN_BYTE",
    "XPP_ENTRY_OBSERVER": "FM_HOOK_ENTRY_ARGS_OBSERVER",
    "XPP_SHORT_ENTRY_OBSERVER": "FM_ARM32_SHORT_ENTRY_ARGS_OBSERVER",
    "XPP_LONG_ENTRY_OBSERVER": "FM_ARM32_LONG_ENTRY_ARGS_OBSERVER",
    "XPP_ENTRY_HOOK_CHAIN": "FM_HOOK_ENTRY_ARGS_CHAIN",
    "XPP_STOCK": "FM_ENTRY_ARGS_STOCK",
    "XPP_RESUME_AT": "FM_RESUME_AT",
    "XPP_LONG_BRANCH": "FM_HOOK_LONG_BRANCH",
    "XPP_POINTER_HOOK": "FM_HOOK_POINTER_REG",
    "XPP_CALLBACK_WRAPPER": "FM_CALLBACK_WRAPPER",
    "XPP_ALIGNED_CALLBACK": "FM_ALIGNED_CALLBACK",
    "XPP_ARM_THUNK": "FM_ARM32_THUNK",
    "XPP_ENTRY_SUPPORTED": "FM_ARM32_ENTRY_SUPPORTED",
    "XPP_ENTRY_NEXT_SUPPORTED": "FM_ARM32_ENTRY_NEXT_SUPPORTED",
    "XPP_ENTRY_THUNKS": "FM_ARM32_ENTRY_ARGS_THUNKS",
    "XPP_LONG_ENTRY_THUNKS": "FM_ARM32_LONG_ENTRY_ARGS_THUNKS",
    "XPP_GUARDED_ENTRY_": "FM_ARM32_GUARDED_ENTRY_",
    "XPP_ALIGN_SP_": "FM_ARM32_ALIGN_SP_",
    "XPP_RESTORE_SP_": "FM_ARM32_RESTORE_SP_",
    "XPP_REGISTER_": "FM_ARM32_REGISTER_",
    "XPP_STRINGIFY": "FM_HOOK_STRINGIFY",
    "XPP_STRINGIFY_": "FM_HOOK_STRINGIFY_",
    "XPP_DATA_PROCESSING_": "FM_ARM32_DATA_PROCESSING_",
    "XPP_VPUSH_": "FM_ARM32_VPUSH_",
    "X70_OVERRIDE": "FM_OVERRIDE",
    "x70_override": "fm_override",
    "xpp_hook.h": "fm_hook.h",
    "xpp_context.h": "fm_xpp_context.h",
}
EXACT = r"\b(?:" + "|".join(map(re.escape, RENAMES)) + r")\b"
PREFIX = r"\b(?:X70_(?=HOOK_|STOCK_WORD|TARGET_STOCK_WORD|OVERRIDE)|x70_(?=hook_|override))"
LEGACY = re.compile(EXACT + "|" + PREFIX)
SOURCES = {".c", ".h", ".S", ".inc", ".py", ".md", ".json", ".txt", ".ts", ".toml", ".yaml", ".yml"}
MIGRATION_FILES = {"decomp/mods/HOOKS.md", "decomp/tools/hook_rename.py",
                   "decomp/tools/hook_rename_edits.json", "decomp/tools/test_hook_rename.py", "ledger.md"}


def rename_tokens(source):
    return LEGACY.sub(lambda match: RENAMES.get(match[0], "fm_" if match[0] == "x70_" else "FM_"), source)

LEGACY_SUBSTRINGS = {
    "-DX70_STOCK_WORD": "-DFM_STOCK_WORD",
    "-DX70_TARGET_STOCK_WORD": "-DFM_TARGET_STOCK_WORD",
    r"\bX70_STOCK_WORD": r"\bFM_STOCK_WORD",
    r"\bX70_(?:TARGET_)?STOCK_WORD": r"\bFM_(?:TARGET_)?STOCK_WORD",
    r"\nXPP_ENTRY_HOOK(": r"\nFM_HOOK_ENTRY_ARGS(",
    r"\nXPP_LONG_ENTRY_HOOK(": r"\nFM_ARM32_LONG_ENTRY_ARGS(",
    r"\nX70_HOOK_CALL(": r"\nFM_HOOK_CALL(",
    r"\nX70_HOOK_INSN(": r"\nFM_HOOK_INSN(",
    "_X70_HOOK_BL(": "_FM_HOOK_BL(",
}
MOVES = {
    "decomp/mods/lib/xpp-hook/README.md": "decomp/mods/HOOK_ARGS.md",
    "decomp/mods/lib/xpp-hook/include/xpp_context.h": "decomp/mods/include/fm_xpp_context.h",
    "decomp/mods/lib/xpp-hook/xt20-211/undefined_retry.S":
        "decomp/mods/lib/startup/xpp/thumb-retry/arch/arm32/undefined_retry.S",
    "decomp/mods/highlight-meter/xpp/tests/selection_probe/xpp_hook.h":
        "decomp/mods/lib/exposure/xpp/added-photometry/tests/selection_probe/fm_hook.h",
    "decomp/mods/lib/menu/xp4/tests/host/xpp_hook.h": "decomp/mods/lib/menu/xp4/tests/host/fm_hook.h",
}
DELETIONS = ("decomp/mods/lib/xpp-hook/include/xpp_hook.h", "decomp/mods/lib/xpp-hook/lib.json")
RETRY_SOURCE = "decomp/mods/lib/startup/xpp/thumb-retry/arch/arm32/undefined_retry.S"
RETRY_MANIFEST = "decomp/mods/lib/startup/xpp/thumb-retry/lib.json"
FIRMWARE_FILTER = ("decomp/app/", "decomp/firmwares/", "decomp/kernel/", "firmware/", "fujimod/")
RATCHETS = {
    "decomp/mods/ratchets/before-layers.txt",
    "decomp/mods/ratchets/build-layout.txt",
    "decomp/mods/ratchets/body-wiring.txt",
}
BODY = "decomp/mods/targets/xt20-211.json"
PLAN = "decomp/mods/restructure.json"
LEGACY_INCLUDE = 'lib/xpp-hook/include'

LIFECYCLE = re.compile(r'\bX70_(?:INIT|INIT_LATE|FINI|DATA_REGION[A-Z_]*|CODE_RODATA|TOOL_ENTRY)\s*\(')
HOOK_INCLUDE = re.compile(r'^#include "fm_hook\.h"\n', re.M)
OLD_INCLUDE = re.compile(r'^#include "xpp_hook\.h"\n', re.M)
LEGACY_LIBRARY = re.compile(r'(?<![\w-])xpp-hook(?![\w-])')


def replace_in_path(path, source, *, migrate_lifecycle_include=True):
    if path in MIGRATION_FILES or "build_allowlist" in path:
        return source
    old_source = source
    source = rename_tokens(source)
    for old, new in LEGACY_SUBSTRINGS.items():
        source = source.replace(old, new)
    if migrate_lifecycle_include and OLD_INCLUDE.search(old_source) and LIFECYCLE.search(source):
        if '#include "x70mod.h"' in source:
            source = HOOK_INCLUDE.sub("", source)
        else:
            source = HOOK_INCLUDE.sub('#include "x70mod.h"\n', source)
    if path in RATCHETS:
        source = source.replace("lib/xpp-hook\n", "")
    if path == PLAN:
        source = re.sub(r'^  "xpp-hook": \{\n(?:.+\n)*?  \},\n', "", source, flags=re.M)
    if path == BODY:
        source = source.replace('"xpp-hook"', '"startup/xpp/thumb-retry"')
    elif path.endswith(".json") and path != PLAN:
        source = re.sub(r'^ *"include": \[\n *"\.\./\.\./lib/xpp-hook/include"\n *\],\n', "", source, flags=re.M)
        source = re.sub(r'^ *"xpp-hook",\n', "", source, flags=re.M)
        source = re.sub(r',\n *"xpp-hook"(?=\n)', "", source)
        source = re.sub(r'"xpp-hook", *|, *"xpp-hook"|"xpp-hook"', "", source)
        source = re.sub(r'\[\n +\n *\]', "[]", source)
    if path.endswith(".md"):
        source = source.replace("decomp/mods/lib/xpp-hook/README.md", "decomp/mods/HOOK_ARGS.md")
        source = source.replace("../lib/xpp-hook/README.md", "../HOOK_ARGS.md")
        source = source.replace("../../xpp-hook/README.md", "../../../HOOK_ARGS.md")
    if path == "tools/runtime_install/rehearse_xpp.py":
        source = source.replace(
            "'decomp/mods/lib/xpp-hook/include/fm_hook.h', 'decomp/mods/lib/xpp-hook/lib.json',",
            "'decomp/mods/include/fm_hook.h',",
        )
    return source

# Filter the tracked and unignored paths before git grep opens any files. The
# firmware corpora and upstream projects do not contain maintained mod inputs.
CANDIDATE = r"X70_|XPP_|x70_hook_|x70_override|xpp-hook|xpp_hook\.h|xpp_context\.h"
EDITS = Path(__file__).with_name("hook_rename_edits.json")
FILM_GENERATOR = "decomp/mods/lib/films/picker/xpp/generate.py"
FILM_GENERATED = {
    "decomp/mods/film-sims-x100f/film_menu.generated.c",
    "decomp/mods/film-sims-x100f/film_menu.x100f-212.generated.c",
    "decomp/mods/lib/menu-stock-choices/film-xt3/film.generated.c",
    "decomp/mods/lib/menu-stock-choices/film-xt4/film.generated.c",
}


def run(args, root, *, no_match_ok=False):
    try:
        result = subprocess.run(args, cwd=root, capture_output=True, check=False)
    except FileNotFoundError as error:
        raise RuntimeError(f"{args[0]} is required for hook-rename. Install it and rerun the command.") from error
    if result.returncode and not (no_match_ok and result.returncode == 1):
        raise RuntimeError(result.stderr.decode(errors="replace").strip() or str(args[0]) + " failed")
    return result.stdout


def batches(values, size=256):
    for start in range(0, len(values), size):
        yield values[start:start + size]


def candidate_paths(root, scopes):
    tracked = run(["git", "ls-files", "-z", "--cached", "--others", "--exclude-standard", "--", *scopes], root)
    paths = sorted({
        name for raw in tracked.split(b"\0") if (name := raw.decode())
        and not name.startswith(FIRMWARE_FILTER)
        and Path(name).suffix in SOURCES
        and (root / name).is_file()
        and not (root / name).is_symlink()
    })
    matched = set()
    for batch in batches(paths):
        matches = run(["git", "--literal-pathspecs", "grep", "--untracked", "-I", "-l", "-z", "-E", "-e", CANDIDATE, "--", *batch],
                      root, no_match_ok=True)
        matched.update(path.decode() for path in matches.split(b"\0") if path)
    return matched


def syntax_includes(root, paths):
    """Find actual C include directives before deciding which lifecycle header to retain."""
    candidates = sorted(path for path in paths if Path(path).suffix in {".c", ".h"}
                        and OLD_INCLUDE.search((root / path).read_text()))
    matches = set()
    ast_grep = shutil.which("ast-grep")
    if candidates and ast_grep is None:
        raise RuntimeError("ast-grep is required for hook-rename. Run mise install ast-grep.")
    for batch in batches(candidates):
        results = run([ast_grep, "run", "--pattern", '#include "xpp_hook.h"', "--lang", "c",
                       "--json=stream", *batch], root, no_match_ok=True)
        matches.update(json.loads(row)["file"] for row in results.splitlines())
    return matches


def apply_edits(path, source, edits):
    for number, edit in enumerate(edits.get(path, ()), 1):
        # A grouped edit can match either the historical or additive layout.
        variants = (edit,) if isinstance(edit[0], str) else edit
        if any(new and new in source for _, new in variants):
            continue
        for old, new in variants:
            if old not in source or (not old and source):
                continue
            source = source.replace(old, new, 1)
            break
        else:
            anchors = ", ".join(repr(old) for old, _ in variants)
            raise ValueError(f"{path}: cannot apply migration edit {number}; expected {anchors}")
    return source


def scopes_at(root, invocation, arguments):
    scopes = []
    for argument in arguments:
        path = (invocation / argument).resolve().relative_to(root)
        scopes.append(path.as_posix())
    return scopes


def selected(path, scopes):
    return not scopes or any(scope == "." or path == scope or path.startswith(scope + "/") for scope in scopes)


def generate_film_sources(root, paths):
    body_flags = {"decomp/mods/film-sims-x100f/film_menu.generated.c": "xt20",
                  "decomp/mods/lib/menu-stock-choices/film-xt3/film.generated.c": "xt3",
                  "decomp/mods/lib/menu-stock-choices/film-xt4/film.generated.c": "xt4"}
    for path in sorted(paths):
        if path in body_flags:
            args = ["--body", body_flags[path]]
        else:
            args = ["--menu-target", "x100f-212"]
        subprocess.run([sys.executable, FILM_GENERATOR, *args], cwd=root, check=True)


def plan(root, scopes):
    """The file contents the migration writes (None deletes) and the generated
    files it regenerates."""
    edits = json.loads(EDITS.read_text())
    candidates = candidate_paths(root, scopes)
    lifecycle_includes = syntax_includes(root, candidates)
    moves = {old: new for old, new in MOVES.items()
             if (root / old).is_file() and (selected(old, scopes) or selected(new, scopes))}
    paths = candidates | moves.keys()
    paths.update(path for path in edits if selected(path, scopes) and path not in moves.values())
    paths.update(path for path in DELETIONS if selected(path, scopes))
    if RETRY_SOURCE in moves.values():
        paths.add(RETRY_MANIFEST)
    elif not (root / RETRY_SOURCE).is_file():
        paths.discard(RETRY_MANIFEST)
    pending = {}
    regenerate = set()
    for path in sorted(paths):
        file = root / path
        destination = moves.get(path, path)
        exists = file.is_file()
        if path in DELETIONS:
            if exists:
                pending[path] = None
            continue
        original = file.read_text() if exists else ""
        if ".generated." in path:
            if path in FILM_GENERATED and LEGACY.search(original):
                regenerate.add(path)
            continue
        updated = replace_in_path(path, original, migrate_lifecycle_include=path in lifecycle_includes)
        updated = apply_edits(destination, updated, edits)
        if path in moves:
            if (root / destination).exists():
                raise RuntimeError(f"{path}: migration destination {destination} already exists")
            pending[path] = None
            pending[destination] = updated
        elif original != updated:
            pending[path] = updated
    return pending, regenerate


def legacy_paths(root, scopes):
    """The repository-relative paths the migration would change."""
    pending, regenerate = plan(root, scopes)
    return sorted(pending.keys() | regenerate)


def migrate(root, scopes, *, check=False):
    if check:
        paths = legacy_paths(root, scopes)
        for path in paths:
            print(path)
        return bool(paths)
    pending, regenerate = plan(root, scopes)
    for path, content in pending.items():
        file = root / path
        if content is None:
            file.unlink()
        else:
            file.parent.mkdir(parents=True, exist_ok=True)
            file.write_text(content)
    if regenerate:
        generate_film_sources(root, regenerate)
    print(f"Migrated {len(pending) + len(regenerate)} paths")
    return False


def retired_reference(source, *, assembly=False):
    """Locate a legacy identifier in compiled source or an include directive."""
    from decomp.tools import mod_hook_policy

    comments = re.compile(r"/\*.*?\*/|//[^\n]*" + (r"|@[^\n]*" if assembly else ""), re.S)
    uncomments = comments.sub(lambda match: re.sub(r"[^\n]", " ", match[0]), source)
    include = re.search(r'^\s*#\s*include\s*["<](xpp_(?:hook|context)\.h)[">]', uncomments, re.M)
    if include:
        return uncomments.count("\n", 0, include.start(1)) + 1, include[1]
    for hook in mod_hook_policy.declarations(source, assembly=assembly):
        if LEGACY.search(hook.spelling):
            return hook.line, hook.spelling
    literal = re.compile(r""""(?:\\.|[^"\\\n])*"|'(?:\\.|[^'\\\n])*'""")
    code = literal.sub(lambda match: " " * len(match[0]), uncomments)
    if old := LEGACY.search(code):
        identifier = re.match(r"\w+", code[old.start():])
        return code.count("\n", 0, old.start()) + 1, identifier[0] if identifier else old[0]
    return None


# One build asks about a package's files for every mod that links it (3,866
# requests in an X70 release build), so a file is read once for each state of
# it: (path, question) -> ((inode, size, modification and change time), answer).
_FILE_ANSWERS = {}


def _once_per_state(path, answer):
    """`answer(path)` for a regular file, read again only after the file changed; None for anything else."""
    try:
        status = path.stat()
    except OSError:
        return None
    if not stat.S_ISREG(status.st_mode):
        return None
    state = (status.st_ino, status.st_size, status.st_mtime_ns, status.st_ctime_ns)
    known = _FILE_ANSWERS.get((path, answer))
    if known is None or known[0] != state:
        known = _FILE_ANSWERS[path, answer] = (state, answer(path))
    return known[1]


def _defines_new_hooks(header):
    return "#define FM_HOOK_BL(" in header.read_text()


def _retired_reference_in(path):
    return retired_reference(path.read_text(errors="replace"), assembly=path.suffix in (".S", ".inc"))


def require_migrated_sources(directory, sources, framework):
    """After cutover, guard selected source files and their package headers."""
    if (framework / "lib" / "xpp-hook" / "include" / "xpp_hook.h").is_file():
        return
    if not _once_per_state(framework / "include" / "fm_hook.h", _defines_new_hooks):
        return
    from decomp.tools.mod_package_layout import package_files

    headers = (path for path in package_files(directory) if path.suffix in (".h", ".inc"))
    for path in (*sources, *headers):
        if old := _once_per_state(path, _retired_reference_in):
            line, name = old
            raise ValueError(f"{path}:{line}: legacy hook name {name}; run mise run hook-rename")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true", help="list paths that need migration")
    parser.add_argument("paths", metavar="PATH", nargs="*")
    args = parser.parse_args()
    invocation = Path.cwd()
    root = Path(run(["git", "rev-parse", "--show-toplevel"], invocation).decode().strip())
    try:
        return migrate(root, scopes_at(root, invocation, args.paths), check=args.check)
    except (OSError, ValueError, RuntimeError, subprocess.CalledProcessError) as error:
        parser.exit(1, f"hook-rename: {error}\n")


if __name__ == "__main__":
    raise SystemExit(main())
