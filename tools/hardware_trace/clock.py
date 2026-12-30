"""Integer 3 MHz timestamps shared by camera traces and the emulator."""

HZ = 3_000_000
COUNTS_PER_MS = HZ // 1000
RELOAD = COUNTS_PER_MS * 10


def counts(tick, timer, *, up, counts_per_tick=RELOAD, reload=RELOAD):
    """Keep full precision. Epoch units and counter direction belong to the source."""
    if not 0 <= timer <= reload or reload <= 0 or counts_per_tick <= 0:
        raise ValueError('unexpected timer configuration')
    return tick * counts_per_tick + (timer if up else reload - timer)
