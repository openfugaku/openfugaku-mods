"""Complete semantic encoding for observational device fingerprints."""
from collections import deque
from collections.abc import Mapping
from dataclasses import fields, is_dataclass
from functools import partial
from pathlib import PurePath
from types import FunctionType, MethodType
import weakref


class StateEncodingError(RuntimeError):
    """A host value cannot be represented without losing modeled state."""


def canonical_state(value, board, seen=None, device_refs=None):
    """Stable semantic encoding, including cycles in host observation state.

    Acyclic values retain their encoding. Ancestor references use traversal
    depth, never Python object addresses; shared non-ancestor values are still
    expanded, so incidental object sharing cannot change the fingerprint.
    """
    if value is board:
        return {"reference": "Board"}
    services = getattr(board, 'device_services', None)
    if services is not None and value is services:
        return {'reference': 'DeviceServices'}
    if device_refs is None:
        device_refs = {}
        for index, device in enumerate(board.devices):
            device_refs.setdefault(id(device), (index, type(device).__name__))
    reference = device_refs.get(id(value))
    if reference is not None:
        return {"device_reference": reference[0], "class": reference[1]}
    if value is None or isinstance(value, (str, int, float, bool)):
        return value
    if isinstance(value, PurePath):
        return {"path": str(value)}
    if isinstance(value, (bytes, bytearray)):
        return {"bytes": len(value), "hex": bytes(value).hex()}
    if type(value).__module__.split('.')[0] == 'numpy':
        import numpy as np
        if isinstance(value, (np.ndarray, np.generic)) and value.dtype.kind in 'biuf' and not value.dtype.hasobject:
            data = value.tobytes(order='C')
            return {'numeric': dict(dtype=value.dtype.str, shape=list(value.shape),
                scalar=isinstance(value, np.generic),
                writable=False if isinstance(value, np.generic) else value.flags.writeable,
                hex=data.hex())}
    seen = {} if seen is None else seen
    identity = id(value)
    if identity in seen:
        return {"cycle_reference": seen[identity]}
    seen[identity] = len(seen)
    try:
        def encode(item): return canonical_state(item, board, seen, device_refs)
        if isinstance(value, weakref.ReferenceType):
            return {'weak_reference': encode(value())}
        if isinstance(value, MethodType):
            return {'method': encode(value.__func__), 'owner': encode(value.__self__)}
        if isinstance(value, FunctionType):
            return {'callable': f'{value.__module__}.{value.__qualname__}',
                    'defaults': encode(value.__defaults__),
                    'kwdefaults': encode(value.__kwdefaults__),
                    'closure': [encode(cell.cell_contents) for cell in value.__closure__ or ()]}
        if isinstance(value, partial):
            return {'partial': encode(value.func), 'args': encode(value.args), 'keywords': encode(value.keywords)}
        if callable(value) and not hasattr(value, '__dict__'):
            return {'callable': f"{getattr(value, '__module__', '')}.{getattr(value, '__qualname__', type(value).__name__)}"}
        if (type(value) is dict and len(value) >= 256
                and all(type(key) is int and type(item) is bytes for key,item in value.items())):
            # Large integer-addressed byte maps have no nested state/cycles.
            # Keep the exact generic representation and reference precedence,
            # avoiding two recursive Python dispatches for every leaf pair.
            return [[encode(key) if id(key) in device_refs else key,
                     encode(item) if id(item) in device_refs else {
                         'bytes':len(item), 'hex':item.hex()}]
                    for key,item in sorted(value.items(), key=lambda pair:repr(pair[0]))]
        if isinstance(value, Mapping):
            return [[encode(key), encode(item)]
                    for key, item in sorted(value.items(), key=lambda pair: repr(pair[0]))]
        if isinstance(value, (list, tuple, deque)):
            return [encode(item) for item in value]
        if isinstance(value, (set, frozenset)):
            return sorted((encode(item) for item in value), key=repr)
        if is_dataclass(value):
            return {"class": type(value).__name__, "fields": encode(
                {field.name: getattr(value, field.name) for field in fields(value)})}
        if hasattr(value, "__dict__"):
            return {"class": type(value).__name__, "fields": encode(value.__dict__)}
        raise StateEncodingError(f"Cannot fingerprint state type {type(value).__name__}")
    finally:
        del seen[identity]
