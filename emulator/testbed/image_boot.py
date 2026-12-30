"""Verified full RAM image entry through the camera builder, for any body.

The loader handoff is an explicit initial-memory fixture before CPU execution.
ROM copying and physical SD boot qualification are outside this mechanism.
Stock initialization, compiled mod initialization and card I/O execute normally.
"""
from dataclasses import dataclass

from tools.sd_boot.image import build, sha
from tools.sd_boot.mods import compose

@dataclass(frozen=True)
class PreparedImage:
    data: bytes
    manifest: dict

    @classmethod
    def from_build(cls, firmware_id, directory):
        base, document, _ = build(firmware_id, 'full')
        result = compose(base, directory, firmware_id, document['firmware_sha256'])
        if result.manifest['entry'] != 0:
            raise ValueError('This image entry mechanism requires the native loader at zero')
        return cls(result.data, result.manifest)

    @property
    def identity(self):
        return dict(firmware_id=self.manifest['firmware'],
            firmware_sha256=self.manifest['firmware_sha256'],
            image_sha256=sha(self.data), mods=self.manifest['mods'])

    def make_board(self, profile, options, *, card_files=None, card_present=True, lens=None,
                   face_result_profile=None, camera_inputs=None, movie_recording=False,
                   transfer_ticks=None, data_cache_timing=False, data_cache_checked=()):
        """transfer_ticks replaces the SD host's guest ticks per data transfer;
        data_cache_timing charges L1 data-cache fills to virtual time;
        data_cache_checked lists physical (begin, end) ranges, the mods'
        cached storage (tools/walkthroughs/data_cache.py), that each core's L1
        data cache follows, refusing a cross-core stale or dirty line there
        (decomp/mods/CROSS_CORE.md, "Emulator")."""
        checked = tuple(data_cache_checked)
        if face_result_profile is None:
            face_result_profile = options.get('face_result_profile')
        if (profile.firmware_id != self.manifest['firmware']
                or profile.manifest['source_sha256'] != self.manifest['firmware_sha256']):
            raise ValueError('Image and board identify different firmware')
        if type(card_present) is not bool:
            raise ValueError('Image card presence must be a boolean')
        if not card_present and card_files:
            raise ValueError('An absent image card cannot contain files')
        if options.get('discovery', False) or options.get('entry', 'loader') != 'loader':
            raise ValueError('Verified image entry requires strict native loader execution')
        from tools.walkthroughs.fixtures import checked_files
        files = checked_files({} if card_files is None else card_files)
        if profile.firmware_id == 'x70-110':
            if lens is not None:
                raise ValueError('The X70 has a fixed lens')
            # The X70 walkthrough reads its live preview through its own facade.
            from emulator.viewer.x70_110 import builder
            board = builder.open_camera('stock', {}, files, start='loader', image=self.data,
                                        card_present=card_present, run_to_rec=False,
                                        transfer_ticks=transfer_ticks,
                                        face_result_profile=face_result_profile,
                                        movie_recording=movie_recording,
                                        data_cache_timing=data_cache_timing, data_cache_checked=checked)
        else:
            from emulator.viewer import camera_builder
            camera_settings = options.get('camera_settings') or None
            board = camera_builder.open_camera(profile.firmware_id, 'stock', {}, files, start='loader',
                                               image=self.data, card_present=card_present,
                                               transfer_ticks=transfer_ticks,
                                               face_result_profile=face_result_profile,
                                               run_to_rec=False, access_point=options.get('access_point'),
                                               phone=options.get('phone'), lens=lens,
                                               movie_recording=movie_recording,
                                               data_cache_timing=data_cache_timing, data_cache_checked=checked,
                                               **(dict(settings=camera_settings) if camera_settings else {}),
                                               **(camera_inputs or {}))
        board.record('Verified mod image at loader handoff', **self.identity,
            limits='Explicit initial RAM before execution; ROM copying bypassed; stock initialization and card I/O execute')
        return board
