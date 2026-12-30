"""Ninja producer for the ARM32 native resource catalog."""
from dataclasses import dataclass
import hashlib
import io
import json
from pathlib import Path
import shlex
import sys
import tarfile
import tempfile

from decomp.tools import mod_catalog, mod_compile
from decomp.tools import ninja_graph
from decomp.tools.ninja_graph import Graph, PYTHON, relocated_text, rooted_value, write_if_changed
from decomp.mods.lib.native_ui import CATALOG_ALLOCATIONS
from tools import firmware_registry as registry
from tools import stock_facts


ROOT = Path(__file__).resolve().parents[2]
TOOLS = Path(__file__).resolve().parent
INCLUDES = ("x70_native_catalog.c.inc", "x70_native_catalog.S.inc", "x70_native_catalog_config.h")
REPORT = "native-catalog-inputs.json"
MEMBERS = (REPORT, *INCLUDES)


@dataclass(frozen=True)
class CatalogBundle:
    directory: Path

    @property
    def report(self):
        return self.directory / REPORT

    @property
    def includes(self):
        return mod_compile.HeaderInputs(self.directory, tuple(self.directory / name for name in INCLUDES))

    @property
    def status(self):
        return self.directory.parent / "status.json"

    @property
    def payload(self):
        return self.directory.parent / "catalog.tar"

    @property
    def refusal(self):
        status = json.loads(self.status.read_text())
        if status["kind"] == "target-input":
            return status["message"]
        if status["kind"] != "success":
            raise ValueError(f"Invalid catalog status: {self.status}")
        return None


def stock_inputs(entry):
    """Checked stock inputs used to read a body's initialized catalog tables."""
    source = entry["source"].get("storage", entry["source"])
    return [entry["_dir"] / "firmware.json", stock_facts.firmware_file(entry, "facts.json"),
            stock_facts.firmware_file(entry, "update-load-map.json"), registry.relative_registry_path(source["path"])]


def _inputs(target, symbols, target_proof):
    from fujimod import _native

    entry = registry.load(target["firmware"])
    reference = registry.load(json.loads(mod_catalog.PLAN.read_text())["reference_firmware"])
    if entry["id"] != reference["id"] and not (target.get("symbol_map") and target_proof):
        raise ValueError("The ported Ninja catalog needs the inputs of its verified symbol map")
    manifest = registry.mapped_manifest(reference)
    # Registry validation opens every mapped section, including resources
    # that are not returned by the executable-region reader.
    sections = manifest["sections"] + manifest.get("unresolved_segments", [])
    return [
        mod_catalog.PLAN, *stock_inputs(entry), reference["_dir"] / "firmware.json",
        registry.unit_path(reference, "mapped") / "manifest.json",
        *(ROOT / item["file"] for item in sections),
        symbols, *sorted(symbols.glob("*.txt")), *target_proof,
        Path(__file__), PYTHON, Path(_native.__file__),
        TOOLS / "mod_catalog.py", TOOLS / "build.py", TOOLS / "build_symbols.py",
        TOOLS / "mod_symbols.py", TOOLS / "stock_code.py", TOOLS / "stock_symbols.py", ROOT / "decomp/mods/lib/native_ui.py",
        ROOT / "tools/firmware_registry.py", ROOT / "tools/firmware_bytes.py",
        ROOT / "tools/sd_boot/image.py",
    ]


def register_catalog(run, root, *, target_file, symbols, owners, contributions,
                     target_proof=(), allow_refusal=False):
    """Declare a checked catalog, optionally reporting a typed target refusal."""
    root = Path(root).resolve()
    if not root.is_relative_to(run.directory):
        raise ValueError("Native catalog outputs must stay under their Ninja workspace")
    target_file = Path(target_file).resolve()
    symbols = Path(symbols).resolve()
    selected = sorted(set(owners) & {owner.value for owner in CATALOG_ALLOCATIONS})
    contributions = [(owner, str(Path(path).resolve())) for owner, path in contributions]
    request = dict(target=str(target_file), symbols=str(symbols), owners=selected, contributions=contributions)
    if allow_refusal:
        request["diagnostic"] = True
    recipe_text = json.dumps(request, sort_keys=True, separators=(",", ":")) + "\n"
    key = hashlib.sha256(relocated_text(recipe_text).encode()).hexdigest()[:24]
    directory = root / key
    bundle = CatalogBundle(directory / "members" if allow_refusal else directory)
    recipe = directory / "request.json"
    # The action names the checkout that wrote the recipe; a run over another
    # root rewrites these paths to it.
    write_if_changed(recipe, json.dumps(dict(request, root=str(ROOT)), sort_keys=True,
                                        separators=(",", ":")) + "\n")
    graph = Graph(ROOT)
    graph.rule("arm32_native_catalog", "$catalog_action", audit=True, runner=True)
    target = json.loads(target_file.read_text())
    implicit = _inputs(target, symbols, target_proof)
    if allow_refusal:
        # A missing stock receipt/DAT must reach the catalog's typed check.
        # Watch its containing directory so adding it retries this recipe.
        for path in stock_inputs(registry.load(target["firmware"])):
            if not path.is_file():
                implicit[implicit.index(path)] = path.parent
    graph.edge([bundle.status if allow_refusal else bundle.report], "arm32_native_catalog",
               [recipe, target_file, *(Path(path) for _, path in contributions)],
               implicit=tuple(dict.fromkeys(implicit)),
               implicit_outputs=[bundle.payload] if allow_refusal else bundle.includes.headers,
               variables={"catalog_action": shlex.join([
                   str(PYTHON), "-m", "decomp.tools.mod_ninja_catalog", "generate", str(recipe),
               ])})
    run.register(f"arm-native-catalog-{key}", graph)
    return bundle


def register_catalog_members(run, bundle):
    """Declare the generated includes only after the target accepts the catalog."""
    if bundle.refusal is not None:
        raise ValueError("A refused catalog has no generated members")
    graph = Graph(ROOT)
    graph.rule("arm32_native_catalog_members", "$catalog_action", audit=True, runner=True)
    graph.edge([bundle.report], "arm32_native_catalog_members",
               [bundle.status, bundle.payload, Path(__file__), PYTHON],
               implicit_outputs=bundle.includes.headers,
               variables={"catalog_action": shlex.join([
                   str(PYTHON), "-m", "decomp.tools.mod_ninja_catalog", "materialize", str(bundle.directory),
               ])})
    run.register(f"arm-native-catalog-{bundle.directory.parent.name}-members", graph)


def _write_member(output, data):
    if write_if_changed(output, data):
        output.chmod(0o444)


def _generate(recipe):
    from decomp.tools import build

    data = rooted_value(json.loads(recipe.read_text()))
    execution = ninja_graph.execution_root()
    if execution is not None and isinstance(data.get("root"), str):
        data = ninja_graph.rebase_paths(data, data["root"], execution)
    target = json.loads(Path(data["target"]).read_text())
    reference = json.loads(mod_catalog.PLAN.read_text())["reference_firmware"]
    if (build.TARGET.firmware_id != reference or
            build.symbol_root(target["unit"]).resolve() != Path(data["symbols"])):
        raise ValueError("Catalog request does not match the selected build symbols")
    directory = recipe.parent
    allow_refusal = data.get("diagnostic", False)
    bundle = CatalogBundle(directory / "members" if allow_refusal else directory)
    with tempfile.TemporaryDirectory(prefix="catalog-", dir=directory) as temporary:
        stage = Path(temporary)
        try:
            mod_catalog.generate_files([(owner, Path(path)) for owner, path in data["contributions"]],
                                       data["owners"], stage, target)
        except mod_catalog.CatalogInputError as error:
            if not allow_refusal:
                raise
            write_if_changed(bundle.payload, b"")
            write_if_changed(bundle.status, json.dumps(dict(kind="target-input", message=str(error))) + "\n")
            return
        if allow_refusal:
            packed = io.BytesIO()
            with tarfile.open(fileobj=packed, mode="w") as archive:
                for name in MEMBERS:
                    item = tarfile.TarInfo(name)
                    with (stage / name).open("rb") as stream:
                        item.size = (stage / name).stat().st_size
                        archive.addfile(item, stream)
            write_if_changed(bundle.payload, packed.getvalue())
            write_if_changed(bundle.status, '{"kind":"success"}\n')
        else:
            for name in MEMBERS:
                _write_member(directory / name, (stage / name).read_bytes())


def _materialize(directory):
    bundle = CatalogBundle(directory)
    if bundle.refusal is not None:
        raise ValueError("A refused catalog has no generated members")
    with tarfile.open(bundle.payload) as archive:
        members = archive.getmembers()
        if tuple(item.name for item in members) != MEMBERS or any(not item.isfile() for item in members):
            raise ValueError("Catalog bundle has unexpected members")
        for item in members:
            with archive.extractfile(item) as stream:
                _write_member(directory / item.name, stream.read())


if __name__ == "__main__":
    action, path = sys.argv[1:]
    {"generate": _generate, "materialize": _materialize}[action](Path(path))
