"""Native binary/toolchain and loaded Python adapter provenance."""
import hashlib
import json
from pathlib import Path
import sys
from types import CodeType, FunctionType, ModuleType
import fujimod._native as _binding
from fujimod._native import emulator as _native
from emulator.boards.profile import ProfileInputs, ResolvedProfile
from tools.emulator.prepare.catalog_board import RuntimeBoard

_REPOSITORY_ROOT = Path(__file__).resolve().parents[3]


def _json_digest(value):
    return hashlib.sha256(json.dumps(value, sort_keys=True, separators=(",", ":"),
                                     ensure_ascii=True).encode("utf-8")).hexdigest()


def _value(value, active=None):
    if active is None:
        active = set()
    if value is None:
        return {"type": "none"}
    if isinstance(value, bool):
        return {"type": "bool", "value": value}
    if isinstance(value, int):
        return {"type": "int", "value": str(value)}
    if isinstance(value, float):
        return {"type": "float", "hex": value.hex()}
    if isinstance(value, complex):
        return {"type": "complex", "real": value.real.hex(), "imag": value.imag.hex()}
    if isinstance(value, str):
        return {"type": "str", "value": value}
    if isinstance(value, bytes):
        return {"type": "bytes", "hex": value.hex()}
    if isinstance(value, Path):
        try:
            relative = value.resolve().relative_to(_REPOSITORY_ROOT)
        except (ValueError, OSError):
            return {"type": "path", "value": "<external>"}
        return {"type": "path", "value": relative.as_posix() or "."}
    if isinstance(value, CodeType):
        return {"type": "code", "value": _code(value)}
    identifier = id(value)
    if identifier in active:
        return {"type": "cycle", "class": type(value).__module__ + "." + type(value).__qualname__}
    active.add(identifier)
    try:
        if isinstance(value, (tuple, list, set, frozenset)):
            items = [_value(item, active) for item in value]
            if isinstance(value, (set, frozenset)):
                items.sort(key=lambda item: json.dumps(item, sort_keys=True))
            return {"type": type(value).__name__, "items": items}
        if isinstance(value, dict):
            items = [[_value(key, active), _value(item, active)] for key, item in value.items()]
            items.sort(key=lambda item: json.dumps(item[0], sort_keys=True))
            return {"type": "dict", "items": items}
        return {"type": "opaque", "class": type(value).__module__ + "." + type(value).__qualname__}
    finally:
        active.remove(identifier)


def _code(code):
    return {"name": code.co_name, "qualname": getattr(code, "co_qualname", code.co_name),
            "first_line": code.co_firstlineno, "argcount": code.co_argcount,
            "posonlyargcount": code.co_posonlyargcount, "kwonlyargcount": code.co_kwonlyargcount,
            "nlocals": code.co_nlocals, "stacksize": code.co_stacksize, "flags": code.co_flags,
            "bytecode_hex": code.co_code.hex(), "constants": [_value(value) for value in code.co_consts],
            "names": list(code.co_names), "varnames": list(code.co_varnames),
            "freevars": list(code.co_freevars), "cellvars": list(code.co_cellvars),
            "line_table_hex": (code.co_linetable if hasattr(code, "co_linetable") else code.co_lnotab).hex(),
            "exception_table_hex": getattr(code, "co_exceptiontable", b"").hex()}


def _function(function):
    if not _code_is_repository(function.__code__):
        return {"origin_module": function.__module__, "qualname": function.__qualname__}
    closure = []
    for cell in function.__closure__ or ():
        try:
            closure.append(_value(cell.cell_contents))
        except ValueError:
            closure.append({"type": "empty_cell"})
    data = {"code": _code(function.__code__), "defaults": _value(function.__defaults__),
            "kwdefaults": _value(function.__kwdefaults__), "closure": closure}
    return {"sha256": _json_digest(data), "origin_module": function.__module__,
            "qualname": function.__qualname__, "first_line": function.__code__.co_firstlineno}


def _code_is_repository(code):
    try:
        Path(code.co_filename).resolve().relative_to(_REPOSITORY_ROOT)
        return True
    except (ValueError, OSError):
        return False


def _class(cls):
    module = sys.modules.get(cls.__module__)
    filename = vars(module).get("__file__") if isinstance(module, ModuleType) else None
    if filename is None:
        return {"module": cls.__module__, "qualname": cls.__qualname__}
    try:
        Path(filename).resolve().relative_to(_REPOSITORY_ROOT)
    except (ValueError, OSError):
        return {"module": cls.__module__, "qualname": cls.__qualname__}
    functions, constants = {}, {}
    for name, member in sorted(vars(cls).items()):
        # Python 3.14 creates this lazy annotation evaluator per class.
        # Its generated code can differ across fresh interpreters; portable
        # checkpoint field schemas validate the serialized dataclass layout.
        if name == "__annotate_func__":
            continue
        if isinstance(member, (staticmethod, classmethod)):
            functions[name] = {"descriptor": type(member).__name__, **_function(member.__func__)}
        elif isinstance(member, FunctionType):
            functions[name] = {"descriptor": "function", **_function(member)}
        elif isinstance(member, property):
            for label, function in (("get", member.fget), ("set", member.fset), ("delete", member.fdel)):
                if function is not None:
                    functions[name + "." + label] = {"descriptor": "property", **_function(function)}
        elif name.isupper():
            constants[name] = _value(member)
    data = {"bases": [base.__module__ + "." + base.__qualname__ for base in cls.__bases__],
            "functions": functions, "constants": constants}
    return {"sha256": _json_digest(data), **data}


_DERIVED_MODULE_GLOBALS = {
    "emulator.graphics_devices": frozenset(("_UI_STREAM_CACHE", "_NATIVE_STREAM", "_NATIVE_FILL",
        "_NATIVE_COMPOSITE", "_NATIVE_COMPOSITE_TILED")),
    "emulator.loader_devices": frozenset(("_NATIVE_FEED",)),
}


def _loaded_module(module):
    functions, classes, constants = {}, {}, {}
    derived = _DERIVED_MODULE_GLOBALS.get(module.__name__, ())
    for name, member in sorted(vars(module).items()):
        if name in derived:
            continue
        if isinstance(member, FunctionType):
            functions[name] = _function(member)
        elif isinstance(member, type) and member.__module__ == module.__name__:
            classes[name] = _class(member)
        elif name.isupper():
            constants[name] = _value(member)
    data = {"functions": functions, "classes": classes, "constants": constants}
    if derived:
        data["derived_runtime_globals"] = sorted(derived)
    return {"sha256": _json_digest(data), **data}


def provenance():
    if __import__("sys").platform == "emscripten":
        return dict(backend="fujimod-emulator", version=_native.VERSION, rustc=_native.RUSTC_VERSION,
            target=_native.TARGET, pyo3=_native.PYO3_VERSION, python_abi="abi3-py310; GIL-enabled CPython",
            extension_sha256="statically-linked", unicorn_abi=_native.UNICORN_ABI, loaded_adapters={})
    return dict(backend="fujimod-emulator", version=_native.VERSION, rustc=_native.RUSTC_VERSION,
        target=_native.TARGET, pyo3=_native.PYO3_VERSION, python_abi="abi3-py310; GIL-enabled CPython",
        extension_sha256=hashlib.sha256(Path(_binding.__file__).read_bytes()).hexdigest(),
        unicorn_abi=_native.UNICORN_ABI,
        loaded_adapters={cls.__name__: _class(cls) for cls in
            (RuntimeBoard, ProfileInputs, ResolvedProfile)},
        loaded_adapter_encoding="Live class bases, methods, properties, defaults, closures and typed constants",
        limits=["Native engines and contexts are process-local and thread-affine.",
            "The native extension links the pinned Unicorn statically; its digest covers the engine.",
            "Binary digests are sampled from disk; already mapped binaries and concurrent edits are not an atomic snapshot.",
            "Execution retains declared model assumptions; it does not validate physical camera behavior."])


def native_device_provenance(board):
    """Observe actual Rust device kinds; binary provenance identifies their code."""
    devices = [{key: row[key] for key in ('name', 'kind') if key in row}
               for row in board.state()['bus']['devices']]
    return dict(devices=devices, sha256=_json_digest(devices),
                implementation='Rust device graph; implementation digest is native extension provenance')
