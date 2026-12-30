"""The repository Python modules a Ninja command reads.

A build cache keys an action on the inputs its edge declares.  A command that
runs a repository Python tool reads that tool's source and every repository
module it imports, so those files have to be declared with the rest of the
edge's inputs.  The scan reads the syntax tree rather than importing the tool:
an import inside a branch or a function still makes the module part of what
the command can read."""

import ast
from functools import lru_cache
import os
from pathlib import Path
import re
import shlex


from decomp.tools.ninja_action import ROOT_TOKEN, inside


ROOT = Path(__file__).resolve().parents[2]
PYTHON_NAMES = re.compile(r"python(?:3(?:\.\d+)?)?$")
INCLUDE_FLAGS = frozenset({"-I", "-iquote", "-isystem", "-idirafter", "-include", "-imacros", "--include"})
PLATFORM = (".venv", ".tools")

# A module can read repository data while it loads, before anything asks it a
# question. Those files belong to every action that runs the module.
DATA = {
    # `entries()` reads every registry record an id could resolve to.
    "tools.firmware_registry": ("firmware/*/*/firmware.json", "firmware/*/*/research.json"),
    # Resolving the default X70 target reads its boot ROM record and the
    # flash map's section manifest before it builds anything.
    "decomp.tools.build_target": ("decomp/firmwares/*/bootrom/rom.json",
                                  "firmware/mapped/manifest.json"),
}


def _expand(text, values):
    """Expand Ninja variables the way an edge command sees them."""
    result, index = [], 0
    while index < len(text):
        character = text[index]
        if character != "$" or index + 1 >= len(text):
            result.append(character)
            index += 1
            continue
        following = text[index + 1]
        if following == "$":
            result.append("$")
            index += 2
        elif following in " :":
            result.append(following)
            index += 2
        elif following == "{":
            end = text.find("}", index + 2)
            if end < 0:
                result.append(text[index:])
                break
            result.append(values.get(text[index + 2:end], ""))
            index = end + 1
        else:
            match = re.match(r"[A-Za-z0-9_]+", text[index + 1:])
            if match is None:
                result.append(character)
                index += 1
                continue
            result.append(values.get(match.group(), ""))
            index += 1 + len(match.group())
    return "".join(result)


def expanded_command(command, variables):
    return _expand(command, variables)


@lru_cache(maxsize=None)
def _module_file(root, name):
    """The file a dotted module name loads, or None.

    A repository package directory may keep a hyphen where its module name
    has an underscore (`research.film_simulation` is `research/film-simulation`),
    the mapping `tools.repo_imports.finder` installs."""
    base = root
    parts = name.split(".")
    for index, part in enumerate(parts):
        options = [part]
        if "_" in part and "-" not in part:
            options.append(part.replace("_", "-"))
        found = None
        for option in options:
            directory = base / option
            if directory.is_dir():
                found = directory
                break
            module = base / (option + ".py")
            if module.is_file():
                return module if index == len(parts) - 1 else None
        if found is None:
            return None
        if index == len(parts) - 1:
            initializer = found / "__init__.py"
            return initializer if initializer.is_file() else None
        base = found
    return None


def _module_name(path, root):
    relative = path.relative_to(root)
    parts = list(relative.parts)
    if parts[-1] == "__init__.py":
        parts = parts[:-1]
    else:
        parts[-1] = Path(parts[-1]).stem
    return ".".join(part.replace("-", "_") for part in parts)


@lru_cache(maxsize=None)
def _module_directory(root, name):
    """The directory of a namespace package a dotted name loads, or None.

    `decomp.mods.lib.settings` has no `__init__.py`; importing it needs the
    directory itself, and its submodules are read by name at run time."""
    base = root
    for part in name.split("."):
        options = [part]
        if "_" in part and "-" not in part:
            options.append(part.replace("_", "-"))
        found = None
        for option in options:
            directory = base / option
            if directory.is_dir():
                found = directory
                break
            if (base / (option + ".py")).is_file():
                return None
        if found is None:
            return None
        base = found
    return base


@lru_cache(maxsize=None)
def _modest_directory(path):
    """Whether a namespace package is small enough to declare whole."""
    total = 0
    for _, dirs, files in os.walk(path):
        dirs[:] = [name for name in dirs if name not in ("__pycache__", ".git")]
        total += len(files)
        if total > 128:
            return False
    return True


def _package(name, path):
    return name if path.name == "__init__.py" else name.rpartition(".")[0]


@lru_cache(maxsize=None)
def _import_statements(path):
    """A module's imports as (inside a function, level, module, names), in the order
    a visit of its source meets them; a plain import has level None.

    A build walks thousands of modules, and their syntax trees took 250 to 500 MB
    of every process that asked for one, so only this is kept.
    """
    try:
        tree = ast.parse(Path(path).read_text(errors="replace"), filename=os.fspath(path))
    except (OSError, SyntaxError):
        return ()
    found = []

    class Imported(ast.NodeVisitor):
        # An import inside a function body is read only when that function
        # runs, which a cache cannot know from the source. A module-level
        # import is part of loading the tool and always belongs to its inputs.
        inside = False

        def visit_Import(self, node):
            found.append((self.inside, None, None, tuple(alias.name for alias in node.names)))

        def visit_ImportFrom(self, node):
            found.append((self.inside, node.level, node.module or "",
                          tuple(alias.name for alias in node.names if alias.name != "*")))

        def visit_Call(self, node):
            function = node.func
            if (isinstance(function, ast.Name) and function.id == "__import__"
                    or isinstance(function, ast.Attribute) and function.attr == "import_module"):
                if node.args and isinstance(node.args[0], ast.Constant) and isinstance(node.args[0].value, str):
                    found.append((self.inside, None, None, (node.args[0].value,)))
            self.generic_visit(node)

        def visit_FunctionDef(self, node):
            outer, self.inside = self.inside, True
            self.generic_visit(node)
            self.inside = outer

        visit_AsyncFunctionDef = visit_FunctionDef

        def visit_Lambda(self, node):
            pass

    Imported().visit(tree)
    return tuple(found)


def _relative_module(base, level, module):
    parts = base.split(".") if base else []
    if level > 1:
        parts = parts[:-(level - 1)] if level - 1 <= len(parts) else []
    if module:
        parts.extend(module.split("."))
    return ".".join(parts)


@lru_cache(maxsize=None)
def _absolute_imports(path, name, *, functions=False):
    """Import names relative to the importing module, not the checkout root."""
    package = _package(name, Path(path))
    names = []
    for inside, level, module, imported in _import_statements(path):
        if inside and not functions:
            continue
        if level is None:
            names.extend(imported)
            continue
        base = _relative_module(package, level, module) if level else module
        if base:
            names.append(base)
            names.extend(f"{base}.{alias}" for alias in imported)
        else:
            names.extend(imported)
    return names


@lru_cache(maxsize=None)
def _imported(root, name):
    """What importing a dotted name loads: its file; or, for a name with no
    file of its own, the initializers of its enclosing packages and its
    directory when that is a namespace package small enough to declare."""
    found = _module_file(root, name)
    if found is not None:
        return found, (), None
    parts = name.split(".")
    initializers = []
    for length in range(1, len(parts)):
        package = ".".join(parts[:length])
        initializer = _module_file(root, package)
        if initializer is not None:
            initializers.append((package, initializer))
    directory = _module_directory(root, name)
    if directory is not None and not _modest_directory(directory):
        directory = None
    return None, tuple(initializers), directory


@lru_cache(maxsize=None)
def _imports(root, path, name, functions):
    """Each name a module imports, with what importing it loads. Every tool's
    closure walks the same modules, so a module's imports are resolved once."""
    return tuple((imported, _imported(root, imported))
                 for imported in map(str.strip, _absolute_imports(path, name, functions=functions)) if imported)


def _closure_relative(initial, root):
    # A module loaded with its package contributes every import it performs
    # while loading. A module reached through a lazy branch contributes its
    # own imports too; the depth bound stops a distant optional branch from
    # pulling in an unrelated tree.
    pending = [(name, Path(path), 0, "full") for name, path in initial]
    seen, processed, files = set(), set(), []

    def add(imported, loads, depth, mode):
        found, initializers, directory = loads
        if found is not None:
            pending.append((imported, found, depth, mode))
            return
        # A namespace package has no file of its own, but each enclosing
        # package's initializer still runs when the name is imported.
        for package, initializer in initializers:
            if initializer not in seen:
                pending.append((package, initializer, depth, "full" if mode == "full" else "leaf"))
        if directory is not None and directory not in seen:
            seen.add(directory)
            files.append(directory)

    while pending:
        name, path, depth, mode = pending.pop()
        identity = (path, mode)
        if identity in processed:
            continue
        processed.add(identity)
        if path not in seen:
            seen.add(path)
            files.append(path)
        if mode == "full":
            parts = name.split(".")
            for length in range(1, len(parts)):
                package = ".".join(parts[:length])
                add(package, _imported(root, package), depth, "full")
        else:
            for imported, loads in _imports(root, path, name, False):
                add(imported, loads, depth, "leaf")
        if depth <= 512:
            for imported, loads in _imports(root, path, name, True):
                if loads[0] is not None:
                    pending.append((imported, loads[0], depth + 1, _lazy_branch(root, loads[0])))
                else:
                    add(imported, loads, depth + 1, "leaf")
    listed = set(files)
    for name, patterns in DATA.items():
        if _module_file(root, name) not in listed:
            continue
        for pattern in patterns:
            for path in sorted(root.glob(pattern)):
                if path.is_file() and path not in listed:
                    listed.add(path)
                    files.append(path)
    return files


@lru_cache(maxsize=None)
def _lazy_branch(root, found):
    """How a module imported inside a function joins the closure: an emulator
    helper or tool brings its own package with it; other lazy branches declare
    the file and their own imports."""
    return "full" if found.is_relative_to(root / "emulator") or found.is_relative_to(root / "tools") else "leaf"


@lru_cache(maxsize=None)
def _closure_cached(initial, root):
    """The closure of one initial module set, shared by every edge that runs it."""
    return tuple(_closure_relative([(name, Path(path)) for name, path in initial], Path(root)))


def _closure(initial, root):
    return list(_closure_cached(tuple((name, os.fspath(path)) for name, path in initial), os.fspath(root)))


@lru_cache(maxsize=None)
def _relative_closure_cached(initial, root, directory):
    return tuple(sorted({os.path.relpath(path, directory)
                         for path in _closure_cached(initial, root)}))


def _relative_closure(initial, root, directory):
    """The closure's files relative to `directory`, sorted. Edges that run the
    same tool share one closure, so its relative spelling is computed once."""
    return list(_relative_closure_cached(tuple((name, os.fspath(path)) for name, path in initial),
                                         os.fspath(root), os.fspath(directory)))


def _parts(path):
    return [""] if path == os.sep else path.split(os.sep)


@lru_cache(maxsize=None)
def _closure_by_path(initial, root):
    """The closure's files as normalized path strings, sorted, with what says
    whether that is also the order of their spellings relative to a directory:
    their common ancestor, whether it is one of the files, and the names
    directly below it."""
    files = tuple(sorted({os.path.normpath(path) for path in _closure_cached(initial, root)}))
    if not files:
        return files, "", False, frozenset()
    ancestor = os.path.commonpath(files)
    depth = len(_parts(ancestor))
    below = frozenset(_parts(path)[depth] for path in files if path != ancestor)
    return files, ancestor, ancestor in files, below


@lru_cache(maxsize=None)
def _ordered_closure_cached(initial, root, directory):
    files, ancestor, listed, below = _closure_by_path(initial, root)
    if not files:
        return files
    # A spelling relative to `directory` is a run of `..` and the rest of the
    # path. When the directory leaves every file's path at the same depth, the
    # run is the same for all of them and their order is their order by path.
    # That holds unless the directory is the files' common ancestor or below
    # it, next to some of them.
    here, common = _parts(directory), _parts(ancestor)
    if here[:len(common)] != common or (not listed and (len(here) == len(common)
                                                         or here[len(common)] not in below)):
        return files
    return tuple(path for _, path in sorted((os.path.relpath(path, directory), path) for path in files))


def _ordered_closure(initial, root, directory):
    """The closure's files as absolute paths, in the order `_relative_closure`
    gives their spellings. A graph in another directory gets the same tuple,
    so nothing is spelled again for each of them."""
    return _ordered_closure_cached(tuple((name, os.fspath(path)) for name, path in initial),
                                   os.fspath(root), os.fspath(directory))


@lru_cache(maxsize=None)
def _resolved_directory(path):
    return Path(path).resolve()


_WORDS = re.compile(r"[^ \t\r\n]+")


@lru_cache(maxsize=8)
def _split(command):
    """A command's arguments, as `shlex.split` gives them. An edge asks for its
    command's modules and for its file arguments, so the same text is split
    twice in a row."""
    # A build writes thousands of commands whose only quoting is double quotes
    # that open and close inside one word, where they join what they enclose
    # to the rest of the word. Anything else goes to the shell's own rules.
    if "'" not in command and "\\" not in command:
        words = _WORDS.findall(command)
        if not any(word.count('"') % 2 for word in words):
            return tuple(word.replace('"', "") if '"' in word else word for word in words)
    return tuple(shlex.split(command))


def _python_arguments(arguments):
    """(module name or script path) for each Python invocation in an argv."""
    found = []
    for index, token in enumerate(arguments):
        token = token.replace(ROOT_TOKEN, "")
        if not PYTHON_NAMES.match(Path(token).name):
            continue
        rest = arguments[index + 1:]
        position = 0
        while position < len(rest) and rest[position].startswith("-") and rest[position] not in ("-m", "--"):
            position += 1
        if position < len(rest) and rest[position] == "-m" and position + 1 < len(rest):
            found.append(("module", rest[position + 1]))
        elif position < len(rest) and rest[position].endswith(".py"):
            found.append(("script", rest[position]))
    return found


def command_inputs(command, *, directory=None, root=None, absolute=False):
    """Repository Python files a plain argument vector command reads: spelled
    relative to `directory`, or with `absolute` as absolute paths in the same order."""
    root = _resolved_directory(os.fspath(root or ROOT))
    directory = _resolved_directory(os.fspath(directory or root))
    try:
        arguments = _split(command)
    except ValueError:
        return []
    initial = []
    for kind, value in _python_arguments(arguments):
        if kind == "module":
            path = _module_file(root, value)
            if path is not None:
                initial.append((value, path))
        else:
            path = Path(value)
            if not path.is_absolute():
                path = directory / path
            path = Path(os.path.normpath(path))
            if path.is_file() and path.is_relative_to(root):
                initial.append((_module_name(path, root), path))
    if absolute:
        return _ordered_closure(initial, root, directory)
    # The caller joins a relative input to the directory its graph runs in.
    return _relative_closure(initial, root, directory)


def script_inputs(paths, *, directory=None, root=None, absolute=False):
    """Repository imports read by Python files an edge already names as inputs."""
    root = _resolved_directory(os.fspath(root or ROOT))
    directory = _resolved_directory(os.fspath(directory or root))
    initial = []
    for path in paths:
        path = Path(path)
        if path.suffix != ".py" or not path.is_file() or not path.is_relative_to(root):
            continue
        initial.append((_module_name(path, root), path))
    if not initial:
        return []
    if absolute:
        return _ordered_closure(initial, root, directory)
    return _relative_closure(initial, root, directory)


def _inside_platform(path, root):
    return any(inside(path, os.path.join(root, name)) for name in PLATFORM)


def file_inputs(command, *, directory=None, root=None, absolute=False):
    """Source directories and files a plain argument vector names as inputs:
    spelled relative to `directory`, or with `absolute` as absolute paths in
    the same order.

    A compiler command names include roots and preincluded headers on its
    command line.  A cache has to see those files, and an action sees only
    what its edge declares, so the command's own file arguments are declared
    with the rest of its inputs.

    Build output under `out/` is not declared here. Its producing edges and
    the compiler's depfile already name what the action reads, and the action
    sandbox admits it. Whether such a directory exists yet is no part of the
    command: it does not on a cold graph and does on the next, so declaring
    it then would change the edge's declared list, its command, and rerun
    every compile of the second build."""
    root = os.fspath(_resolved_directory(os.fspath(root or ROOT)))
    build_output = os.path.join(root, "out")
    graph_directory = os.fspath(_resolved_directory(os.fspath(directory or root)))
    try:
        arguments = _split(command)
    except ValueError:
        return []

    def resolve(value, base):
        return os.path.normpath(os.path.join(base, value.replace(ROOT_TOKEN, root)))

    action_directory = graph_directory
    for index, token in enumerate(arguments[:-1]):
        if token == "--directory":
            action_directory = resolve(arguments[index + 1], graph_directory)
    named = []
    for index, token in enumerate(arguments):
        value = None
        if token in INCLUDE_FLAGS and index + 1 < len(arguments):
            value = arguments[index + 1]
        elif token.startswith("-I") and token != "-I":
            value = token[2:]
        if value is None:
            continue
        path = resolve(value, action_directory)
        if (inside(path, root) and not inside(path, build_output)
                and not _inside_platform(path, root) and os.path.exists(path)):
            named.append((os.path.relpath(path, graph_directory), path))
    return [path if absolute else spelling for spelling, path in sorted(set(named))]
