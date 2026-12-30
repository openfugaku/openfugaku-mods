"""Observe complete guest-written JPEGs and their native playback consumers."""
from datetime import datetime
from io import BytesIO

from PIL import Image

from tools.emulator.prepare.card import CardBusy, CardFiles, CardUnavailable
from tools.emulator.prepare.card import InvalidFile
from tools.photo_files import camera_files, photo_bytes, photo_sources
from tools.walkthroughs.photo_evidence import PhotoStore
from tools.walkthroughs.input_settings import input_setting


EXIF_IFD, DATE_TIME_ORIGINAL = 0x8769, 0x9003


def capture_time(payload):
    """The camera clock at capture as stock wrote it into this JPEG: EXIF DateTimeOriginal."""
    with Image.open(BytesIO(payload)) as image:
        return datetime.strptime(image.getexif().get_ifd(EXIF_IFD)[DATE_TIME_ORIGINAL], '%Y:%m:%d %H:%M:%S')


class PhotoInventory:
    """Read only photographs that are new or changed since the last poll."""
    def __init__(self, board, store=None, *, include_paired_raw=False):
        self.board = board
        self.store = PhotoStore() if store is None else store
        self.include_paired_raw = include_paired_raw
        self.revision = None
        self.sizes = self.store.sizes()

    def poll(self, *, strict=False):
        media = CardFiles.for_board(self.board)
        state = media.state()
        if not state['present']:
            if strict:
                raise CardUnavailable('Photo inventory requires inserted virtual media')
            return {}
        if state['busy']:
            if strict:
                raise CardBusy('Photo inventory requires a completed SD transaction')
            return {}
        if self.revision != state['revision']:
            self.revision = state['revision']
            try:
                medium = media.medium()
                current = {entry['path']: entry['bytes']
                           for entry in camera_files(medium, include_paired_raw=self.include_paired_raw)}
                for path, size in current.items():
                    if self.sizes.get(path) != size:
                        payload, _ = photo_bytes(medium, path)
                        self.store.accept(path, payload)
                for path in set(self.sizes) - set(current):
                    self.store.discard(path)
                self.sizes = current
            except InvalidFile:
                if strict:
                    raise
                return {}
        return {path: self.store.get(path).metadata for path in self.sizes}


def completed_capture_photos(camera, inventory, previous, expected_count):
    """Read the card only after native REC has finished the shutter workflow."""
    ui = camera.check(camera.session.state_reader(camera.board))['ui']
    if ui['mode'] != camera.catalog.modes['record'] or ui['busy'] or ui['pending']:
        return None
    photos = {path: photo for path, photo in inventory.poll().items() if path not in previous}
    # RAW+JPEG (ccd_raw 2) is one exposure, listed by its JPEG. The X-E2 4.11
    # returns REC to idle with only the RAF written.
    if (any(path.endswith('.RAF') for path in photos)
            and input_setting(camera, 'ccd_raw') == 2):
        return None
    if len(photos) > expected_count:
        raise RuntimeError('Shutter produced more photos than the selected workflow expects')
    return photos if len(photos) == expected_count else None


def saved_photos(board, *, strict=False, store=None):
    media = CardFiles.for_board(board)
    state = media.state()
    if not state['present']:
        if strict:
            raise CardUnavailable('Photo inventory requires inserted virtual media')
        return {}
    if state['busy']:
        if strict:
            raise CardBusy('Photo inventory requires a completed SD transaction')
        return {}
    store = PhotoStore() if store is None else store
    paths = set()
    try:
        medium = media.medium()
        for entry in camera_files(medium):
            path = entry['path']
            paths.add(path)
            if path not in store or store.size(path) != entry['bytes']:
                payload, _ = photo_bytes(medium, path)
                store.accept(path, payload)
    except InvalidFile:
        # An in-progress FAT chain or JPEG is not a completed photograph.
        if strict:
            raise
        return {}
    return {path: store.get(path).metadata for path in paths}


def latest_saved_photo(camera, *, strict=False):
    """Return the latest actual camera file without decoding every SD JPEG.

    The directory listing identifies the newest existing camera filename. If
    this camera session already observed it, reuse its decoded evidence; after
    a checkpoint restore the caller can read just this file by path.
    """
    media = CardFiles.for_board(camera.board)
    state = media.state()
    if not state['present']:
        if strict:
            raise CardUnavailable('Photo inventory requires inserted virtual media')
        return None
    if state['busy']:
        if strict:
            raise CardBusy('Photo inventory requires a completed SD transaction')
        return None
    try:
        entries = camera_files(media.medium())
    except InvalidFile:
        if strict:
            raise
        return None
    if not entries:
        if strict:
            raise InvalidFile('No completed camera photograph is saved on the SD card')
        return None
    path = entries[-1]['path']
    store = camera.photo_store
    if path in store:
        evidence = store.get(path)
        return dict(evidence.metadata, path=path, _payload=evidence.payload)
    return dict(path=path, _payload=None)


def save_latest_jpeg(camera, guide, name):
    """Write the newest card JPEG, byte for byte, to `name` in the guide's output and return its
    path, size and SHA-256, for comparing two runs with tools.walkthroughs.jpeg_identity."""
    return save_jpeg(camera, guide, latest_saved_photo(camera, strict=True)['path'], name)


def save_jpeg(camera, guide, path, name):
    """`save_latest_jpeg` for the card file at `path`."""
    import hashlib
    payload, _ = photo_bytes(CardFiles.for_board(camera.board).medium(), path)
    (guide.output/name).write_bytes(payload)
    return dict(path=path, bytes=len(payload), sha256=hashlib.sha256(payload).hexdigest(), file=name)


def assert_color_photo(camera, photo):
    """Require chroma in this exact card JPEG; OSD/live view cannot satisfy it."""
    import numpy as np
    # The evidence store already fully decoded this JPEG. Use libjpeg's
    # scaled DCT for the color statistic instead of another full raster.
    pixels = np.asarray(camera.photo_store.get(photo['path']).draft256(), dtype=np.int16)
    spread = np.ptp(pixels, axis=2)
    result = dict(mean_rgb_spread=float(spread.mean()), fraction_over_20=float((spread > 20).mean()),
                  sample_dimensions=[pixels.shape[1], pixels.shape[0]])
    assert result['mean_rgb_spread'] > 8 and result['fraction_over_20'] > .1, (
        'Captured color scene lost chroma in the card JPEG', result)
    return result


def playback_consumer(camera, photo, *, full_resolution=False):
    """Prove JPEG completion, ordered scaler ancestry and displayed allocation."""
    # Geometry and decoder receipts prove the consumer. Read UI state directly from
    # RAM; sampling the full display session on each wait poll is unnecessary.
    # The illustrated step captures the completed display separately.
    transfers = getattr(camera, '_playback_transfers', None)
    if transfers is None:
        return None
    decoder, resize = transfers.decoder, transfers.resize
    # Stock writes saved scale fields before display_apply_saved_state copies
    # the destination origin. Do not interpret that transitional geometry
    # before this photo's decoder and scaler have completed.
    if (not decoder.operations or decoder.pending is not None
            or resize.pending is not None or resize.last is None):
        return None
    sources = photo_sources(photo)
    from .decoded_display import decoded_display_consumer
    # Playback can decode a neighboring file ahead of the displayed photo.
    # Match its completed decoder to the scaler ancestry and actual scanout,
    # rather than treating the newest decoder operation as the visible owner.
    for operation in reversed(decoder.operations):
        decoded = dict(operation, packing='yycbcr')
        if 'completed_tick' not in decoded:
            continue
        source = _decoded_source(decoded, sources)
        if source is None or full_resolution and not source['primary']:
            continue
        consumer = decoded_display_consumer(camera, decoded, resize)
        if consumer is not None:
            consumer['photo_rectangle'] = consumer.pop('image_rectangle')
            consumer['full_resolution'] = source['primary']
            return consumer
    return None


def _decoded_source(decoded, sources):
    """Match a decoder receipt's payload size and scaled dimensions directly."""
    available = decoded['source_bytes'] - decoded.get('reserved_prefix_bytes', 0)
    shift = decoded.get('downsample', 0)
    for source in sources:
        if source['bytes'] != available:
            continue
        if source['width'] is not None and (source['width'], source['height']) != (
                decoded['width'] << shift, decoded['height'] << shift):
            continue
        return source
    return None


def finish_playback_recording(camera, *, ticks_per_second, seconds=2.5):
    """Record actual execution through the final full-JPEG view's observation tail."""
    guide=camera.guide
    if not guide.recording.video or guide.report.get('error'):
        return
    state=camera.check(camera.session.state_reader(camera.board))['ui']
    if state['mode']!=camera.playback_ui_mode:
        return
    photo=getattr(camera,'_last_photo',None)
    if photo is None:
        raise RuntimeError('Final playback view has no observed photograph')
    marker=getattr(camera,'_playback_full_resolution',None)
    if marker is None or marker['path']!=photo['path']:
        camera.wait_until(lambda:playback_consumer(camera,photo,full_resolution=True),
            'full-resolution JPEG displayed before the recording tail',seconds=15)
        marker=dict(path=photo['path'],tick=camera.board.virtual_ticks)
    else:
        camera.wait_until(lambda:playback_consumer(camera,photo),
            'final playback view still displays the observed photograph',seconds=15)
    target=marker['tick']+round(seconds*ticks_per_second)
    before=camera.board.virtual_ticks
    video_start=guide.recording.seconds
    idle_limit=guide.recording.idle_limit
    try:
        # Unchanged source frames must retain this interval too. The ordinary
        # recorder may shorten other inactive waits to 0.4 presentation seconds.
        guide.recording.idle_limit=idle_limit+seconds
        camera._sample_recording(force=True)
        from .waits import wait_until
        step=max(1,ticks_per_second//guide.recording.sample_fps)
        while camera.board.virtual_ticks<target:
            tick=min(target,camera.board.virtual_ticks+step)
            wait_until(camera,lambda:camera.board.virtual_ticks>=tick,
                'recording the full-resolution playback view',until_tick=tick,
                deadline=target+ticks_per_second,track_frames=False)
            camera._sample_recording(force=True)
    finally:
        guide.recording.idle_limit=idle_limit
    guide.report['playback_tail']=dict(photo=photo['path'],
        full_resolution_tick=marker['tick'],start_tick=before,end_tick=camera.board.virtual_ticks,
        minimum_end_tick=target,ticks_per_second=ticks_per_second,
        video_start=video_start,video_end=guide.recording.seconds)


def keep_photo(camera, photo, label):
    """Copy a saved photograph from the SD card into the guide as manual media.

    `photo` is a saved photo (`take_photo`, `latest_saved_photo`); `label` is
    its caption as the camera shows the settings, such as "WEAK · REALISTIC".
    A hero's kept photos join its website card; replayed prerequisites keep none.
    """
    guide = camera.guide
    if guide is None or getattr(guide, '_preparing', False):
        return None
    if not isinstance(label, str) or not label:
        raise ValueError(f'A kept photo needs its caption: {label!r}')
    kept = guide.report.setdefault('kept_photos', [])
    # A later photograph of the same settings replaces the earlier one.
    entry = next((entry for entry in kept if entry['label'] == label), None)
    if entry is None:
        entry = dict(label=label, file=f'photos/{len(kept) + 1:02d}.jpg')
        kept.append(entry)
    payload, _ = photo_bytes(CardFiles.for_board(camera.board).medium(), photo['path'])
    (guide.output/'photos').mkdir(exist_ok=True)
    (guide.output/entry['file']).write_bytes(payload)
    entry['path'] = photo['path']
    return entry['file']
