"""External-frame selection laws, independent of device timing and ACKs."""
from abc import ABC, abstractmethod
from dataclasses import dataclass


def positive_interval(frames):
    if type(frames) is not int or frames < 1:
        raise ValueError('Frame interval must be a positive integer')


class StatisticsCadence(ABC):
    @abstractmethod
    def admits(self, context):
        """Whether this admitted external exposure supplies statistics."""

    @abstractmethod
    def describe(self):
        """Observational description of the declared source law."""


@dataclass(frozen=True)
class EveryNthFrame(StatisticsCadence):
    frames: int = 1

    def __post_init__(self):
        positive_interval(self.frames)

    def admits(self, context):
        return context.index % self.frames == 0

    def describe(self):
        return dict(profile='every-nth-external-frame', every_frames=self.frames)
