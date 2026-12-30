"""Declared X70 browser statistics cadence; no optical AE/AF timing claim."""
from dataclasses import dataclass
from emulator.testbed.frame_cadence import StatisticsCadence, positive_interval

PROFILE = 'declared-x70-external-s1-statistics-divider-unmeasured'


@dataclass(frozen=True)
class PreviewStatisticsCadence(StatisticsCadence):
    gpio: object
    idle_every_frames: int
    active_every_frames: int

    def __post_init__(self):
        positive_interval(self.idle_every_frames)
        positive_interval(self.active_every_frames)

    def admits(self, context):
        # X70 S1 is an external active-low P0.2 contact. Guest software mode
        # does not authorize or change this physical source's cadence.
        active = self.gpio.gpio_input_pin(0, 2) == 0
        frames = self.active_every_frames if active else self.idle_every_frames
        return context.index % frames == 0

    def describe(self):
        return dict(profile=PROFILE, idle_every_frames=self.idle_every_frames,
                    active_every_frames=self.active_every_frames,
                    limits='Synthetic input cadence; the external S1 contact selects active cadence')
