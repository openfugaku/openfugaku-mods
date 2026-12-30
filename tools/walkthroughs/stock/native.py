"""Native stock inputs and located observations shared by feature workflows."""
def observation(camera, name):
    value = camera.catalog.data['observation'].get(name)
    if value is None:
        raise ValueError(f'{camera.catalog.data["body_id"]}: no located stock {name} observation')
    return value


def read(camera, field):
    if field['width'] not in (1, 2, 4):
        raise ValueError('A stock observation must be a byte, halfword or word')
    return int.from_bytes(camera.board.read_memory(field['address'], field['width'], 0), 'little')


def require_method(camera, name):
    """Body adapters refuse absent native workflows instead of inventing data."""
    method = getattr(camera, name, None)
    if not callable(method):
        raise ValueError(f'{camera.catalog.data["body_id"]}: no native stock {name} workflow')
    return method
