"""Preserve unavailable native exposure tags without inventing a light value."""
import math


def capture_exposure(tags):
    compensation = float(tags[37380])
    if not math.isfinite(compensation):
        raise ValueError('Native exposure compensation is not finite')
    result = dict(iso=tags[34855], compensation=compensation)
    unavailable = []
    for name, tag in (('shutter_seconds', 33434), ('aperture_f_number', 33437)):
        raw = tags[tag]
        value = float(raw)
        result[name] = value if math.isfinite(value) else None
        result[name + '_rational'] = dict(numerator=raw.numerator, denominator=raw.denominator)
        if not math.isfinite(value) or value <= 0:
            unavailable.append(name)
    result['unavailable_exposure_fields'] = unavailable
    result['light'] = (result['shutter_seconds'] / result['aperture_f_number'] ** 2
                       if not unavailable else None)
    return result
