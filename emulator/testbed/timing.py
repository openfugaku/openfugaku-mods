"""Declared timing profiles of the AF bench: how long the emulated devices take compared with the camera.

The AF boot options (`afs_boot_options`) give every modeled device the same placeholder latency of
400,000 ticks (33.3 ms), and the CPU runs at a declared 8 instructions per tick. Against the camera that made a stock
AF-S half-press four to nine times too slow. `CAMERA_AFS_1` replaces the latencies on the S1 path by values fitted to
camera evidence. Every value is a
declared, unmeasured model parameter. The source0 readiness gate places sensor settling before the RAW wait completes.
Fresh five-start replays preserve the earlier decisions and finals while bringing elapsed times closer to the camera.
`DECLARED` keeps the earlier
AFBench defaults (reproduces older result tables).

"""
from dataclasses import dataclass

TICKS_PER_SECOND = 12_000_000


@dataclass(frozen=True)
class TimingProfile:
    name: str
    instructions_per_tick: int
    lens: tuple = ()            # generic focus-move parameters (`lens_focus_motion.generic_parameters`)
    pdaf: tuple = ()            # `pdaf_stream.PdafStream` options
    factory_options: tuple = ()  # (board factory option, value) applied before construction
    evidence: str = ''

    def lens_options(self):
        return dict(self.lens)

    def pdaf_options(self):
        return dict(self.pdaf)

    def apply_factory_options(self, options):
        """Return board options with this profile's declared device inputs."""
        result = dict(options)
        result.update(self.factory_options)
        result['instructions_per_tick'] = self.instructions_per_tick
        return result


DECLARED = TimingProfile(
    'declared', 8, lens=(), pdaf=(), factory_options=(),
    evidence='The pre-calibration AFBench defaults: 8 instructions per tick, lens clock 5,000,000 ticks per second, '
             '400,000-tick placeholder latencies for MOVRSZ and the AF extractor, 20,000-tick RAW DMA.')

CAMERA_AFS_1 = TimingProfile(
    'camera-afs-1', 24,
    # Lens: the stock pulse-period tables (flat 3,500 pulses/s for long moves, a 15-pulse-per-stage ramp from 1,240 pulses/s
    # for short ones) in true seconds, plus 26.7 ms between a main-move command and the end of the move that the stock
    # tables do not explain. Fitted to the motor word and pose commits of camera focus trials.
    lens=(('ticks_per_second', TICKS_PER_SECOND), ('start_ticks', 320_000)),
    # PDAF hardware: RAW frame DMA 12.8 ms, one extraction block 0.15 ms, and two skipped source0 frames after the sensor mode
    # change (first PDAF frame wait about three frame periods). Fitted to the stock performance trace of
    # a camera run.
    pdaf=(('extract_ticks', 1_800), ('dma_ticks', 153_600), ('mode_change_frames', 2)),
    # MOVRSZ (image resizer) job 1 ms: four of them gate the S1 display sequence; the camera's S1 reaches AF start in 9..22 ms.
    factory_options=(('movrsz_ticks', 12_000),),
    evidence='CPU 24 instructions per tick: the stock AF-S begin to PDAF task start is 8.3 ms on the camera (five episodes, '
             '8.1..8.3) and 24.4 ms at 8 instructions per tick.')

PROFILES = {p.name: p for p in (DECLARED, CAMERA_AFS_1)}
PROFILES['camera'] = CAMERA_AFS_1          # the newest camera-calibrated profile
DEFAULT = 'camera'          # five-start decision/final and phase validation


def afs_boot_options():
    """X70 REC boot options for the AF bench: the recorded REC overlay with the paired PDAF extractor and face DMA stop."""
    from emulator.afs_scene_fixture import PROFILE as PAIRED_PDAF_PROFILE
    from tools.emulator.prepare.run_configuration import option_preset
    options = option_preset('x70-110-recorded-rec', private=True)
    options.pop('face_register_mode')
    options.update(af_extraction_profile=PAIRED_PDAF_PROFILE, af_extraction_ticks=400_000, af_extraction_stop_ticks=2,
                   face_stop_profile='declared-armed-face-dma-idle-abort-unmeasured')
    return options


def resolve(timing):
    if isinstance(timing, TimingProfile):
        return timing
    try:
        return PROFILES[DEFAULT if timing is None else timing]
    except KeyError:
        raise ValueError(f'Unknown timing profile {timing!r}; known: {sorted(PROFILES)}') from None
