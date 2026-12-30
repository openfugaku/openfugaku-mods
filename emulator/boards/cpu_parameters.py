"""SoC CPU-memory parameters, independent of firmware-selected TCM addresses."""

from .profile import ProfileError, number


def tcm_parameters(soc):
    """Each TCM bank's size and reset word, read from the R-profile cores."""
    cores = [core for core in soc['processors'] if core.get('rprofile')]
    if not cores:
        raise ProfileError('SoC declares no R-profile core with TCM state')
    result = []
    for name in ('btcm', 'atcm'):  # Architectural CP15 opc2 order.
        states = {(number(core['rprofile'][name]['bytes']),
                   number(core['rprofile'][name]['reset_address'])) for core in cores}
        if len(states) != 1:
            raise ProfileError('R-profile processors declare different TCM state')
        size, reset = states.pop()
        if (size and (not 0x1000 <= size <= 0x800000 or size & (size - 1))
                or ((reset & ~1) & 0xfff) or (not size and reset & 1)):
            raise ProfileError('Invalid SoC TCM physical/reset parameters')
        result.append((size, reset))
    return result


def default_tcm_parameters():
    # The default checked platform is EXR II. A different SoC must
    # supply explicit constructor parameters; no body/firmware fallback.
    from tools.emulator.prepare.reference_profiles import resolve_soc
    return tcm_parameters(resolve_soc('exr2'))
