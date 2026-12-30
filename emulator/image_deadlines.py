"""Lazy guest-state observation for the image chain; no polling clock."""
from functools import wraps
from weakref import WeakSet, WeakKeyDictionary, ref

from .hardware import UnsupportedDevice

_observing = WeakSet()
_peers = WeakKeyDictionary()


def peer_refs(device, name):
    """Attachment cache outside checkpoint state, with no board retention.

    Board attachment appends to devices; checkpoint restoration retains the
    original device identities. A replaced list or later attachment rebuilds
    the cache. Weak references cannot retain a board through a cached peer.
    """
    devices = getattr(device.board, 'devices', ())
    key = (id(devices), len(devices))
    cached = _peers.get(device)
    if cached is None or cached[0] != key:
        peers = {}
        for peer in devices:
            kind = type(peer).__name__
            if kind in ('AfsFrameSource', 'InputProcessingControl', 'ProducerControl'):
                peers.setdefault(kind, []).append(ref(peer))
        cached = (key, {kind: tuple(values) for kind, values in peers.items()})
        _peers[device] = cached
    return cached[1].get(name, ())


def observe(device):
    # Coupled input/image/producer validators can consume each other's state.
    # A transient external guard avoids recursive observations without adding
    # a flag to a checkpointed peripheral ledger.
    if device in _observing:
        return
    _observing.add(device)
    try:
        device._observe_guest_state()
    except (KeyError, TypeError, ValueError, OverflowError) as error:
        raise UnsupportedDevice(f'{type(device).__name__} guest observation has malformed state: {error}') from error
    finally:
        _observing.discard(device)


def observe_sources(device):
    """Explicit guest-driven peer read; host projections never call this."""
    for reference in peer_refs(device, 'AfsFrameSource'):
        source = reference()
        if source is not None and source.has_guest_observation():
            observe(source)


def observed_access(method):
    @wraps(method)
    def access(device, *args, **kwargs):
        observe(device)
        result = method(device, *args, **kwargs)
        observe(device)
        return result
    return access
