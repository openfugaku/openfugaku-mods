"""Validation of physical serial routing data for native constructors."""
RAW16 = (16, None, None)

def panel_parameters(transport=None, selection=None, framing=None):
    transport = (0xe0, 6) if transport is None else transport
    selection = (11, 3, 0, 12, 3, 1) if selection is None else selection
    framing = (16, 15, 7) if framing is None else framing
    if (type(transport) is not tuple or len(transport) != 2
            or any(type(v) is not int or not 0 <= v <= 0xffffffff for v in transport)
            or transport[0] & 1):
        raise ValueError('Panel transport requires control/configuration words without a busy bit')
    if (type(selection) is not tuple or len(selection) != 6
            or any(type(v) is not int for v in selection)
            or any(not (0 <= selection[n] < 18 and 0 <= selection[n+1] < 16
                        and selection[n+2] in (0, 1)) for n in (0, 3))
            or selection[:2] == selection[3:5]):
        raise ValueError('Panel selection requires two distinct GPIO pins and explicit levels')
    if framing == RAW16:
        return transport, selection, framing
    if (type(framing) is not tuple or len(framing) != 3
            or any(type(v) is not int for v in framing)
            or framing[0] != 16 or not 0 <= framing[2] <= 7
            or framing[1] != framing[2] + 8):
        raise ValueError('Panel framing requires a sixteen-bit word with adjacent command/data and byte fields')
    return transport, selection, framing


def validate_fixed_inputs(inputs):
    """Bounded register/GPIO wiring for declared MISO inputs, without a recipient model."""
    if type(inputs) is not tuple or len(inputs) > 16:
        raise ValueError('Fixed SPI inputs require an immutable bounded contract table')
    routes = set()
    for row in inputs:
        if type(row) is not tuple or len(row) != 6:
            raise ValueError('Invalid fixed SPI input contract')
        endpoint, control, configuration, selection, bits, received = row
        if (any(type(v) is not int for v in (endpoint,control,configuration,bits,received))
                or not 0 <= endpoint <= 255
                or not 0 <= control <= 0xffffffff or control & 1
                or not 0 <= configuration <= 0xffffffff or bits not in (8,16)
                or not 0 <= received < 1 << bits):
            raise ValueError('Invalid fixed SPI input word or transport')
        panel_parameters((control,configuration),selection,(16,None,None))
        route=(control,configuration,selection)
        if route in routes:
            raise ValueError('Ambiguous fixed SPI input selection')
        routes.add(route)
    return inputs
