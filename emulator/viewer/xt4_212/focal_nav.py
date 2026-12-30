"""Native navigation of the X-T4 Focal menu for walkthroughs: physical keys only, state read from RAM.

The X-T4 compiles the same X-Processor 4 Focal sources the X-T3 does (`xt3_root.c`, the menu screen
and the quick screen under decomp/mods/focalized-ui), so its page publishes the identical state and
the shared published-state navigation in `emulator.viewer.xt3_511.focal_nav` reads it unchanged. What
differs is the key contract: this camera binds the shared key names to its own located contacts, with
`menu_ok` reaching the located MENU/OK contact and `back` the DISP/BACK contact. A guide names this
module for the body it drives, so a body-specific navigation difference has one place to land.
"""
from emulator.viewer.xt3_511.focal_nav import *  # noqa: F401,F403
from emulator.viewer.xt3_511.focal_nav import _text  # noqa: F401
