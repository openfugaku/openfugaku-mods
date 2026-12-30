"""The instruction rate at which emulator runs charge Focalized UI work camera time."""

# Emulator runs charge Focalized UI work camera time: a camera's
# PMU counted 0.40 instructions per cycle at 307 MHz across the UI phases (Clay
# layout 0.30, layout to build 0.47, draw list 0.54, GL driver 0.38), about 10
# per 12 MHz tick against the recipe's 24. Rehearsing that build at 10 matched
# the camera's Clay layout p50 (0.8 ms) and GL driver p50 (1.8 vs 1.9 ms); Clay
# layout p95 stays under (6.6 vs 10.4 ms), because a flat rate undercharges its
# cache-missing work and overcharges list building.
CAMERA_UI_INSTRUCTIONS_PER_TICK = 10
