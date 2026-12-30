"""Filter the matching API for one inspection selection in a Ninja edge."""

from __future__ import annotations

from collections.abc import Sequence
from dataclasses import dataclass
from hashlib import sha256
import json
from pathlib import Path
import re
import shlex
import shutil
import sys
import tempfile

from decomp.tools import mod_compile, ninja_graph

TOOLS = Path(__file__).resolve().parent
ROOT = TOOLS.parents[1]
REMOVED = "inspection-api.generated.json"
IDENTIFIER = re.compile(r"[A-Za-z_]\w*")


@dataclass(frozen=True)
class InspectionInputs:
    """The compiler's filtered include root and omitted declaration guard."""

    includes: mod_compile.HeaderInputs
    removed: Path

    @property
    def prerequisites(self) -> tuple[Path, ...]:
        return (*self.includes.headers, self.removed)


def _json(value: object) -> str:
    return json.dumps(value, sort_keys=True, separators=(",", ":")) + "\n"


def register_inspection(run, root: Path, api: mod_compile.HeaderInputs,
                        sources: Sequence[Path]) -> InspectionInputs:
    """Register a private filtered API for the explicitly selected inputs."""
    root = root.resolve()
    if not root.is_relative_to(run.directory):
        raise ValueError("Inspection outputs must stay under their Ninja workspace")
    if root.is_relative_to(api.directory.resolve()):
        raise ValueError("Inspection outputs must be separate from the shared API")
    headers = sorted(set(api.headers))
    names = [path.relative_to(api.directory) for path in headers]
    if Path("api.h") not in names or any(
        name != Path("api.h") and (name.parent != Path("api") or name.suffix != ".h") for name in names
    ):
        raise ValueError("Inspection needs the matching api.h and api/*.h inputs")
    sources = sorted(set(sources))
    if any(not path.is_absolute() or path.suffix not in (".c", ".S", ".h") for path in sources):
        raise ValueError("Inspection sources must be absolute .c, .S or .h paths")

    request = _json(dict(api=str(api.directory), headers=list(map(str, names)),
                         sources=list(map(str, sources))))
    token = sha256(ninja_graph.relocated_text(request).encode()).hexdigest()[:24]
    variant = root / token
    include = variant / "include"
    recipe = variant / "request.json"
    inputs = InspectionInputs(
        mod_compile.HeaderInputs(include, tuple(include / name for name in names)),
        variant / REMOVED,
    )
    ninja_graph.write_if_changed(recipe, request)
    graph = ninja_graph.Graph(ROOT)
    graph.rule("arm32_inspection_api", "$inspection_action", audit=True, runner=True)
    graph.edge(
        [inputs.removed], "arm32_inspection_api", [recipe, *headers, *sources],
        implicit=[
            Path(__file__).resolve(), ninja_graph.PYTHON, Path(mod_compile.__file__),
            Path(ninja_graph.__file__), *(TOOLS / name for name in ("headers.py", "build.py", "rename.py")),
        ],
        implicit_outputs=inputs.includes.headers,
        variables={"inspection_action": shlex.join([
            str(ninja_graph.PYTHON), "-m", "decomp.tools.mod_ninja_inspection", str(recipe),
        ])},
    )
    run.register(f"arm-inspection-api-{token}", graph)
    return inputs


def omitted_calls(diagnostics: str, removed: Path) -> list[str]:
    """Find GCC's implicit calls to declarations this inspection removed."""
    if "implicit declaration of function " not in diagnostics:
        return []
    from decomp.tools import mod

    return mod.inspection_omitted_calls(diagnostics, set(json.loads(removed.read_text())))


def _generate(recipe: Path) -> None:
    from decomp.tools import headers

    request = ninja_graph.rooted_value(json.loads(recipe.read_text()))
    original = Path(request["api"])
    identifiers: set[str] = set()
    for source in request["sources"]:
        identifiers.update(IDENTIFIER.findall(Path(source).read_text()))
    with tempfile.TemporaryDirectory(prefix="inspection-", dir=recipe.parent) as temporary:
        stage = Path(temporary)
        for name in request["headers"]:
            path = stage / name
            path.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(original / name, path)
        removed = headers.select_api_symbols(stage, identifiers)
        for name in request["headers"]:
            output = recipe.parent / "include" / name
            if ninja_graph.write_if_changed(output, (stage / name).read_bytes()):
                output.chmod(0o444)
    report = recipe.parent / REMOVED
    if ninja_graph.write_if_changed(report, _json(sorted(removed))):
        report.chmod(0o444)


if __name__ == "__main__":
    _generate(Path(sys.argv[1]))
