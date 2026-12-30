"""FUJIMOD/SETTINGS.JSN as lib/settings saves it (lib/settings DESIGN.md
"Power-safe saves"): plain JSON, padded with newlines so the file never gets
shorter. Guides read what a save wrote through `saved`; a file that does not
parse as JSON is not a whole save."""
import json

from tools.emulator.prepare.card import CardBusy, InvalidFile

SETTINGS = 'FUJIMOD/SETTINGS.JSN'


def read(camera, name):
    """The SD card file's bytes, None if absent, False while the SD card is
    busy. The SD card reader reports a missing file as InvalidFile."""
    try:
        return camera.card_file(name)
    except (FileNotFoundError, InvalidFile):
        return None
    except CardBusy:
        return False


def saved(camera):
    """The saved settings document, None if absent, False while the SD card
    is busy or the file is not a whole save."""
    data = read(camera, SETTINGS)
    if not data:
        return data
    try:
        return json.loads(data)
    except (UnicodeDecodeError, json.JSONDecodeError):
        return False


def section(camera, name, default=None):
    """One section of the saved document; `default` when the document has no
    such section, None while no whole save can be read."""
    document = saved(camera)
    if not isinstance(document, dict):
        return None
    return document.get(name, default)
