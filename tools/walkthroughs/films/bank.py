"""Selected-body film shadow decoding for read-only workflow observations."""
from emulator import film_stage
from emulator.firmwares.x30_103 import film_stage as x30_film_stage
from emulator.firmwares.xe2_411 import film_stage as xe2_film_stage
from emulator.firmwares.xe2s_111 import film_stage as xe2s_film_stage
from emulator.firmwares.x100t_111 import film_stage as x100t_film_stage

# Bodies whose shadow is decoded through a verified per-firmware descriptor map.
VERIFIED = {'xe2-411': xe2_film_stage, 'xe2s-111': xe2s_film_stage, 'x30-103': x30_film_stage,
            'x100t-111': x100t_film_stage}


def decoder(camera):
    firmware=camera.catalog.firmware_id
    if firmware=='x70-110':
        return film_stage,film_stage.SHADOW,film_stage.SHADOW_BYTES
    module=VERIFIED.get(firmware)
    if module is None:
        raise ValueError('No checked film-shadow decoder for '+firmware)
    selected=getattr(camera,'_film_shadow_decoder',None)
    if selected is None:
        selected=module.VerifiedFilmStageDecoder()
        camera._film_shadow_decoder=selected
    elif selected.firmware_id!=firmware:
        raise ValueError('Cached film-shadow decoder belongs to another firmware')
    return selected,module.SHADOW,module.SHADOW_BYTES
