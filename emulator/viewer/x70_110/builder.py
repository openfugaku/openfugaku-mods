"""Open an X70 walkthrough image through FujiMod's camera builder.

The shared builder (`emulator.viewer.camera_builder`) opens the camera; this
module adds the X70 walkthrough's browser overlay and its device-free
observations of the live preview.
"""
from __future__ import annotations

import json

from emulator.viewer import camera_builder
from emulator.viewer.camera_builder import card_files
from tools.emulator.prepare.catalog_board import LayerBoard, Preparation

FIRMWARE = 'x70-110'
CONFIGURATION = 'x70-110-rec'
# The catalog overlay the builder resolves for the firmware's browser camera.
BROWSER_OVERLAY = 'x70-110-browser-camera'


def profile() -> Preparation:
    """The preparation the builder uses for the X70 browser camera."""
    return camera_builder.profile(CONFIGURATION, [BROWSER_OVERLAY])


class X70BuilderBoard(LayerBoard):
    """A builder session with the X70 walkthrough's device-free observations.

    The walkthrough reads the guest and its native models instead of a device
    list.
    """

    _wifi_boot_controls: tuple[str, ...]

    def _bind(self, profile, owner):
        super()._bind(profile, owner)
        self._wifi_boot_controls = ()
        self.discovery = False
        self._factory_options.update(camera_builder=True)

    def release_holds(self):
        super().release_holds()
        for control in self._wifi_boot_controls:
            self.session.set_position(control, 'released')
        self._wifi_boot_controls = ()

    def use_live_analytic(self):
        self.native.image_analytic('live_image')
        return dict(scene='native-moving-integer-pattern',
                    fps=12_000_000 / self.live_preview_state()['clock']['period'])

    def configure_live_preview(self, policy):
        from .preview_cadence import PROFILE
        if policy['statistics_profile'] != PROFILE:
            raise ValueError('Unknown native preview statistics policy')
        values = [policy[key] for key in ('frames_per_second', 'statistics_every_frames',
                                          'active_statistics_every_frames')]
        if any(type(value) is not int or not 1 <= value <= 60 for value in values):
            raise ValueError('Preview frame rate and dividers must be integers from 1 to 60')
        self.native.configure_frames('live_frames', round(12_000_000 / values[0]), json.dumps(dict(
            kind='activity', idle_frames=values[1], active_frames=values[2])))
        return self.live_preview_state()


def open_camera(boot: str, release: dict[str, bytes], additions: dict[str, bytes], *,
                quantum: int | None = None, run_to_rec: bool = True,
                card_present: bool = True, card_write_protected: bool = False,
                transfer_ticks: int | None = None,
                card_layout: dict | None = None, start: str = 'rom',
                image=None, image_sha256: str | None = None,
                boot_cache: bool = True, nand: bytes | None = None,
                face_result_profile: str | None = None,
                movie_recording: bool = False, overlays=(),
                data_cache_timing: bool = False, data_cache_checked=(),
                access_point: dict | None = None, phone: dict | None = None) -> object:
    """Open the stock or image card and wrap it for the walkthrough.

    The card holds the release files and the guide's files, from memory. With
    run_to_rec false the builder returns before the first instruction with the
    catalog's boot controls held; the caller runs the board and calls
    release_holds. card_present and card_write_protected set the modeled
    slot's contacts, and transfer_ticks replaces the catalog's guest ticks
    per SD data transfer. nand lays a saved internal-flash image over the
    catalog's medium before the first instruction. face_result_profile selects external detector
    results in place of the catalog's passive face bank. movie_recording adds
    the shared movie inputs (camera_builder.MOVIE_RECORDING_INPUTS), and
    data_cache_timing charges L1 data-cache fills to virtual time. phone adds a
    virtual phone that joins the network the camera serves, with access_point as
    the network beside it. Explicit
    overlays select the firmware's run for both the board and the host
    preparation.
    """
    return camera_builder.open_camera(
        FIRMWARE, boot, release, additions, overlays=overlays,
        preparation=(FIRMWARE, list(overlays)) if overlays else (CONFIGURATION, [BROWSER_OVERLAY]),
        board_class=X70BuilderBoard, quantum=quantum,
        run_to_rec=run_to_rec, card_present=card_present,
        card_write_protected=card_write_protected, transfer_ticks=transfer_ticks,
        card_layout=card_layout, start=start, image=image, image_sha256=image_sha256,
        boot_cache=boot_cache, nand=nand, face_result_profile=face_result_profile,
        movie_recording=movie_recording, data_cache_timing=data_cache_timing,
        data_cache_checked=data_cache_checked, access_point=access_point, phone=phone)


def open_v1_card(header: bytes, image: bytes, additions: dict[str, bytes],
                 *, quantum: int | None = None, run_to_rec: bool = False,
                 nand: bytes | None = None,
                 face_result_profile: str | None = None) -> X70BuilderBoard:
    """Open the boot ROM with the v1 ffsys/ffboot card and the boot buttons held.

    With run_to_rec the builder runs the card to REC and fails loudly if the
    camera does not get there; without it the board stops before the first
    instruction with the buttons held. The builder session fixes its run
    quantum, so an unset quantum adopts that value.
    """
    files = {'ffsys.bin': bytes(header), 'ffboot.bin': bytes(image)}
    board = open_camera('sd-card', files, additions, quantum=quantum, run_to_rec=run_to_rec,
                        boot_cache=False, nand=nand,
                        face_result_profile=face_result_profile)
    board.record('SD boot v1 card and boot buttons held at power-on',
                 files=sorted(card_files(files, additions)),
                 limits='Declared preboot FAT files and external straps before the first instruction')
    return board


def _wifi_owner(prepared, access_point, **options):
    from fujimod.emulator import Board
    from tools.catalog_records import CATALOG

    camera = CATALOG / 'bodies' / prepared.body_id / 'cameras' / 'reference'
    return Board.from_inputs(configuration_id=prepared.configuration_id,
        overlays=prepared.overlays, camera=camera, access_point=access_point,
        capability_reply=[0] * 20, cpu_backend='unicorn',
        **camera_builder.firmware_files(FIRMWARE), **options)


def _require_wifi_rec(owner):
    report = owner.boot_to_rec()
    if report['status'] != 'rec':
        raise RuntimeError(f'X70 Wi-Fi boot did not reach REC: {report}')


def open_wifi_stock(files, access_point, *, layout, clock_seconds_2000):
    """Open stock REC with a virtual hotspot before installing runtime mods."""
    owner = _wifi_owner(profile(), access_point, clock_seconds_2000=clock_seconds_2000)
    try:
        owner.native.card_format('sd', json.dumps(layout), files)
        _require_wifi_rec(owner)
        return owner
    except BaseException:
        owner.close()
        raise


def open_wifi_image(files, access_point, *, run_to_rec, card_present, card_write_protected):
    """Boot the release with the virtual MT5931 access point in its run inputs."""
    from tools.emulator.prepare.card import CardFiles
    from tools.raw_exposure.remote import connect_controls

    prepared = profile()
    owner = _wifi_owner(prepared, access_point)
    try:
        board = X70BuilderBoard.adopt(owner, profile=prepared)
        board.set_execution_policy('interactive')
        card = CardFiles.for_board(board)
        model = next(node['model'] for node in prepared.devices['nodes'] if node['name'] == card.name)
        card.format(model['card']['options'], files.items())
        board.native.card_contacts(card.name, card_present, card_write_protected)
        connect_controls(board)
        holds = prepared.resolved['reference']['physical_controls']['boot']['sd']['hold']
        board._wifi_boot_controls = tuple(hold['id'] for hold in holds)
        for hold in holds:
            board.session.set_position(hold['id'], hold.get('stage', 'pressed'))
        if run_to_rec:
            from .walkthrough import SD_CARD_BOOT_BUTTON_SECONDS, TICKS_PER_SECOND
            owner.run_until(round(SD_CARD_BOOT_BUTTON_SECONDS * TICKS_PER_SECOND))
            board.release_holds()
            _require_wifi_rec(owner)
        return board
    except BaseException:
        owner.close()
        raise


def open_card(files: dict[str, bytes]) -> X70BuilderBoard:
    """Open an unexecuted X70 from a declared SD card with the boot controls held."""
    return open_camera('sd-card', {}, dict(files), run_to_rec=False, boot_cache=False)
