"""What stock's storage service reports to lib/cardio, for selected-entry tests.

A test that declares a mounted volume never runs stock's open, so on EXR II no
SD card is usable: cardio/exr2-medium waits for the hooks in it. Report the
open through the functions those hooks call.
"""


def storage_opened(call, symbols, device=1):
    """`call(address, device)` runs one guest function; `symbols` maps names to addresses."""
    call(symbols['cardio_storage_opening'], device)
    call(symbols['cardio_storage_opened'], device)
