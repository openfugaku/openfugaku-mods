"""Record successful Ninja edges for one test session, across its processes."""

import hashlib
import json
import os
from pathlib import Path
import re
import shlex
import tempfile

ENV = "FUJIMOD_NINJA_AUDIT_DIR"
PREBUILD_ENV = "FUJIMOD_NINJA_PREBUILD"
# The journal a pytest session audits when it ends. Only its requests are
# attributed: a test that gives a build a journal of its own reads that
# journal's records directly.
SESSION_ENV = "FUJIMOD_NINJA_AUDIT_SESSION"
# Beside the edge records of one Ninja request: what asked for it.
ORIGIN = "origin.json"
# And why Ninja ran each of its edges, in Ninja's own words (`-d explain`).
REASONS = "reasons.txt"


def audited_command(command):
    # One file per completed edge avoids concurrent append and buffering
    # races. Enabling the journal never changes the command Ninja hashes.
    return f"({command}) && " + _record_outputs("$ninja_audit_outputs", "$$")


def _record_outputs(outputs, dollar):
    return (
        f'if [ -n "{dollar}{{{ENV}:-}}" ]; then '
        f'edge={dollar}(mktemp "{dollar}{{{ENV}}}/edge.XXXXXXXX") && '
        f"""printf '%s\\n' {outputs} > "{dollar}edge"; fi"""
    )


def record_command(outputs):
    """Shell command for an action that knows when it actually wrote outputs."""
    return _record_outputs(audit_value(outputs), "$")


def record_written(outputs):
    """Python equivalent of record_command for an action with conditional writes."""
    if journal := os.environ.get(ENV):
        with tempfile.NamedTemporaryFile(mode="w", dir=journal, prefix="edge.", delete=False) as record:
            record.write(_output_list(outputs) + "\n")


def _output_list(outputs):
    paths = [Path(output) for output in outputs]
    if not paths or any(not path.is_absolute() for path in paths):
        raise ValueError("audited Ninja edges must declare absolute outputs")
    return json.dumps(list(map(str, paths)), separators=(",", ":"))


# Linux limits one exec argument to 128 KiB (MAX_ARG_STRLEN) and Ninja runs
# each command as a single `/bin/sh -c` argument, so an inline output list is
# kept well below it; a longer one is read from a sidecar file at run time.
INLINE_LIMIT = 32 * 1024


def audit_value(outputs, sidecar_directory=None, *, relative_to=None):
    listing = _output_list(outputs)
    paths = [Path(output) for output in outputs]
    if sidecar_directory is None or len(listing) <= INLINE_LIMIT:
        return shlex.quote(listing)
    # Content-addressed, so an unchanged edge keeps its file and its command.
    # A checkout-relative listing names the same file from every slot, while
    # the sidecar's contents keep the absolute outputs a journal compares.
    name_basis = listing
    if relative_to is not None and all(path.is_relative_to(relative_to) for path in paths):
        name_basis = json.dumps([os.path.relpath(path, relative_to) for path in paths], separators=(",", ":"))
    sidecar = Path(sidecar_directory) / (hashlib.sha256(name_basis.encode()).hexdigest() + ".json")
    if not sidecar.is_file():
        sidecar.parent.mkdir(parents=True, exist_ok=True)
        temporary = sidecar.with_suffix(f".{os.getpid()}.tmp")
        temporary.write_text(listing)
        temporary.replace(sidecar)
    # The journal record is the same JSON text the inline form prints.
    return '"$(cat ' + shlex.quote(str(sidecar)) + ')"'


def attributed(environment, targets):
    """The environment for one Ninja request of an audited session.

    The request's edge records go to a directory of their own, beside a note
    of the test that was running, so a duplicate build names who asked for
    each of its builds. This changes no command Ninja hashes. A build that an
    audited edge starts itself keeps its parent's directory and origin.
    """
    journal = environment.get(ENV)
    if not journal or environment.get(SESSION_ENV) != journal:
        return environment
    directory = Path(tempfile.mkdtemp(prefix="request.", dir=journal))
    (directory / ORIGIN).write_text(json.dumps({
        "test": environment.get("PYTEST_CURRENT_TEST", ""),
        "worker": environment.get("PYTEST_XDIST_WORKER", ""),
        "prebuild": bool(environment.get(PREBUILD_ENV)),
        "targets": [os.fspath(target) for target in targets][:8],
    }))
    return dict(environment, **{ENV: str(directory)})


def reasons(environment):
    """The file an attributed request keeps Ninja's explanations in, or None
    for a build outside a recorded request."""
    journal = environment.get(ENV)
    if not journal or not (Path(journal) / ORIGIN).is_file():
        return None
    return Path(journal) / REASONS


def _origin(directory):
    """A line naming what asked for the request whose records `directory` holds."""
    try:
        note = json.loads((directory / ORIGIN).read_text())
    except (OSError, ValueError):
        return "a build outside a recorded request"
    if note.get("test"):
        asked = note["test"]
    elif note.get("prebuild"):
        asked = "the session's declared pre-build"
    else:
        asked = "no running test (collection or session setup)"
    return f"{asked} [{note['worker']}]" if note.get("worker") else asked


def _duplicate_builds(directory):
    """Each build of every canonical output path built more than once, oldest
    first: the request directory that holds its record, and the output names
    the record gives."""
    built = {}
    for record in sorted(Path(directory).rglob("edge.*"), key=lambda path: (path.stat().st_mtime_ns, path)):
        outputs = json.loads(record.read_text())
        if (not isinstance(outputs, list) or not outputs
                or any(not isinstance(path, str) or not Path(path).is_absolute() for path in outputs)):
            raise ValueError(f"invalid Ninja audit record: {record}")
        for path in {Path(path).resolve() for path in outputs}:
            built.setdefault(path, []).append((record.parent, tuple(outputs)))
    return {path: builds for path, builds in built.items() if len(builds) > 1}


def duplicate_origins(directory):
    """What asked for each build of every canonical output path built more than
    once, oldest build first."""
    return {path: [_origin(request) for request, _ in builds]
            for path, builds in _duplicate_builds(directory).items()}


_NAMED_PATH = re.compile(r"(?<![\w./-])/[^\s'\"()]+")


def _names(line, path):
    return path in line and re.search(r"(?<![\w./-])" + re.escape(path) + r"(?![\w./-])", line) is not None


def rebuild_reasons(request, outputs, limit=6):
    """Ninja's explanations for building these outputs in one request.

    The lines that name an output come first, then those that name a path
    such a line gives, so a chain of rebuilt inputs is followed to the file
    that changed. Ninja explains an output that is rebuilt only for a rebuilt
    input by naming the input alone; then the second value is False and the
    lines are the request's first explanations, one of which names that input.
    """
    try:
        lines = list(dict.fromkeys((Path(request) / REASONS).read_text().splitlines()))
    except OSError:
        return [], True
    wanted, chosen = list(outputs), []
    for path in wanted:  # grows with the paths the chosen lines name
        for line in lines:
            if len(chosen) == limit:
                return chosen, True
            if line not in chosen and _names(line, path):
                chosen.append(line)
                wanted += [named for named in _NAMED_PATH.findall(line) if named not in wanted]
    return (chosen, True) if chosen else (lines[:limit], False)


def duplicate_outputs(directory):
    """Count distinct canonical output paths per completed action."""
    return {path: len(origins) for path, origins in duplicate_origins(directory).items()}


def duplicate_report(directory, limit=20):
    """Lines naming each output built more than once, what asked for every
    build, and Ninja's reason for each build after the first."""
    duplicates = _duplicate_builds(directory)
    lines, explained = [], set()
    for path, builds in sorted(duplicates.items())[:limit]:
        lines.append(f"{path} ({len(builds)} builds)")
        for number, build in enumerate(builds, 1):
            lines.append(f"  build {number} asked by: {_origin(build[0])}")
            # The first build needs no reason, and one edge's outputs share theirs.
            if number == 1 or build in explained:
                continue
            explained.add(build)
            reasons, named = rebuild_reasons(*build)
            label = "Ninja" if named else "Ninja, of this request"
            lines += [f"    {label}: {reason}" for reason in reasons]
    if len(duplicates) > limit:
        lines.append(f"... and {len(duplicates) - limit} more")
    return lines


# The requests this process asked for during a pytest session (outside its declared pre-build).
REQUESTS = []


def record_request(request):
    """Note a build asked for while a pytest session runs, outside its declared
    pre-build, so the session can name the requests no test declared."""
    if os.environ.get(ENV) and not os.environ.get(PREBUILD_ENV):
        REQUESTS.append(repr(request))


def undeclared_requests(asked, declared):
    """The requests tests asked for that were not declared, each once."""
    return sorted(set(asked) - set(declared))
