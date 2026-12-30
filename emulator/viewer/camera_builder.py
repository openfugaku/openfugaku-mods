"""Open any walkthrough body through FujiMod's camera builder.

The builder takes a camera description: the body, its firmware and the
firmware's files, the card in the body's slot and the run's session choices.
It resolves the body's one hardware description and the firmware's start,
boots the card and returns the session at REC, or before the first instruction
with the boot controls held. A walkthrough keeps its own execution quantum and
its guide observations, so this module names the firmware's registered files
and the card's files, and wraps the opened board in the catalog facade the
walkthrough session reads.
"""
from __future__ import annotations

import hashlib
from pathlib import Path
import tempfile

from tools.emulator.prepare.catalog_board import LayerBoard, Preparation


# What a movie recording needs from the world and the image pipeline, the same
# on every EXR II body: a silent stereo microphone and readout and image-output
# DMA fast enough for 60p. The bodies' still timings (X-E2S: 750,000-tick RAW
# readback, 400,000-tick output DMA) capture one sensor frame in four, so the
# audio ring overflows and the movie writer aborts after its first chunk.
MOVIE_RECORDING_INPUTS = dict(audio_input_profile='declared-silent-stereo-pcm48000',
                              raw_readback_ticks=100_000, image_work_data_ticks=100_000)


def firmware_files(firmware_id: str) -> dict[str, str]:
    """The firmware's update and, when the registry keeps one, its boot ROM."""
    from tools import firmware_registry

    entry = firmware_registry.load(firmware_id)
    files = {'update': str(firmware_registry.source_path(entry))}
    try:
        files['boot_rom'] = str(firmware_registry.boot_rom_path(entry))
    except firmware_registry.RegistryError:
        pass
    return files


def body_id(firmware_id: str) -> str:
    """The catalog body the firmware runs on."""
    from tools import catalog_records

    return catalog_records.firmware_records()[firmware_id][1]['body_id']


def card_files(release: dict[str, bytes], additions: dict[str, bytes]) -> dict[str, bytes]:
    """The image's release card and the guide's files as one card."""
    return {**release, **additions}


def profile(configuration_id: str, overlays=()) -> Preparation:
    """The preparation the builder resolves for a firmware's run."""
    return Preparation.resolve(configuration_id=configuration_id, overlays=list(overlays))


def _staged(directory: Path, name: str, data: bytes) -> dict[str, str]:
    path = directory / name
    path.write_bytes(bytes(data))
    return {'path': str(path), 'sha256': hashlib.sha256(bytes(data)).hexdigest()}


def open_camera(firmware_id: str, boot: str, release: dict[str, bytes], additions: dict[str, bytes], *,
                overlays=(), preparation: tuple[str, list[str]] | None = None, board_class=LayerBoard,
                quantum: int | None = None, run_to_rec: bool = True,
                card_present: bool = True, card_write_protected: bool = False,
                transfer_ticks: int | None = None, card_layout: dict | None = None,
                start: str = 'rom', image=None, image_sha256: str | None = None,
                boot_cache: bool = True, nand: bytes | None = None,
                face_result_profile: str | None = None, audio_input_profile: str | None = None,
                raw_readback_ticks: int | None = None, image_work_data_ticks: int | None = None,
                settings: dict | None = None,
                execution_policy: str = 'interactive', access_point: dict | None = None,
                phone: dict | None = None, lens: str | Path | None = None,
                movie_recording: bool = False, data_cache_timing: bool = False,
                data_cache_checked=()):
    """Open the stock or image card on the firmware's body and wrap it for the walkthrough.

    The card holds the release files and the guide's files, from memory. With
    run_to_rec false the builder returns before the first instruction with the
    catalog's boot controls held; the caller runs the board and calls
    release_holds. card_present and card_write_protected set the modeled
    slot's contacts, and transfer_ticks replaces the catalog's guest ticks per
    SD data transfer. start 'loader' with an image enters the RAM image at the
    loader; nand lays a saved internal-flash image over the catalog's medium
    before the first instruction. face_result_profile selects external
    detector results in place of the catalog's passive face bank;
    audio_input_profile gives the audio channel a declared microphone input and
    raw_readback_ticks and image_work_data_ticks replace the body's RAW readback
    and image output timings. access_point attaches a virtual network to the
    body's modeled MT5931 Wi-Fi; phone adds a virtual phone that joins the
    network the camera serves. movie_recording adds MOVIE_RECORDING_INPUTS. overlays are
    overlays of the firmware's run configuration; preparation names the run
    configuration and overlays of the host-side preparation the walkthrough
    reads, the firmware's own run with the same overlays by default. lens
    names a lens description file, its binaries zstd-compressed beside it,
    to mount; without it the mount is empty. data_cache_timing charges the
    processors' L1 data-cache fills and write-backs to virtual time at the
    catalog's cycles (FujiMod's data_cache_timing). It makes every RAM
    access slow and never uses the boot cache. data_cache_checked lists
    physical (begin, end) ranges whose accesses the processors' private L1
    data caches follow (FujiMod's data_cache_checked): an access that meets
    another core's dirty or stale line there is refused. It runs on the
    Unicorn backend, slowly, and never uses the boot cache.
    """
    from fujimod.emulator import Board

    files = card_files(release, additions)
    card = {'present': card_present, 'write_protected': card_write_protected}
    if files:
        card['files'] = {name: {'bytes': bytes(data)} for name, data in files.items()}
    if transfer_ticks is not None:
        card['transfer_ticks'] = transfer_ticks
    if card_layout is not None:
        card['layout'] = card_layout
    staging = tempfile.TemporaryDirectory(prefix='camera-builder-')
    directory = Path(staging.name)
    description = dict(body=body_id(firmware_id), firmware=firmware_id, boot=boot, sd_card=card,
                       firmware_files=firmware_files(firmware_id), execution_policy=execution_policy,
                       boot_cache=boot_cache, run_to_rec=run_to_rec, overlays=list(overlays))
    if settings:
        description['settings'] = dict(settings)
    if face_result_profile is not None:
        description['face_result_profile'] = face_result_profile
    if audio_input_profile is not None:
        description['audio_input_profile'] = audio_input_profile
    if raw_readback_ticks is not None:
        description['raw_readback_ticks'] = raw_readback_ticks
    if image_work_data_ticks is not None:
        description['image_work_data_ticks'] = image_work_data_ticks
    if access_point is not None:
        description['access_point'] = dict(access_point)
    if phone is not None:
        description['phone'] = dict(phone)
    if lens is not None:
        # FujiMod reads the part and resolves its records beside it.
        description['lens'] = str(Path(lens).resolve())
    if movie_recording:
        description.update(MOVIE_RECORDING_INPUTS)
    if data_cache_timing:
        description['data_cache_timing'] = True
    if data_cache_checked:
        description['data_cache_checked'] = [dict(address=begin, size=end - begin) for begin, end in data_cache_checked]
    if start == 'loader':
        if image is None:
            raise ValueError('A loader start enters a RAM image')
        loader = _staged(directory, 'loader-image.bin', image)
        if image_sha256 is not None and image_sha256 != loader['sha256']:
            raise ValueError('The RAM image differs from its declared digest')
        description['loader_image'] = loader
    elif image is not None:
        raise ValueError('A RAM image needs the loader start')
    if nand is not None:
        description['nand_image'] = _staged(directory, 'nand.bin', nand)['path']
    try:
        owner = Board.open_camera(**description)
    finally:
        staging.cleanup()
    configuration_id, prepared = preparation or (firmware_id, list(overlays))
    return board_class.adopt(owner, profile=profile(configuration_id, prepared), quantum=quantum)
