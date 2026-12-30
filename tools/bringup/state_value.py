"""Read a planned firmware state field at its checked width."""


def read_field(read_memory, plan, name, *, address=None, core=None):
    return read_value(read_memory, plan[name] if address is None else address,
                      plan.get('field_bytes', {}).get(name, 4), core=core)


def read_value(read_memory, address, width=4, *, core=None):
    if type(width) is not int or not 1 <= width <= 4:
        raise ValueError('State-field width must be an integer from 1 through 4')
    data = (read_memory(address, width) if core is None
            else read_memory(address, width, core))
    if len(data) != width:
        raise ValueError('State-field read returned the wrong number of bytes')
    return int.from_bytes(data, 'little')
