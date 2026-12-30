"""Host diagnostics for the shared runtime and the isolated driver executor."""
from copy import deepcopy
import json


def summary(board):
    native = getattr(board, 'native', None)
    if native is not None and hasattr(native, 'observation'):
        state = json.loads(native.observation())
        events = state['timeline']['events']
        return dict(runtime=state,
                    queued_callbacks=sum(row[2] == 'device-event' for row in events),
                    pending_deadlines=[dict(device=row[3], tick=row[0]) for row in events
                                       if row[2] == 'device-deadline'])
    return dict(milestones=deepcopy(board.milestones), queued_callbacks=len(board.scheduled))


def _model_value(value):
    """Decode the device crate's tagged record values for host observation."""
    if value == 'None':
        return None
    if not isinstance(value, dict) or len(value) != 1:
        raise ValueError('Invalid native record value')
    kind, item = next(iter(value.items()))
    if kind in ('Int', 'Float', 'Bool', 'Str', 'Static'):
        return item
    if kind == 'Bytes':
        return bytes(item)
    if kind in ('List', 'Tuple'):
        items = [_model_value(v) for v in item]
        return tuple(items) if kind == 'Tuple' else items
    if kind == 'Dict':
        return {_model_value(k): _model_value(v) for k, v in item}
    raise ValueError('Unknown native record value: ' + kind)


def graphics_state(board):
    """Read the executing GPU's retained state without a model-class mirror."""
    nodes = json.loads(board.native.device_states('vector-gpu'))
    if len(nodes) != 1:
        return None
    engine = nodes[0]['engine']
    job = engine['last_job']
    return {**{key: engine[key] for key in ('jobs_started', 'jobs_completed', 'acknowledgments',
             'bytes_completed', 'busy')},
            'command_pending': engine['command_pending'] is not None,
            'status': dict(engine['regs']).get(0x34, 0),
            'last_job': {} if job is None else {key: _model_value(value) for key, value in job['fields']}}
