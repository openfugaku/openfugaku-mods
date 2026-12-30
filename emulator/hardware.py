"""Shared interfaces for the explicit X70 board model."""


class UnsupportedDevice(RuntimeError):
    """An instruction requested behavior the board model does not define."""


def exception_details(error, board=None):
    """Plain exception evidence; inspecting a traceback never advances a device."""
    import traceback
    result = dict(type=type(error).__name__, error=str(error),
                  traceback=''.join(traceback.format_exception(error)))
    details = getattr(error, 'details', None)
    if isinstance(details, dict): result.update(details)
    if isinstance(error, UnsupportedDevice):
        result.update({name: result.get(name) for name in
                       ('device', 'operation', 'address', 'size', 'value', 'cpu', 'pc')})
        current = error.__traceback__
        while current is not None:
            frame = current.tb_frame
            owner = frame.f_locals.get('self')
            if board is not None and any(owner is device for device in board.devices):
                result['device'] = type(owner).__name__
                result['operation'] = frame.f_code.co_name
                for name in ('address', 'size', 'value', 'core'):
                    value = frame.f_locals.get(name)
                    if type(value) in (int, str): result['cpu' if name == 'core' else name] = value
            current = current.tb_next
    return result
