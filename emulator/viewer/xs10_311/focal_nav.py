"""Native navigation of the X-S10 Focal menu for walkthroughs: physical keys only, state read from RAM.

The X-S10 compiles the same X-Processor 4 Focal sources the X-T3 and X-E4 do, so its page publishes the same
state. Its camera class extends the X-E4's, whose input aliases already name the focus lever for the
directions and EXE_M for MENU/OK, the X-S10's own controls too. So this module is the X-E4 navigation,
including its tab lookup by the rail's own titles. A body-specific navigation difference lands here.
"""
from emulator.viewer.xe4_201.focal_nav import *  # noqa: F401,F403
