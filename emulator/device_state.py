"""A device's checkpointable state, wherever the model keeps it.

A Python device keeps its state in its attributes. A device whose state
lives in Rust (native/ARCHITECTURE.md) provides `__device_state__()`, returning
the attribute layout of its reference Python model, and
`__restore_device_state__(state)`. Checkpoints, fingerprints and portable snapshots go
through these two functions, so they see the same state either way.
"""


def state(device):
    """The device's state as {attribute: value} (live for Python devices)."""
    capture = getattr(type(device), '__device_state__', None)
    return capture(device) if capture is not None else device.__dict__


def restore(device, state):
    """Replace the device's state with `state` (owned by the device afterwards)."""
    load = getattr(type(device), '__restore_device_state__', None)
    if load is not None:
        load(device, state)
        return
    device.__dict__.clear()
    device.__dict__.update(state)
