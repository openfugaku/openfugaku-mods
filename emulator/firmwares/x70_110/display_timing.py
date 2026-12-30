"""X70 1.10 REC output callback period in 12 MHz ticks.

The calibration sweep fitted 219992.685 ticks per output interval.
Independent cached and archived interactions agree to within one tick.
See tools/timing_profile/README.md, "Calibrating the output clock".
This measures the output callback, not the physical LCD latch.
"""

DISPLAY_FRAME_TICKS = 219_993
