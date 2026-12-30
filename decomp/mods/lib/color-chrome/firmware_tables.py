"""The Color Chrome / FX Blue tables of the X100VI 1.31, read from its update file."""
from functools import cache

SOURCE = 'x100vi-131'


def update_file():
    from tools import firmware_registry
    return firmware_registry.source_path(firmware_registry.load(SOURCE))


@cache
def firmware_tables():
    """Per bank and profile "[Color Chrome level][FX Blue level]": six rows of codes[3], primary[4], secondary[4]
    (segment i: secondary[i] + primary[i] * x / 256) and the twelve header values; and the hue boundaries."""
    from tools import extract_x100vi_film_engine as engine
    image, _, _ = engine.x100vi_source()

    def rows(profile):
        return [[*r['codes']['raw'], *r['primary']['signed_values'], *r['secondary']['signed_values']]
                for r in profile['rows']]

    def headers(found):
        return {f"{h['control_11c_nonzero']}{h['control_120_nonzero']}": h['values']['signed_values'] for h in found}

    ordinary, reala = engine.color_chrome_inputs(image), engine.reala_selective_colour(image)
    bounds = {tuple(h['boundaries']['raw']) for h in ordinary['headers'][1:] + reala['headers']}
    if len(bounds) != 1:
        raise ValueError(f'active boundary sets differ: {bounds}')
    banks = {}
    for bank, found, skip in (('ordinary', ordinary, '00'), ('reala_ace', reala, None)):
        head = headers(found['headers'])
        banks[bank] = {f"{p['control_11c']}{p['control_120']}": dict(
                           rows=rows(p), header=head[f"{int(p['control_11c'] > 0)}{int(p['control_120'] > 0)}"])
                       for p in found['profiles'] if f"{p['control_11c']}{p['control_120']}" != skip}
    return dict(boundaries=list(bounds.pop()), **banks)
