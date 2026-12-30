"""The names FUJIMOD SET-UP > MODS shows for the build's mods.

A mod whose menu row or guide uses another name than its folder is listed
here. Every other mod shows its folder's name in capitals.
"""
import re

LABELS = {
    'af': 'AUTOFOCUS',
    'controls': 'UNLOCKED CONTROLS',
    'f-log': 'F-Log RECORDING',
    'film-sims': 'FILM SIMULATION',
    'focalized-ui': 'FOCALIZED UI',
    'hardware-divide': 'FASTER CALCULATIONS',
    'hdmi-rec': 'HDMI OUTPUT',
    'highlight-meter': 'HIGHLIGHT METERING',
    'internal-data-backup': 'BACK UP INTERNAL DATA',
    'interval-timer': 'INTERVAL TIMER SHOOTING',
    'jpeg-max': 'ULTRAFINE JPEG',
    'level-fast': 'FASTER ELECTRONIC LEVEL',
    'live-view-speedups': 'LIVE VIEW OPTIMIZATION',
    'movie-film': 'MOVIE FILM SIMULATION',
    'ota-update': 'UPDATES',
    'pixel-map': 'PIXEL MAPPING',
    'raw-exposure': 'RAW HIGHLIGHT',
    'recipe-exif': 'RECIPE IN EXIF',
    'recipe-qr-export': 'SHOW QR CODE',
    'recipe-qr-import': 'QR CODE SCANNER',
    'sd-autostart': 'BOOT SETUP',
    'sd-boot-v2-runtime': 'BOOT RESILIENCE',
    'sd-boot-v2-stage1-internal-flash-install': 'BOOT SETUP',
    'sd-volume-name': 'FORMAT CARD NAME',
    'smooth-skin': 'SMOOTH SKIN EFFECT',
    'snap-focus': 'MF SNAP FOCUS',
    'tether': 'TETHERED SHOOTING',
    'usb-debug': 'USB DEBUGGING',
    'video-bitrate': 'MOVIE BIT RATE',
}
# A port in a folder of its own adds its processor or body to the mod's name.
PORT = re.compile(r'-(?:xpp|xp4|exrpro|xt20|x100f)$')


def label(name):
    base = PORT.sub('', name)
    return LABELS.get(name) or LABELS.get(base) or base.replace('-', ' ').upper()


def rows(mods):
    """The build's mods as MODS lists them: labeled, in the labels' order.

    Bodies provide BOOT SETUP through different mods. One that runs hides the
    others, so a name is never listed as both available and not available.
    """
    available = {}
    for row in mods:
        name = label(row['name'])
        available[name] = max(available.get(name, 0), int(row['available']))
    return [dict(name=name, available=available[name]) for name in sorted(available, key=str.upper)]
