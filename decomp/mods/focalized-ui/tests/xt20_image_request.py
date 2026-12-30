"""The X-T20 image build the Focalized UI tests boot, compiled as the release compiles it."""
from decomp.tools import mod_ninja_xpp


def image_request(*mods):
    """An X-T20 image of `mods`, in Thumb with the ARM fast paths of the release build.

    An ARM-state image of focalized-ui does not link: code placed in the data region is out of a short
    branch's reach of stock's functions, and only the Thumb build calls them through a register."""
    return mod_ninja_xpp.Request(mods, target='xt20-211', mode='image', thumb=True, arm_size_policy=True)
