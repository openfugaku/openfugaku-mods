"""Information-screen FILM plates, per body (indicator.c draws added films there)."""


# The information screen's FILM plate, per body. Stock has a value sprite only
# for each of its own films, so with an added film the plate stays empty;
# indicator.c draws the selected film's icon in the value's box instead.
# plate, plate_at: the plate's id and position; values: stock's value sprite
# ids; value: the value's position and size; attribute, ink: the value
# sprites' draw attribute and gray. A body not listed keeps stock's plate.
_EXR2_INFO_PLATE = dict(plate=0xff00019e, plate_at=(0x22c, 0x140), values=tuple(range(0xff0001dc, 0xff0001e7)),
                        value=(0x25e, 0x143, 0x3c, 0x1e), attribute=0xf, ink=0x8c8c8c64)
INFO_PLATES = {
    # X70 status_panel_01ae11a8: plate row 0xff00019e at (0x22c,0x140), one
    # value sprite per stock film, 0xff0001dc..0xff0001e6 at (0x25e,0x143), 60x30.
    'x70-110': _EXR2_INFO_PLATE,
    # The X-E2S 1.11 information screen draws the same plate and values at
    # the same place (emulator: ACROS R drawn in the plate).
    'xe2s-111': _EXR2_INFO_PLATE,
    # X-E2 4.11 too (emulator, stock: plate at (0x22c,0x140), PROVIA's value
    # 0xff0001dc at (0x25e,0x143), 60x30; ACROS left the plate empty).
    'xe2-411': _EXR2_INFO_PLATE,
}
