"""XP4 boot ROM start of an SD card: the ROM reads the card's `ffinit.bin` and `ffboot.bin` itself.

`RustApplicationBoard(**rom_start_options(...))` starts every core at the ROM reset vector with the card's own first
stage and further files on an emulated FAT32 SD card, the way a flash-loader card (`xp4-flash-loader-card-v1`) boots on
the camera. The ROM image is the registered boot ROM of the firmware (`tools/firmware_registry.boot_rom_path`). The
start facts are the firmware's generated `rom-start.generated.json`, resolved through the bundled catalog; the
boot-strap window is its processor block. The NOR is served through the strict mapped-read gate.
"""
import hashlib
import json
from pathlib import Path

from tools import firmware_registry as registry, stock_facts
from tools.emulator.prepare.card import normalize_files
from tools.emulator.prepare.xp4_serial_flash import mapped_read_gate

FLASH_LOADER_CARD_SCHEMA = 'xp4-flash-loader-card-v1'
ROM_SIZE = 0x8000
RESERVED = ('ffinit.bin', 'ffboot.bin')


class RomStartError(ValueError):
    pass


def resolved(firmware_id):
    """The firmware's ROM start facts and the processor window of their boot strap.

    Prefers the bundled catalog (`rom-start.generated.json`); falls back to a
    checked-in per-firmware `rom-start.json` in the registry directory before the
    catalog record is published upstream."""
    from fujimod import catalog
    payload = catalog.firmware_rom_start(firmware_id)
    if payload is not None:
        return json.loads(payload)
    entry = registry.load(firmware_id)
    local = stock_facts.firmware_file(entry, 'rom-start.json')
    if not local.is_file():
        raise RomStartError(f'{firmware_id} declares no ROM start facts')
    document = json.loads(local.read_text())
    if document.get('firmware_id') != firmware_id:
        raise RomStartError(f'{local} describes {document.get("firmware_id")!r}, not {firmware_id}')
    expected_sha = entry['source'].get('original', entry['source'])['sha256']
    if document.get('update_sha256') not in (entry['source']['sha256'], expected_sha):
        raise RomStartError(f'{local} update_sha256 does not match registered firmware {firmware_id}')
    from fujimod.emulator.catalog import resolve_firmware
    soc = resolve_firmware(firmware_id)['soc']
    block_id = document['boot_strap']['block_id']
    strap_block = next((block for block in soc.get('blocks', ()) if block.get('id') == block_id), None)
    if strap_block is None:
        raise RomStartError(f'{firmware_id}: processor declares no {block_id!r} block')
    return dict(document=document, boot_strap_block=dict(base=strap_block['base'], size=strap_block['size']))


def facts(firmware_id):
    """The generated ROM start document of `firmware_id`."""
    return resolved(firmware_id)['document']


def board_inputs(firmware_id):
    """The `rom_boot` keys `xp4_rom_boot_options` takes from the firmware's ROM start facts."""
    payload = resolved(firmware_id)
    document, window = payload['document'], payload['boot_strap_block']
    strap = document['boot_strap']
    return dict(boot_strap=dict(base=window['base'], size=window['size'],
                                sd_card_word=strap['sd_card_word'],
                                serial_flash_word=strap['serial_flash_word']),
                extra_register_banks=[(bank['base'], bank['end']) for bank in document['last_write_banks']],
                fixed_words={block['base']: [(word['offset'], word['value']) for word in block['words']]
                             for block in document['fixed_words']},
                power_inputs={input_['register']: input_['value'] for input_ in document['power_inputs']})


def boot_rom(firmware_id):
    """The registered 32 KiB ROM, verified by the registry and the ROM start facts."""
    path = registry.boot_rom_path(registry.load(firmware_id))
    data = path.read_bytes()
    if len(data) != ROM_SIZE or hashlib.sha256(data).hexdigest() != facts(firmware_id)['boot_rom']['sha256']:
        raise RomStartError(f'Boot ROM {path.name} is not the ROM of this camera')
    return data


def sd_transfer_ticks(profile):
    """The declared SD host transfer stand-in of the profile's processor."""
    from tools.emulator.prepare import catalog_blocks
    host = catalog_blocks.device(profile.soc, 'sd_host')
    if host is None:
        raise RomStartError('The processor declares no SD host block')
    return host.device['transfer_ticks']


def card_manifest(card_dir):
    manifest = Path(card_dir) / 'manifest.json'
    return json.loads(manifest.read_text()) if manifest.is_file() else None


def is_flash_loader_card(card_dir):
    manifest = card_manifest(card_dir) if Path(card_dir).is_dir() else None
    return manifest is not None and manifest.get('schema') == FLASH_LOADER_CARD_SCHEMA


SETTINGS = 'fujimod/settings.jsn'


def merged_settings(card, extra):
    """The card's FUJIMOD/SETTINGS.JSN object with an extra one's settings added; a differing value is refused."""
    def merge(base, override, path):
        result = dict(base)
        for key, value in override.items():
            if isinstance(value, dict) and isinstance(result.get(key), dict):
                result[key] = merge(result[key], value, path + (key,))
            elif key in result and result[key] != value:
                raise RomStartError(f'Extra FUJIMOD/SETTINGS.JSN changes the card\'s {".".join(path + (key,))}')
            else:
                result[key] = value
        return result
    try:
        card, extra = json.loads(card), json.loads(extra)
    except ValueError as error:
        raise RomStartError(f'FUJIMOD/SETTINGS.JSN to merge is not JSON: {error}') from None
    if not isinstance(card, dict) or not isinstance(extra, dict):
        raise RomStartError('FUJIMOD/SETTINGS.JSN to merge is not a JSON object')
    return json.dumps(merge(card, extra, ())).encode('ascii')


def card_files(card_dir, extra_files=None):
    """(path, bytes) pairs the emulated SD card holds: the card's first stages that are present, its FUJIMOD tree and
    `extra_files`. An extra FUJIMOD/SETTINGS.JSN adds its settings to the card's own file (a release card carries
    one); any other repeated file is refused."""
    card_dir = Path(card_dir)
    files = [(name, (card_dir / name).read_bytes()) for name in RESERVED if (card_dir / name).is_file()]
    root = card_dir / 'FUJIMOD'
    for path in sorted(root.rglob('*')) if root.is_dir() else ():
        if path.is_file():
            files.append(('FUJIMOD/' + path.relative_to(root).as_posix(), path.read_bytes()))
    extras = sorted(normalize_files(list((extra_files or {}).items())))
    for index, (name, data) in enumerate(files):
        if name.lower() == SETTINGS:
            extra = [content for extra_name, content in extras if extra_name.lower() == SETTINGS]
            if extra:
                files[index] = (name, merged_settings(data, extra[0]))
                extras = [(extra_name, content) for extra_name, content in extras if extra_name.lower() != SETTINGS]
    taken = {name.lower() for name, _ in files}
    clash = sorted(name for name, _ in extras if name.lower() in taken)
    if clash:
        raise RomStartError(f'Extra card files repeat files of the card: {clash}')
    return files + extras


def rom_start_options(firmware_id, card_dir, extra_files=None, *, sd_boot_buttons_held=True):
    """`RustApplicationBoard` keyword arguments for the ROM start of the flash-loader card in `card_dir`.

    `sd_boot_buttons_held` is the declared input of the camera's boot buttons at power-on (the X-T3's rear dial press and
    Fn1): held, the ROM loads the card's ffinit.bin; not held, it boots the installed firmware from the serial flash,
    whose contents the board's storage image supplies (`RustApplicationBoard(storage_image=...)`). `card_dir` may be None
    for a camera without an SD card; the buttons are then not held."""
    if card_dir is None:
        if sd_boot_buttons_held:
            raise RomStartError('Boot buttons held need a card: the ROM would find none to load')
        files = []
    else:
        if not is_flash_loader_card(card_dir):
            raise RomStartError(f'{card_dir} is not a {FLASH_LOADER_CARD_SCHEMA} card')
        manifest = card_manifest(card_dir)
        if manifest.get('firmware_id') != firmware_id:
            raise RomStartError(f"Card is for {manifest.get('firmware_id')}, not {firmware_id}")
        files = card_files(card_dir, extra_files)
        if sd_boot_buttons_held and {name for name, _ in files} & set(RESERVED) != set(RESERVED):
            raise RomStartError('Boot buttons held need the card\'s ffinit.bin and ffboot.bin')
    return dict(rom_boot=dict(rom=boot_rom(firmware_id), card_files=files,
                              sd_boot_buttons_held=sd_boot_buttons_held, **board_inputs(firmware_id)),
                serial_flash=dict(mapped_read=mapped_read_gate()))
