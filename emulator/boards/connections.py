"""Declared external connections; observations never read MMIO or firmware RAM."""
from .profile import ProfileError, thaw


def validate_connections(body):
    rows = body.get('connections', ())
    if not isinstance(rows, (list, tuple)):
        raise ProfileError('Connections must be a list')
    identifiers = set()
    for row in rows:
        if (not isinstance(row, dict) or set(row) != {'id', 'label', 'support', 'limits', 'signals'}
                or not all(isinstance(row[k], str) and row[k] for k in ('id', 'label', 'limits'))
                or row['id'] in identifiers or row['support'] not in ('modeled', 'partial', 'unmodeled')
                or not isinstance(row['signals'], (list, tuple))):
            raise ProfileError('Invalid connection declaration')
        identifiers.add(row['id'])
        for signal in row['signals']:
            if not isinstance(signal, dict):
                raise ProfileError('Invalid connection signal')
            source = signal.get('source')
            fields = {'gpio': {'port', 'pin', 'active_level'}, 'adc_below': {'channel', 'threshold'},
                      'usb': set(), 'hdmi_hpd': set()}
            if source not in fields or set(signal) != {'source', 'label'} | fields[source]:
                raise ProfileError('Invalid connection signal')
            if not isinstance(signal['label'], str) or not signal['label']:
                raise ProfileError('Connection signal requires a label')
            if source == 'gpio':
                if (any(type(signal[k]) is not int or not 0 <= signal[k] < 16 for k in ('port', 'pin'))
                        or type(signal['active_level']) is not int or signal['active_level'] not in (0, 1)
                        or str(signal['port']) not in body['inputs']['gpio']['gpio_inputs']):
                    raise ProfileError('Connection GPIO requires an explicit initial port level')
            if source == 'adc_below' and (type(signal['channel']) is not int or not 0 <= signal['channel'] < 12
                    or type(signal['threshold']) is not int or not 0 < signal['threshold'] <= 65535):
                raise ProfileError('Invalid connection ADC interval')


def sample_connections(board, declarations):
    """First signal is presence; extra signals expose contacts/receiver readiness.

    No signals means unknown, never disconnected. Missing devices likewise
    remain unknown. Support describes the peripheral, independently of presence.
    """
    def device(kind):
        matches = [d for d in board.devices if type(d).__name__ == kind]
        return matches[0] if len(matches) == 1 else None

    def observe(signal):
        source = signal['source']
        owner = device({'gpio': 'BootInputs', 'adc_below': 'PowerInputs',
                        'usb': 'PowerInputs', 'hdmi_hpd': 'HDMIStartup'}[source])
        if owner is None:
            value = active = None
        elif source == 'gpio':
            value = owner.gpio_input_pin(signal['port'], signal['pin'])
            active = value == signal['active_level']
        elif source == 'adc_below':
            value = owner.adc_samples[signal['channel']]
            active = value < signal['threshold']
        else:
            value = owner.usb_connected if source == 'usb' else owner.hpd
            active = bool(value)
        return dict(thaw(signal), value=value, active=active)

    result = []
    for declaration in declarations:
        row = thaw(declaration)
        row['signals'] = [observe(s) for s in declaration['signals']]
        presence = row['signals'][0]['active'] if row['signals'] else None
        row['connection'] = 'unknown' if presence is None else 'connected' if presence else 'disconnected'
        result.append(row)
    return result
