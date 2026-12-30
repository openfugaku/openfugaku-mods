"""Q as an Fn button's function (see _fn_quick_menu)."""
from decomp.mods.controls.walkthroughs._fn_quick_menu import function_guide

# The remote names Fn7 for its default function, movie recording; Fn3 is the
# selector's UP.
function_button = function_guide(__name__, 'Fn7', 'movie_record_button', 6)
selector_button = function_guide(__name__, 'UP', 'up', 2, selector=True)
