"""Compose a verified AArch64 image mod build into XP5 SD boot startup files.

SD boot v1: the mod build's regions and hook words become a RAM overlay for the Rust
startup builder, which places them in the stock RAM image before the loader's
length and CRC are computed. The overlay refuses BSS, initialized bytes and
nonzero bytes.

SD boot v2: the card holds FujiMod's `marble_init.bin` and
`FUJIMOD.BIN`, and no firmware code or data image. FUJIMOD.BIN carries the resident regions and
the hook words in section 4, each word with its 4-byte stock value as the check before the write.
`--no-mods` composes a card with no regions and no words, and `--lamp` asks the stub to show its
result on the status lamp (the first camera run uses both). A build may hold only mods and
libraries reviewed to write no flash (`FLASH_FREE`). Section 5 words the build defers to lib/startup/xp5 travel in the resident
image; every other word is refused, as the firmware loads it at a time the loader cannot reach.

SD autostart (`--autostart`): FFAUTO.BIN carries what FUJIMOD.BIN
carries, the resident image and the section 4 words, for the flash-resident stub to install after
the reset stage's section 4 decode; lib/startup/xp5 applies the deferred section 5 words as after
an SD boot v2 start. It needs a body whose autostart facts install directly at that decode
(`stage2.mode` "direct"). Nothing here writes internal flash: installing the stub is a separate,
uncleared step.

This module checks the mod build's own identity and contract.
"""
import argparse
import json
from pathlib import Path
import shutil
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]

from tools import firmware_registry as registry
from tools.bringup import xp5_sd_boot_v2_catalog as sd_boot_v2
from tools.sd_boot import xp5_sd_autostart
from tools.sd_boot import xp5_sd_boot_v2_loader
from tools.sd_boot.image import sha

SD_CARD_TOOL = ROOT / 'fujimod/target/debug/fujimod-sd-card'
SCHEMA = 'xp5-sd-boot-v1-fujimod'
SCHEMA_V2 = 'xp5-sd-boot-v2-fujimod'
V2_MODE = 'xp5-sd-boot-v2'
V2_FILES = ('marble_init.bin', 'FUJIMOD.BIN')
SCHEMA_AUTO = 'xp5-sd-autostart-fujimod'
# SD boot v2 promises that nothing writes internal flash. The XP5 image build declares no
# persistent writers, so a card takes only the mods and libraries (`lib-<name>`) whose sources
# were reviewed to make no flash write. Review a new one before adding it here.
FLASH_FREE = frozenset((
    'usb-debug', 'lib-event', 'lib-fujimod-page', 'lib-patching', 'lib-patching/xp5',
    'lib-trace-format', 'lib-caches', 'lib-caches/xp5', 'lib-libc', 'lib-menu',
    'lib-menu-shooting', 'lib-menu/edit-shadow', 'lib-menu/xp5-registry', 'lib-menu/xp5-tree',
    'lib-resources', 'lib-resources/xp5-text', 'lib-startup/xp5',
    'lib-usb-debug-setting', 'lib-camera-config', 'lib-camera-config/xp5',
    'lib-usb-debug-menu',
    # The default X-S20 selection, reviewed by its stock imports and selected sources: files go
    # to the SD card drive only, no register access, and no stock flash or configuration write.
    'framing-guideline', 'hide-films', 'lib-boot-files', 'lib-capture-crop', 'lib-capture-formats',
    'lib-cardio', 'lib-cardio-job-engine', 'lib-cardio/camera', 'lib-cardio/pace', 'lib-cardio/xp5',
    'lib-cardio/xp5/file-calls',
    'lib-critical-sections', 'lib-critical-sections/xp5', 'lib-features', 'lib-framing-guides',
    'lib-hidden-set', 'lib-json', 'lib-lifetime', 'lib-log', 'lib-memory', 'lib-memory/xp5',
    'lib-menu/choice-list', 'lib-menu/choices-binding', 'lib-menu/xp5-registry/choices', 'lib-osd-rle',
    # Row counts, lookups and ordered copies over tables its caller passes in: no stock call.
    'lib-menu-row-order',
    # A header only: the types a calculation shares its rows out with, and no stock call. The XP5 sources
    # of lib/halation, which names it, use no crew.
    'lib-row-crew',
    'lib-resources/native-state', 'lib-safe-files', 'lib-screen', 'lib-screen/xp5/outputs',
    'lib-settings', 'lib-settings/camera', 'lib-settings/camera/timer', 'lib-settings/xp5', 'lib-stock-settings',
    'lib-stock-settings/xp5/properties', 'lib-tasks', 'lib-tasks/xp5', 'lib-tasks/xp5/stack', 'lib-timer-clock',
    'lib-timer-clock/xp5', 'lib-visibility',
    'surround-view',
    # The Auto-ISO minimum shutter answers three calls in the exposure's own function; its stock calls
    # are the logarithm and the configuration byte read. It writes one word of its own RAM.
    'auto-min-shutter', 'lib-auto-min-shutter', 'lib-exposure', 'lib-exposure/xp5',
    # XP5 still quality and shooting overlay providers: RAM-only JPEG limits selection, task-scoped
    # group-1 noise gain override, and in-RAM shooting OSD plane painting. No flash or setting writes.
    'jpeg-max', 'noise-reduction', 'lib-development', 'lib-development/xp5',
    'lib-encoder', 'lib-encoder/xp5', 'lib-still-quality', 'lib-screen/xp5', 'lib-osd-linear',
    # Key repeat hands stock's repeat-time setter shorter times in menus and playback.
    'key-repeat', 'lib-key-repeat', 'lib-key-repeat/xp5',
    # The debug gate answers one read and stores nothing; the zebras rewrite the display's register
    # image in RAM.
    'log-zebras', 'xp5-card-debug',
    # The battery page, reviewed the same way: its stock calls are the battery task's own capacity
    # read, the display lock, the system clock, the menu-open test and the draw call.
    'battery-page', 'lib-battery-page', 'lib-power', 'lib-power/xp5', 'lib-stock-screens',
    'lib-stock-screens/xp5',
    # The X-E5 resident SD card loader (tools/sd_boot/xe5_card_loader), reviewed by its stock
    # imports and sources: it opens A:\\FFDB\\XE5MOD.BIN for reading, reads it into RAM and
    # changes hook words in RAM. The bundle it loads is not part of the build this list checks.
    'xe5-card-loader', 'lib-checksum', 'lib-xe5-card-bundle', 'lib-memory/xp5/load-window',
    # The shooting-overlay publication under it: header checks and edits of the stock overlay
    # plane in RAM, then the stock plane install.
    'lib-osd-linear', 'lib-screen/xp5',
    # The Focal menu tree under the FUJIMOD page. Reviewed by their sources and the stock routines
    # an X-S20 usb-debug build calls through them (menu cursor, rebuild, event and message sends,
    # the draw of a widget, setting value maps and reads): none of these libraries names a flash,
    # NOR or configuration writer. The one configuration write of that build, 0xf7, is
    # lib-camera-config's, whose camera/ram-only part never saves it.
    'lib-camera-config/camera/ram-only', 'lib-elapsed', 'lib-menu-kind', 'lib-menu-tree/xp5',
    'lib-actions', 'lib-actions/still-effect-modes', 'lib-menu-projection/xp5', 'lib-menu-tree',
    'lib-stack-budget', 'lib-stock-menu',
    # lib-menu/xp5-tree's row counting and ordering, moved to a library of its own: it copies rows between
    # buffers its caller hands it and calls no stock routine.
    'lib-menu-row-order',
    # What the default X-S20 selection gained with the mod runtime. Reviewed by their sources and
    # stock calls: the stock storage task's whole-file requests carry cardio's paths on stock's
    # current drive, as lib-cardio does; the graphics pool, tasks, ThreadX timers and the power
    # off entry hook only touch RAM; shape state and custom aspect ratios apply stock settings
    # in RAM and keep their own in SETTINGS.JSN.
    'lib-capture-formats/custom', 'lib-cardio/xp5/stock-requests', 'lib-cardio/xp5/folder-calls',
    'lib-memory/xp5/graphics-pool',
    'lib-power/xp5/off', 'lib-shape-state', 'lib-stock-task', 'lib-timer-clock/xp5/threadx',
    # Optional X-S20 mods. film-lut reads LUTs from the SD card and writes 3D tables into section 4,
    # which the SD card start loaded into RAM, after remapping
    # those RAM pages writable. False Color, log zebras and the Q-tile projection draw into or read
    # RAM buffers and keep their settings in SETTINGS.JSN. boot-setup is not listed: it carries
    # the internal storage writer of FUJIMOD SET-UP.
    'film-lut', 'lib-camera-state', 'lib-camera-state/xp5', 'lib-cube-table', 'lib-film-table-slots',
    'lib-film-table-slots/xp5', 'lib-lut-slots',
    'false-color', 'false-color-setting', 'lib-caches', 'lib-caches/xp5', 'lib-false-color-codec',
    'lib-false-color-state', 'lib-movie-preview-locations', 'lib-spare-memory',
    'log-zebras', 'menu-xe5-projection-q', 'lib-q-tiles-settings',
    # The per-body settings and film parts: the stock idle statuses, the settings preparation and
    # the save at power off, all through lib-cardio; stock menu value reads, row descriptors, choice availability and the
    # visible-row rebuild for HIDE FILMS. None names a flash or configuration writer.
    'lib-settings/xp5/located', 'lib-settings/xp5/power-off', 'lib-stock-settings/xp5', 'lib-stock-settings/xp5/film-rows',
    'lib-stock-settings/xp5/no-film-picker',
    # What the film list, the framing guides and the surround view select through their services.
    # Reviewed by their stock imports: the still JPEG's profile, encode and Exif calls, the cache
    # and mapping calls on its RAM plane, heap blocks and the shooting overlay's draw. The film
    # registry, the looks and the geometry call nothing of stock's.
    'lib-color', 'lib-encoder', 'lib-encoder/xp5', 'lib-film-border', 'lib-film-border/print',
    'lib-film-engine', 'lib-film-engine/xp5', 'lib-film-lists', 'lib-film-negative', 'lib-films',
    'lib-framing', 'lib-guide-choice', 'lib-halation', 'lib-look-order', 'lib-matte/inset',
    'lib-picture-shape', 'lib-picture-shape/xp5', 'lib-picture-shape/xp5/aspect',
    'lib-picture-shape/xp5/plane', 'lib-rect', 'lib-still-passes', 'lib-still-passes/xp5',
    'lib-still-quality', 'lib-stock-display', 'lib-stock-display/xp5',
    'lib-stock-display/xp5/chain',
    # lib-halation's interface for sharing rows between processors: one header with two structures and an
    # inline call through a pointer its caller hands it. No source file, no stock call, no store.
    'lib-row-crew',
    # The RAM-only debug gate: its config_read_byte override maps the key and reads stock's
    # configuration copy, answering 1 for 0xf7; the status lamp library (debug builds only)
    # writes GPIO registers.
    'xp5-card-debug', 'lib-xp5-debug-gate', 'lib-marble-status-lamp',
    # Target fields only (log-zebras' display layout): no code, so no store.
    'lib-zebra-locations',
    # The focal length reads one word of the recorder's record and draws.
    'focal-length', 'lib-focal-length', 'lib-lens', 'lib-lens-link', 'lib-lens-observation',
    'lib-lens/xp5',
    # The buffer count reads two recorder counters, four values in use and three settings, and draws.
    'buffer-count', 'lib-buffer-count', 'lib-capture-sequence', 'lib-capture-sequence/xp5',
    # Silent mode answers two setting reads, then runs the input refreshes and the recorder request
    # stock runs after a change, without the step that can save settings (0x0164dddc).
    'silent-mode', 'lib-silent-mode', 'lib-quiet-shooting', 'lib-quiet-shooting/xp5',
    # The SD autostart gate payload (tools/sd_boot/tests/xp5-autostart-probe): counters only.
    'xp5-autostart-probe',
    # Its build for a staged bundle (tools/sd_boot/xe5_card_loader_staged), reviewed the same way:
    # the same stock imports; the added libraries read the staged copy in DRAM, clear one word of
    # it and write the loader's status words to RAM.
    'xe5-card-loader-staged', 'lib-xp5-staged-file', 'lib-xe5-staged-bundle',
    'lib-memory/xp5/staged-bundle',
))
# What a build with the library of the left column asks the SD boot v2 loader to stage: the mod
# target's address and capacity fields and the file's path on the SD card. The settings file is
# staged for a later reader; nothing reads that copy yet.
STAGED = {
    'memory/xp5/staged-bundle': (
        ('sd_boot_staged_bundle', 'sd_boot_staged_bundle_bytes', 'FFDB/XE5MOD.BIN'),
        ('sd_boot_staged_settings', 'sd_boot_staged_settings_bytes', 'FUJIMOD/SETTINGS.JSN'),
    ),
}


def read_build(directory, firmware_id):
    """The checked AArch64 image manifest and its region files, by address."""
    directory = Path(directory)
    payload = (directory / 'manifest.json').read_bytes()
    manifest = json.loads(payload)
    entry = registry.load(firmware_id)
    if manifest.get('target') != firmware_id or manifest.get('firmware_sha256') != entry['source']['sha256']:
        raise ValueError('Mod manifest identifies a different firmware')
    if manifest.get('mode') != 'image' or manifest.get('arch') != 'aarch64':
        raise ValueError('XP5 SD composition requires an AArch64 image mod build')
    regions = []
    for region in manifest.get('regions', []):
        path = (directory / region['file']).resolve()
        if not path.is_relative_to(directory.resolve()):
            raise ValueError('Mod artifact escapes its build directory')
        data = path.read_bytes()
        if len(data) != region['size'] or sha(data) != region['sha256']:
            raise ValueError('Mod artifact hash differs: ' + region['file'])
        regions.append((int(region['address'], 16), region['file'], data))
    for word in manifest.get('words', []):
        # Overlay banks replace the arena's bytes after boot, so a preloaded word there
        # does not persist.
        if word.get('phase') == 'overlays':
            raise ValueError(f'{word["mod"]}: hook {word["name"]} patches an overlay bank')
    return manifest, sha(payload), regions


def write_overlay(directory, manifest, regions):
    """Write the Rust RAM overlay description and its region files into `directory`."""
    rows = []
    for address, name, data in regions:
        (directory / name).write_bytes(data)
        rows.append(dict(name='FujiMod ' + name, address=address, size=len(data), file=name, sha256=sha(data)))
    edits = [dict(address=int(word['address'], 16), old=int(word['old'], 16), new=int(word['new'], 16),
                  what=f'{word["mod"]} {word["name"]}')
             for word in manifest.get('words', []) if not word.get('deferred')]
    path = directory / 'ram-overlay.json'
    path.write_text(json.dumps(dict(regions=rows, edits=edits), indent=2) + '\n')
    return path


def startup(firmware_id):
    """The startup command the recipe supports without unit storage, and the update's name.

    A recipe whose setup is card-resident starts with the installed flash attached; the
    others copy their whole setup from the card. The Rust builder refuses missing bindings."""
    from fujimod import recovery
    recipe = recovery.recipe(firmware_id)
    if recipe.get('generation') != 'xp5':
        raise ValueError(f'{firmware_id}: XP5 SD composition requires an XP5 recipe')
    card_boot = (recipe.get('xp5') or {}).get('card_boot')
    return ('sd-boot-v1-ram-startup' if card_boot else 'sd-boot-v1-startup'), recipe['update_filename']


def build_sd_card_tool():
    subprocess.run(['cargo', 'build', '--manifest-path', str(ROOT / 'fujimod/Cargo.toml'),
                    '-p', 'fujimod-recovery', '--bin', 'fujimod-sd-card'], check=True)


def check_flash_free(manifest):
    """Refuse an image build holding a mod or library not reviewed as writing no flash."""
    owners = [row['name'] for row in manifest['mods']] + ['lib-' + row['name'] for row in manifest['libs']]
    unreviewed = sorted(set(owners) - FLASH_FREE)
    if unreviewed:
        raise ValueError('SD boot v2 writes no internal flash; not reviewed as writing none: '
                         + ', '.join(unreviewed))


def mods_record(manifest, manifest_sha256, firmware_id):
    return dict(manifest_sha256=manifest_sha256, target=firmware_id,
                selection=[item['name'] for item in manifest['mods']],
                availability=manifest['availability'],
                regions=manifest['regions'], words=manifest['words'],
                immutable=manifest['immutable'],
                # The build's data objects, which a host can watch while it runs.
                variables=[dict(name=row['name'], mod=row['mod'], address=row['address'],
                                size=row['size']) for row in manifest['symbols']
                           if row['type'] == 'STT_OBJECT'])


def staged_files(manifest, firmware_id):
    """(address, capacity, path) of the files the build's libraries want staged."""
    rows = [row for library in manifest['libs'] for row in STAGED.get(library['name'], ())]
    if not rows:
        return []
    target = json.loads((ROOT / 'decomp/mods/targets' / f'{firmware_id}.json').read_text())
    return [(int(target[address], 0), int(target[capacity], 0), path)
            for address, capacity, path in rows]


def os_sections(facts):
    """The ids of the OS section, which the stub patches, and of the late application section,
    whose words lib/startup/xp5 applies. The document's `section4` fields hold the located OS
    section whatever its id (4 on the first reset-stage shape, 6 on the second); the application
    section is the next id (5, 7), the one `flashloader_action0` loads."""
    address = facts['section4']['load_address']
    ids = [row['id'] for row in facts['sections'] if row['address'] == address and row['id'].isdigit()]
    if len(ids) != 1:
        raise ValueError('the facts do not name one OS section')
    return ids[0], str(int(ids[0]) + 1)


def plan_v2(facts, manifest, regions):
    """The resident image, its address and the OS section words of FUJIMOD.BIN."""
    window = facts['resident_region']
    first, end = window['address'], window['address'] + window['size']
    image = bytearray()
    used = []
    for address, name, data in sorted(regions):
        if address < first or address + len(data) > end:
            raise ValueError(f'{name} at {address:#x} lies outside the resident region')
        if any(address < other_end and other < address + len(data) for other, other_end in used):
            raise ValueError(f'{name} overlaps another region')
        used.append((address, address + len(data)))
        offset = address - first
        image.extend(bytes(max(0, offset + len(data) - len(image))))
        image[offset:offset + len(data)] = data
    sections = {row['id']: (row['address'], row['address'] + row['size']) for row in facts['sections']}
    os_id, late_id = os_sections(facts)
    words = []
    for word in manifest.get('words', []):
        address = int(word['address'], 16)
        inside = [ident for ident, (start, stop) in sections.items() if start <= address <= stop - 4]
        hook = f'{word["mod"]}: hook {word["name"]} at {address:#x}'
        if word.get('deferred'):
            if late_id not in inside:
                raise ValueError(f'{hook} is deferred but not in section {late_id}')
        elif os_id in inside:
            words.append((address, int(word['old'], 16), int(word['new'], 16)))
        else:
            where = f'section {", ".join(inside)}' if inside else 'no section'
            raise ValueError(f'{hook} is in {where}; SD boot v2 patches section {os_id} and '
                             f'defers section {late_id} words to lib/startup/xp5')
    # The loader puts the patch list at the top of the resident region.
    list_at = (end - 16 - 12 * len(words)) & ~15
    if first + (len(image) + 3 & ~3) > list_at:
        raise ValueError('the resident image and the patch list do not fit the resident region')
    return first, bytes(image), words


def card_bundle(directory, firmware_id):
    """The SD card bundle of the runtime build `directory` and its record for the card manifest.

    The bundle is the body's own file on the SD card: the resident loader in FUJIMOD.BIN reads it
    after the firmware started. `FLASH_FREE` does not cover its mods (they keep their own review)."""
    from tools.sd_boot import xe5_mod_bundle
    directory = Path(directory)
    payload = (directory / 'manifest.json').read_bytes()
    manifest = json.loads(payload)
    entry = registry.load(firmware_id)
    if (not xe5_mod_bundle.delivers(firmware_id) or manifest.get('target') != firmware_id
            or manifest.get('firmware_sha256') != entry['source']['sha256']
            or manifest.get('mode') != 'runtime' or manifest.get('arch') != 'aarch64'):
        raise ValueError(f'{firmware_id}: an SD card bundle needs an AArch64 runtime build of a body '
                         'with a load window')
    data = xe5_mod_bundle.pack(directory)
    return data, dict(path=xe5_mod_bundle.CARD_PATH, bytes=len(data), sha256=sha(data),
                      manifest_sha256=sha(payload), target=firmware_id,
                      selection=[item['name'] for item in manifest['mods']],
                      availability=manifest['availability'], regions=manifest['regions'],
                      words=manifest['words'])


def compose_v2(firmware_id, mods, output, *, lamp=False, bundle=None):
    """Write marble_init.bin, FUJIMOD.BIN and manifest.json for `mods` into the new `output`.

    With `mods` None the card patches nothing: no resident image and an empty word list.
    With `bundle`, a runtime build directory, `mods` is the resident SD card loader and the
    bundle packed from that build joins the card at its path (`xe5_mod_bundle.CARD_PATH`)."""
    output = Path(output)
    facts = sd_boot_v2.load(firmware_id)
    stage, staged = b'', []
    if bundle is not None:
        if mods is None:
            raise ValueError('an SD card bundle needs the resident loader that installs it')
        bundle_data, bundle_record = card_bundle(bundle, firmware_id)
    if mods is None:
        address, image, words = facts['resident_region']['address'], b'', []
        built_mods = dict(selection=[], regions=[], words=[], immutable=[], variables=[])
    else:
        manifest, manifest_sha256, regions = read_build(mods, firmware_id)
        check_flash_free(manifest)
        address, image, words = plan_v2(facts, manifest, regions)
        built_mods = mods_record(manifest, manifest_sha256, firmware_id)
        staged = staged_files(manifest, firmware_id)
        if staged:
            window = facts['resident_region']
            stage = xp5_sd_boot_v2_loader.stage_table(
                facts, staged, window=(window['address'], window['size']))
    if output.exists():
        raise FileExistsError(f'output already exists: {output}')
    build_sd_card_tool()
    output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix='.sd-boot-v2-', dir=output.parent) as temporary:
        built = Path(temporary) / 'loader'
        run = subprocess.run([str(SD_CARD_TOOL), 'sd-boot-v2', firmware_id, str(built)],
                             capture_output=True, text=True)
        if run.returncode:
            raise ValueError(f'{firmware_id}: SD boot v2 packaging failed: {run.stderr.strip()}')
        if [path.name for path in built.iterdir()] != ['marble_init.bin']:
            raise ValueError('SD boot v2 packaging produced unexpected files')
        files = {'marble_init.bin': (built / 'marble_init.bin').read_bytes(),
                 'FUJIMOD.BIN': xp5_sd_boot_v2_loader.payload(facts, address, image, words,
                                                              lamp=lamp, stage=stage)}
    output.mkdir()
    for name, data in files.items():
        (output / name).write_bytes(data)
    record = dict(schema=SCHEMA_V2, firmware=firmware_id, firmware_sha256=facts['update_sha256'],
                  card=dict(mode=V2_MODE, status='candidate', internal_storage_paths='stock',
                            status_lamp=lamp,
                            staged=[dict(path=path, address=hex(at), capacity=capacity)
                                    for at, capacity, path in staged]),
                  files={name: dict(bytes=len(data), sha256=sha(data)) for name, data in files.items()},
                  mods=built_mods)
    if bundle is not None:
        path = output / bundle_record['path']
        path.parent.mkdir(parents=True)
        path.write_bytes(bundle_data)
        record['bundle'] = bundle_record
    (output / 'manifest.json').write_text(json.dumps(record, indent=2) + '\n')
    return record


def compose_auto(firmware_id, mods, output):
    """Write FFAUTO.BIN and manifest.json for the image build `mods` into the new `output`."""
    output = Path(output)
    facts = sd_boot_v2.load(firmware_id)
    autostart = xp5_sd_autostart.load_facts(firmware_id)
    stage2 = autostart['stage2']
    if stage2.get('mode') != 'direct':
        # A later install would come after lib/startup/xp5's own hooks had to run.
        raise ValueError(f'{firmware_id}: FujiMod needs SD autostart facts that install at the '
                         'section 4 decode (stage2.mode "direct")')
    manifest, manifest_sha256, regions = read_build(mods, firmware_id)
    check_flash_free(manifest)
    address, image, words = plan_v2(facts, manifest, regions)
    low, high = (xp5_sd_autostart.num(stage2[key]) for key in ('patch_min', 'patch_max'))
    first, end = (xp5_sd_autostart.num(autostart['region'][key]) for key in ('min', 'max'))
    if not (first <= address and address + len(image) <= end):
        raise ValueError(f'{firmware_id}: the resident image lies outside the autostart region')
    if any(not low <= word[0] <= high - 4 for word in words):
        raise ValueError(f'{firmware_id}: a word lies outside the autostart patch range')
    payload = xp5_sd_autostart.encode_auto_payload(firmware_id, address, image, words)
    if output.exists():
        raise FileExistsError(f'output already exists: {output}')
    output.mkdir(parents=True)
    (output / 'FFAUTO.BIN').write_bytes(payload)
    record = dict(schema=SCHEMA_AUTO, firmware=firmware_id, firmware_sha256=facts['update_sha256'],
                  files={'FFAUTO.BIN': dict(bytes=len(payload), sha256=sha(payload))},
                  mods=mods_record(manifest, manifest_sha256, firmware_id))
    (output / 'manifest.json').write_text(json.dumps(record, indent=2) + '\n')
    return record


def compose(firmware_id, mods, output):
    """Write marble_init.bin, ffboot.bin and manifest.json for `mods` into the new `output`."""
    output = Path(output)
    manifest, manifest_sha256, regions = read_build(mods, firmware_id)
    command, update_filename = startup(firmware_id)
    entry = registry.load(firmware_id)
    if output.exists():
        raise FileExistsError(f'output already exists: {output}')
    build_sd_card_tool()
    output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix='.ram-overlay-', dir=output.parent) as temporary:
        overlay = write_overlay(Path(temporary), manifest, regions)
        built = Path(temporary) / 'startup'
        run = subprocess.run([str(SD_CARD_TOOL), command, firmware_id, str(registry.source_path(entry)),
                              str(built), '--ram-overlay', str(overlay)], capture_output=True, text=True)
        if run.returncode:
            raise ValueError(f'{firmware_id}: XP5 startup refused the mod build: {run.stderr.strip()}')
        # The unchanged update is an independent updater input, not a boot file.
        files = {path.name: path.read_bytes() for path in sorted(built.iterdir())
                 if path.name != update_filename}
        if set(files) != {'marble_init.bin', 'ffboot.bin'}:
            raise ValueError('XP5 startup produced unexpected files: ' + ', '.join(sorted(files)))
        output.mkdir()
        for name, data in files.items():
            (output / name).write_bytes(data)
    record = dict(schema=SCHEMA, firmware=firmware_id, firmware_sha256=entry['source']['sha256'],
                  card=dict(mode='sd-boot-v1-dual-boot', startup=command, status='candidate',
                            internal_storage_paths='stock', rom_contract_verified=False),
                  files={name: dict(bytes=len(data), sha256=sha(data)) for name, data in files.items()},
                  mods=mods_record(manifest, manifest_sha256, firmware_id))
    (output / 'manifest.json').write_text(json.dumps(record, indent=2) + '\n')
    return record


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    parser.add_argument('firmware')
    source = parser.add_mutually_exclusive_group(required=True)
    source.add_argument('--mods', type=Path)
    source.add_argument('--no-mods', action='store_true',
                        help='SD boot v2: no resident image and an empty word list')
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--v2', action='store_true',
                        help='SD boot v2: run the installed firmware and patch it in RAM')
    parser.add_argument('--autostart', action='store_true',
                        help='FFAUTO.BIN for the SD autostart stub')
    parser.add_argument('--lamp', action='store_true',
                        help='SD boot v2: the stub shows its result on the status lamp')
    parser.add_argument('--card-bundle', type=Path,
                        help='SD boot v2: a runtime build to pack as the SD card bundle that the '
                             'resident loader given as --mods installs')
    args = parser.parse_args(argv)
    if (args.lamp or args.no_mods or args.card_bundle) and not args.v2:
        parser.error('--lamp, --no-mods and --card-bundle need --v2')
    if args.autostart and (args.v2 or args.no_mods):
        parser.error('--autostart takes --mods only')
    try:
        record = (compose_auto(args.firmware, args.mods, args.output) if args.autostart
                  else compose_v2(args.firmware, args.mods, args.output, lamp=args.lamp,
                                  bundle=args.card_bundle) if args.v2
                  else compose(args.firmware, args.mods, args.output))
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        parser.exit(1, f'{error}\n')
    print(json.dumps({key: record[key] for key in ('firmware', 'card', 'files') if key in record}, indent=2))


if __name__ == '__main__':
    main()
