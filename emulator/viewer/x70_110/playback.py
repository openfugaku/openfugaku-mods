"""X70 1.10 stock playback screens and playback transfer probe sites."""
# Stock LCD PLAYSTART, PLAYMODE, their clean/4:3 pages, INFO and star rating
# (ui_names_tail.c, sub-screen IDs 240..252). Exclude the blank transition page.
PLAYBACK_LCD_PAGES = frozenset((0xf0, 0xf2, 0xf3, 0xf4, 0xf6, 0xf7, 0xf8, 0xf9, 0xfc))
# The clean playback pages: PLAYSTART_OSDOFF_LCD_H and its 4:3 variant.
PLAYBACK_CLEAN_PAGES = frozenset((0xf2, 0xf3))


# Matching stock C: channel_bank_register_controls.c,
# fff300_fff380_and_fff650_controls.c and image_warp_engine.c. START probes
# follow the STR, before its epilogue; completion probes precede status ACK.
PROBES = dict(
    decode_start=dict(address=0x91f290, word=0xe28bd000),
    decode_refill=dict(address=0x91f488, word=0xe1a02003),
    warp_start=dict(address=0x93645c, word=0xe28bd000),
    decode_complete=dict(address=0x91f4cc, word=0xe52db004),
    warp_complete=dict(address=0x97abfc, word=0xe92d4830),
)

# hw_fff40004_program_source, directly after its verified command STR.
STILL_START_PROBE = dict(address=0x92be40, word=0xea000006)

# hw_enable_register_fff62000_bit0, directly after its command STR.
JPEG_START_PROBE = dict(address=0x91f684, word=0xe28bd000)
