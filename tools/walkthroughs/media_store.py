"""One transactional frontier for every passing walkthrough video."""
from tools.walkthroughs.card_json import card_json
from contextlib import contextmanager
from functools import lru_cache
import fcntl
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

from tools.workspace.apfs import clone_file

ROOT_ENV = 'FUJIMOD_WALKTHROUGH_MEDIA_ROOT'


def shared_root():
    """The main checkout, which holds media/ for every checkout of this repository."""
    here = Path(__file__).resolve().parents[2]
    common = subprocess.check_output(['git', 'rev-parse', '--path-format=absolute', '--git-common-dir'],
                                     cwd=here, text=True).strip()
    return Path(common).parent


def non_integration(recordings):
    """Passing recordings that are not eligible for website publication."""
    names = set()
    for recording in recordings:
        recording = Path(recording)
        path = recording/'guide.json'
        try:
            report = card_json(path.read_text())
        except (OSError, ValueError):
            continue
        if report.get('passed') is not True or report.get('mode') == 'integration':
            continue
        identity = report.get('identity')
        name = identity.get('walkthrough') if isinstance(identity, dict) else None
        names.add(name if isinstance(name, str) and name else str(recording))
    return sorted(names)


def recording_heroes(inventory):
    """Read the authored hero targets from the recording image's guide list."""
    from .__main__ import compiled, components, walkthroughs
    manifest = inventory.manifest
    return {name: item.hero for name, item in walkthroughs(
        components(manifest), target=manifest['target'], built=compiled(manifest),
        build=inventory.build, manifest=manifest)}


def observed_heroes(report, hero_targets, items):
    """Resolve the recorded hero targets against the guide and linked items."""
    from . import docs
    name = report['identity']['walkthrough']
    if name not in hero_targets:
        raise ValueError('Walkthrough is not offered by the recording build: '+name)
    targets = [docs.hero_target(target) for target in hero_targets[name]]
    observed = report.get('hero')
    if not isinstance(observed, list) or len(observed) != len(targets):
        raise ValueError('Recorded hero assignments differ from the recording guide: '+name)
    resolved = {}
    for (ref, option), actual in zip(targets, observed):
        if (not isinstance(actual, dict) or actual.get('option') != option
                or not isinstance(actual.get('menu'), str) or not actual['menu']):
            raise ValueError('Recorded hero assignments differ from the recording guide: '+name)
        if ref[0] == 'mod' and ref[1] in items and 'stock_node' not in items[ref[1]]:
            if actual['menu'] != items[ref[1]]['identity']:
                raise ValueError('Recorded hero identity differs from the recording inventory: '+name)
        if ref in resolved and resolved[ref] != actual['menu']:
            raise ValueError('Recorded hero identities disagree: '+name)
        resolved[ref] = actual['menu']
    return resolved


def catalog_declarations(inventory):
    """Discover authored cards and guide targets once per worker inventory."""
    from . import docs
    from .__main__ import ROOT, components
    manifest = inventory.manifest
    menus = docs.menu_facts(inventory)
    documents = docs.body_documents(docs.read(components(manifest), root=ROOT/'decomp/mods'),
                                    menus, manifest['target'])
    _, cards = docs.check(documents, menus, target=manifest['target'])
    heroes = recording_heroes(inventory)
    docs.check_heroes(cards, {name: targets for name, targets in heroes.items() if targets},
                      complete=False)
    return cards, heroes


def catalog(inventory, report, declarations):
    """Resolve each passing guide against the declarations for its image."""
    from . import docs
    cards, heroes = declarations
    resolved = observed_heroes(report, heroes, {item['name']: item for item in inventory.items.values()})
    from .reels import assignments
    return dict(reels=assignments() if inventory.manifest['target'] == 'x70-110' else {},
                cards={docs.label_key(card['ref']): dict(
        card, missing_hero_options=sorted(set(card['option_heroes']) - set(card['choices'])),
        id=card['id'] or (resolved[card['ref']].rsplit('/', 1)[-1]
                               if card['ref'] in resolved else None)) for card in cards})


def validate_recording(recording, report, inventory):
    """Check the integration evidence against the inventory used for recording."""
    from .__main__ import validated_reports
    name = report['identity']['walkthrough']
    if [guide for guide, result in validated_reports(
            recording, inventory, lambda guide: guide == name, video=True) if result is not None] != [name]:
        raise ValueError('Incomplete integration video evidence: '+name)


def recording_catalog(recording, report, inventory, declarations=None):
    validate_recording(recording, report, inventory)
    return catalog(inventory, report, declarations if declarations is not None else catalog_declarations(inventory))


def writable(path, enabled):
    for root, dirs, files in os.walk(path):
        for name in [root, *(os.path.join(root, f) for f in files)]:
            if not os.path.islink(name):
                mode = os.lstat(name).st_mode
                os.chmod(name, mode | 0o200 if enabled else mode & ~0o222)


class MediaStore:
    def __init__(self, root=None):
        root = Path(root or os.environ.get(ROOT_ENV) or shared_root())
        self.media = root/'media'
        self.frontier = self.media/'frontier'
        self.builds = self.media/'builds'
        self.current = self.media/'current'

    @contextmanager
    def locked(self):
        self.media.mkdir(parents=True, exist_ok=True)
        with (self.media/'.lock').open('a') as lock:
            fcntl.flock(lock, fcntl.LOCK_EX)
            yield

    def promoted(self):
        return sorted(self.builds.iterdir()) if self.builds.is_dir() else []

    def start(self):
        """Called under the store lock; never expose a half-cloned frontier."""
        if self.frontier.exists():
            return
        stage = Path(tempfile.mkdtemp(prefix='.frontier-', dir=self.media))
        try:
            if builds := self.promoted():
                stage.rmdir()
                clone_options = ['-c'] if sys.platform == 'darwin' else ['--reflink=auto', '--preserve=links']
                subprocess.run(['cp', *clone_options, '-R', str(builds[-1]), str(stage)], check=True)
                writable(stage, True)
            (stage/'recordings').mkdir(exist_ok=True)
            (stage/'site').mkdir(exist_ok=True)
            stage.rename(self.frontier)
        finally:
            if stage.exists():
                writable(stage, True)
                shutil.rmtree(stage)

    def ingest(self, recording, data=None, *, inventory=None, key=None, require_focalized_menu=False, declarations=None, prepared_hero=None):
        """Install a pass and replace only its cards; failure keeps the last pass."""
        recording = Path(recording).resolve()
        report = card_json((recording/'guide.json').read_text())
        if report.get('passed') is not True or report.get('media') != 'video':
            return False
        name = report['identity']['walkthrough']
        if not name or any(part in ('', '.', '..') for part in name.split('/')):
            raise ValueError('Invalid walkthrough identity: '+name)
        if report.get('mode') != 'integration':
            raise ValueError('Website media requires integration walkthroughs: '+name)
        from .media_receipt import require_receipt
        from .reels import assignments
        reels = assignments()
        reel = next((key for key, walkthrough in reels.items() if walkthrough == name), None)
        for field in ('video', 'video_clean'):
            path = recording/report[field]
            if not path.resolve().is_relative_to(recording) or not path.is_file():
                raise ValueError('Incomplete walkthrough video: '+str(path))
        incremental = data is None
        if incremental:
            if inventory is None:
                raise ValueError('Automatic media publication requires the recording inventory')
            data = recording_catalog(recording, report, inventory, declarations)
            if key is None:
                key = recording_key(inventory.build)
        if prepared_hero is not None:
            validate_recording(recording, report, inventory)
            observed_heroes(report, {name: prepared_hero},
                            {item['name']: item for item in inventory.items.values()})
            observed = {(hero['menu'], hero['option']) for hero in report['hero']}
            assigned = {(identity, label) for identity, card in data['cards'].items()
                        for label, owner in [(None, card.get('hero')), *card.get('option_heroes', {}).items()]
                        if owner == name}
            if observed != assigned:
                raise ValueError('Recorded hero assignments differ from the prepared catalog: '+name)
        self.media.mkdir(parents=True, exist_ok=True)
        stage = Path(tempfile.mkdtemp(prefix='.recording-', dir=self.media))
        try:
            guide = stage/'recordings'/name
            shutil.copytree(recording, guide,
                            copy_function=clone_file if sys.platform == 'darwin' else shutil.copy2,
                            ignore=shutil.ignore_patterns('.inputs', '.history'))
            require_receipt(report, guide, required=require_focalized_menu or reel is not None)
            writable(guide, True)
            if key is not None:
                (guide/'site-key').write_text(key)
            selected = dict(cards={identity: dict(card, hero=name) for identity, card in data['cards'].items()
                                   if card.get('hero') == name
                                   or any(owner == name and (not incremental or label in card['choices'])
                                          for label, owner in card.get('option_heroes', {}).items())})
            if reel is not None:
                selected['reels'] = {reel: name}
            fresh, _ = render(selected, stage/'recordings', stage/'site',
                              validated_reports={name: report}, link_videos=True,
                              camera_photos=self.camera_photos)
            with self.locked():
                self.start()
                site = self.frontier/'site'
                manifest_path = site/'media.json'
                manifest = card_json(manifest_path.read_text()) if manifest_path.exists() else dict(schema=1, cards={})
                if key is not None and selected['cards'] and manifest.get('source_key') != key:
                    # Keep old recordings and assets, but never count a different
                    # candidate or recording source as this catalog's evidence.
                    # A prerequisite recording has no card to replace, so its
                    # newer key must not erase the hero cards already published.
                    manifest = dict(schema=1, cards={}, reels=manifest.get('reels', {}), source_key=key)
                    if incremental:
                        manifest['catalog_cards'] = {}
                manifest['cards'].update(fresh['cards'])
                if reel is not None:
                    manifest.setdefault('reels', {}).update(fresh['reels'])
                if incremental:
                    covered = manifest.setdefault('catalog_cards', {})
                    covered.update({identity: card['id'] for identity, card in selected['cards'].items()
                                    if card['id'] in fresh['cards']})
                manifest.pop('guides', None)
                for asset in (stage/'site').iterdir():
                    if asset.name != 'media.json' and not (site/asset.name).exists():
                        asset.rename(site/asset.name)
                missing = sorted(card.get('hero') or identity for identity, card in data['cards'].items()
                                 if not card.get('hero') or card.get('missing_hero_options') or
                                 (manifest.get('catalog_cards', {}).get(identity) not in manifest['cards']
                                  if incremental else
                                  (card['id'] or identity.rsplit('/', 1)[1]) not in manifest['cards']))
                missing.extend(walkthrough for reel_id, walkthrough in data.get('reels', {}).items()
                               if reel_id not in manifest.get('reels', {}))
                target = self.frontier/'recordings'/name
                target.parent.mkdir(parents=True, exist_ok=True)
                if target.exists():
                    target.rename(stage/'previous')
                guide.rename(target)
                self.write_json(self.frontier/'missing.json', missing)
                self.write_json(manifest_path, manifest)
        finally:
            shutil.rmtree(stage)
        print(f'Media frontier: {name}', flush=True)
        return True

    def camera_photos(self, card):
        """The photographs developed on the camera for a website card, by scene."""
        directory = self.media/'camera-photos'/card
        path = directory/'photos.json'
        if not path.is_file():
            return []
        return [dict(photo, path=directory/photo['file']) for photo in card_json(path.read_text())]

    def add_camera_photos(self, card, scenes):
        """Keep photographs developed on the camera for a website card and show
        them on its frontier card. scenes maps each scene to a directory whose
        photos.json lists its photographs in order ({"label", "file"})."""
        stage = Path(tempfile.mkdtemp(prefix='.camera-photos-', dir=self.media))
        try:
            photos = []
            for scene, directory in scenes.items():
                directory = Path(directory)
                for photo in card_json((directory/'photos.json').read_text()):
                    data = (directory/photo['file']).read_bytes()
                    name = hashlib.sha256(data).hexdigest()[:24]+'.jpg'
                    if not (stage/name).exists():
                        (stage/name).write_bytes(data)
                    photos.append(dict(scene=scene, label=photo['label'], file=name))
            (stage/'photos.json').write_text(json.dumps(photos, indent=1, ensure_ascii=False)+'\n')
            with self.locked():
                target = self.media/'camera-photos'/card
                target.parent.mkdir(parents=True, exist_ok=True)
                if target.exists():
                    shutil.rmtree(target)
                stage.rename(target)
                self.start()
                manifest_path = self.frontier/'site'/'media.json'
                manifest = card_json(manifest_path.read_text()) if manifest_path.is_file() else None
                if manifest is not None and card in manifest['cards']:
                    entry = manifest['cards'][card]
                    entry['photos'] = [photo for photo in entry.get('photos', ()) if 'scene' not in photo] + [
                        photo_entry(photo['path'].read_bytes(), photo['label'], self.frontier/'site', photo['scene'])
                        for photo in self.camera_photos(card)]
                    self.write_json(manifest_path, manifest)
                    print(f'Media frontier: {card} camera photographs', flush=True)
        finally:
            if stage.exists():
                shutil.rmtree(stage)

    @staticmethod
    def write_json(path, value):
        temporary = path.with_name('.'+path.name+'.tmp')
        temporary.write_text(json.dumps(value, separators=(',', ':'), ensure_ascii=False)+'\n')
        temporary.replace(path)


@lru_cache(maxsize=16)
def artifact_digest(path, stat):
    with path.open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').digest()


def recording_key(mods):
    """Bind hero reuse to the checkout revisions and the built engine and image."""
    import fujimod._native as native
    digest = hashlib.sha256(b'native-recording:scene:4\0')
    root = Path(__file__).resolve().parents[2]
    for repo in (root, root/'fujimod'):
        digest.update(subprocess.check_output(['git', 'rev-parse', 'HEAD'], cwd=repo))
    # The manifest already identifies the installed payload and menu inventory.
    for path in (Path(native.__file__), mods/'manifest.json'):
        info = path.stat()
        digest.update(artifact_digest(path, (info.st_ino, info.st_size, info.st_mtime_ns,
                                             info.st_ctime_ns)))
    return digest.hexdigest()


@lru_cache(maxsize=1)
def _worker_declarations(inventory, source_key):
    """An active recording worker shares declarations for one source revision."""
    return catalog_declarations(inventory)


def publish(recording, inventory, *, site_catalog=None, hero=()):
    """The runner's single publication hook."""
    key = recording_key(inventory.build)
    if site_catalog is not None:
        return MediaStore().ingest(recording, site_catalog, inventory=inventory, key=key,
                                   require_focalized_menu=True, prepared_hero=hero)
    return MediaStore().ingest(recording, inventory=inventory, key=key,
                               declarations=_worker_declarations(inventory, key))


# The longest edge of a kept photograph on the website, in pixels.
KEPT_PHOTO_EDGE = 1600


def photo_entry(original, label, out, scene=None):
    """A website photograph: a page-size .webp, and the camera's own JPEG for
    1:1 comparison, content-addressed in out. Photographs of one scene are
    compared side by side."""
    from io import BytesIO
    from PIL import Image

    def stored(data, suffix):
        name = hashlib.sha256(data).hexdigest()[:24] + suffix
        if not (out/name).exists():
            (out/name).write_bytes(data)
        return name

    image = BytesIO()
    with Image.open(BytesIO(original)) as photo:
        width, height = photo.size
        photo = photo.convert('RGB')
        photo.thumbnail((KEPT_PHOTO_EDGE, KEPT_PHOTO_EDGE))
        photo.save(image, 'WEBP', quality=85)
    entry = dict(label=label, image=stored(image.getvalue(), '.webp'),
                 full=stored(original, '.jpg'), width=width, height=height)
    if scene is not None:
        entry['scene'] = scene
    return entry


def render(docs, media_root, out, *, validated_reports=None, link_videos=False, camera_photos=None):
    """Render the website's feature media from hero recordings into out.

    media_root holds walkthrough output (one directory per walkthrough name).
    Files are content-addressed: each card's clean video as .mp4, its marked
    still step (or the middle step) as .webp, each option's range in the
    clip, and the photographs the hero kept, followed by those camera_photos
    (card key -> stored camera photographs) lists, as labeled `photos`
    (photo_entry). Writes
    out/media.json, keyed by website card, for every card with
    a passing hero recording; returns it
    and the sorted heroes (or card keys) that have none. Reels keep their
    edited videos, first held frames, and timed captions in the same manifest."""
    from .docs import MANUAL_DATA, _plain
    from .media_receipt import file_hash
    import hashlib
    import json
    from io import BytesIO
    from pathlib import Path
    from PIL import Image
    media_root, out = Path(media_root), Path(out)
    out.mkdir(parents=True, exist_ok=True)
    validated_reports = {} if validated_reports is None else validated_reports

    def stored(data, suffix):
        name = hashlib.sha256(data).hexdigest()[:24] + suffix
        if not (out/name).exists():
            (out/name).write_bytes(data)
        return name

    def stored_video(path, digest=None):
        name = (digest or file_hash(path))[:24] + '.mp4'
        if not (out/name).exists():
            if link_videos:
                # Staged recordings and assets become part of the same frontier.
                os.link(path, out/name)
            else:
                shutil.copyfile(path, out/name)
        return name

    def read_report(name):
        if name in validated_reports:
            return validated_reports[name]
        return card_json((media_root/name/'guide.json').read_bytes())

    key = {identity: card['id'] or identity.rsplit('/', 1)[1] for identity, card in docs['cards'].items()}
    reels = docs.get('reels', {})
    heroes = {card['hero'] for card in docs['cards'].values() if card.get('hero')} | set(reels.values())
    if quick := non_integration(media_root/name for name in heroes - validated_reports.keys()):
        raise ValueError('Website media requires integration walkthroughs: '+', '.join(quick))
    cards, missing = {}, []
    for identity, card in docs['cards'].items():
        path = media_root/card['hero']/'guide.json' if card.get('hero') else None
        report = read_report(card['hero']) if path and path.is_file() else {}
        if not report.get('passed') or not report.get('steps') or not report.get('video_clean'):
            missing.append(card.get('hero') or key[identity])
            continue
        steps = report['steps']
        number = report.get('still') or steps[len(steps) // 2]['number']
        step = next(s for s in steps if s['number'] == number)
        still = BytesIO()
        Image.open(path.parent/step['screenshot']).convert('RGB').save(still, 'WEBP', quality=85)
        clips = {}
        for s in steps:
            label = _plain(s['title'])
            if label in card['choices'] and label not in clips:
                # The hold, after the step's input took effect.
                start = max(s['video_start'], s['video_end'] - s.get('hold', 0))
                clips[label] = [round(start, 3), round(s['video_end'], 3)]
        field = 'video' if report.get('presentation', {}).get('input_badges') else 'video_clean'
        # The caller has already checked both receipt hashes before staging.
        receipt = report.get('focalized_menu_media') if link_videos else None
        digest = receipt['videos'][field]['sha256'] if receipt is not None else None
        # Photographs the hero kept (photos.keep_photo), then those developed
        # on the camera for this card (MediaStore.add_camera_photos).
        photos = [photo_entry((path.parent/kept['file']).read_bytes(), kept['label'], out)
                  for kept in report.get('kept_photos', ())]
        photos += [photo_entry(photo['path'].read_bytes(), photo['label'], out, photo['scene'])
                   for photo in (camera_photos(key[identity]) if camera_photos else ())]
        cards[key[identity]] = dict(video=stored_video(path.parent/report[field], digest),
                                    still=stored(still.getvalue(), '.webp'), clips=clips)
        if photos:
            cards[key[identity]]['photos'] = photos
    manifest = dict(schema=1, cards=cards)
    if reels:
        from .reels import edit
        manual = card_json(MANUAL_DATA.read_bytes())
        manifest['reels'] = {}
        for reel, name in reels.items():
            directory = media_root/name
            report = read_report(name)
            with tempfile.TemporaryDirectory(prefix='reel-edit-', dir=out) as scratch:
                edited = Path(scratch)/'reel.mp4'
                cues, poster = edit(directory, report, manual, edited)
                video = stored_video(edited)
            still = BytesIO()
            with Image.open(BytesIO(poster)) as image:
                image.convert('RGB').save(still, 'WEBP', quality=85)
            manifest['reels'][reel] = dict(video=video, still=stored(still.getvalue(), '.webp'),
                                           cues=cues)
    (out/'media.json').write_text(json.dumps(manifest, separators=(',', ':'), ensure_ascii=False)+'\n')
    return manifest, sorted(missing)

