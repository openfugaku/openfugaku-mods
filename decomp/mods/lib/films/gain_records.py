"""A body's HIGHLIGHT / SHADOW gain records, located in its own firmware image."""
import functools
import struct

RECORDS, STRIDE = 236, 48                                                  # u32 ID + 22 u16
DR100_SLOT = 1               # film_hs_slot: DR100 1, DR200 2, DR400 3


def body_records(stock):
    """The body's H/S gain record bank: 236 records of ID 0..235 (stride 48), located in its image."""
    for base, blob in stock.spans:
        at = 0
        while (at := blob.find(struct.pack('<I', 0), at)) >= 0:
            if all(at + i*STRIDE + 4 <= len(blob) and struct.unpack_from('<I', blob, at + i*STRIDE)[0] == i
                   for i in range(RECORDS)):
                return base + at, {i: list(struct.unpack_from('<22H', blob, at + i*STRIDE + 4)) for i in range(RECORDS)}
            at += 4
    return None, None


@functools.lru_cache
def provia_neutral(firmware_id, dr_slot=DR100_SLOT):
    """The body's PROVIA gain table at H/S 0 for a DR slot: its bank's record dr_slot (22 Q9 controls; record 1 is
    DR100), the table film_sims.c's x100vi_hs starts from."""
    from decomp.mods.lib.resources.stock_choice_inputs import StockInputs
    _, records = body_records(StockInputs(firmware_id))
    return tuple(records[dr_slot])
