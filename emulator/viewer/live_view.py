"""Native shooting presentations, distinct from capture blackouts and postview."""
from functools import cache


@cache
def pages(firmware_id):
    from tools.bringup.locators.corpus import Corpus
    from tools.bringup.locators.menu_scenes import names
    prefix='UILIB_SUB_SCR_'
    families=('RECMODE', 'RECZOOM_', 'PINTZOOM', 'RECS1START', 'FOCUSLOCK',
              'CAFCONTINUOUS', 'MOVIERECSTNBY', 'MOVIEZOOM_', 'AFAREA')
    roles={'RECDISPMODE', 'MOVIEREC', 'MOVIEREC_EVF_H', 'MOVIEREC_STILL',
           'FLASHMENU', 'FLASHCMP', 'SELFTIMERMODE', 'ISOMENU', 'WBMENU', 'WBKEL',
           'PIXCELSIZEMENU', 'QUALITYMENU', 'AEMENU', 'AFMENU', 'FSIMMENU',
           'DRANGEMENU', 'CUSTOMMENU', 'RECMENU', 'WBFINE', 'FILTERMENU',
           'APERTURESETMENU', 'PANORAMAANGLE', 'PANORAMADIRECTION', 'CYLINDER_MENU_ADV'}
    return {value:name for name,value in names(Corpus(firmware_id)).items()
            if name.startswith(prefix) and (role:=name[len(prefix):])
            and (role.startswith(families) or role in roles) and not role.endswith('INFO')}


def presents_scene(page_name):
    """Whether a shooting page shows the sensor image. Optical viewfinder pages
    (_OVF_H) draw their information over the optical view, so they present none;
    they are still REC pages."""
    return not page_name.endswith('_OVF_H')


@cache
def scene_off_modes(firmware_id):
    """Native display choices that suppress the sensor image."""
    from tools.bringup.locators.corpus import Corpus
    from tools.bringup.locators.menu_layout import enum_names
    values = enum_names(Corpus(firmware_id), 'MODE_DISP_OSD_ON')
    return frozenset(values[name] for name in ('MODE_DISP_INFO_ON', 'MODE_DISP_LCD_OFF'))


@cache
def shooting_pages(firmware_id):
    """Stable shooting pages, including the sensor-free information display."""
    from tools.bringup.locators.corpus import Corpus
    from tools.bringup.locators.menu_scenes import names
    return tuple(pages(firmware_id)) + tuple(
        page for role, page in names(Corpus(firmware_id)).items()
        if role.startswith('UILIB_SUB_SCR_RECMODE') and role.endswith('INFO'))
