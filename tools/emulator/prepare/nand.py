"""Constructor data and a thin client of the Rust-owned NAND medium."""


def node(erase_ticks=64):
    from tools.emulator.prepare.exr2 import NativeNode
    return NativeNode('nand', dict(kind='nand', options=dict(erase_ticks=erase_ticks),
                                  medium='nand'), ((0xfff52000, 0xfff52900),))


def programmed_block_spare(medium, main_bytes, page_bytes, erased=()):
    """Declare installed firmware blocks as programmed, good blocks.

    A firmware image without an OOB capture leaves every spare area erased. The
    stock spare classifier (X70 0x9b957c, X-E2S 0x9c754c) reads all-FF
    metadata as an erased block, so the stock updater would program over its
    data without an erase. Blocks of the main extent with erased first-page
    metadata get bytes 8-11 of their first 16 spare bytes zeroed; bad-block
    markers 4/5 stay FF and existing metadata is kept. Blocks wholly inside an
    `erased` (offset, size) range stay erased. This is an explicit synthetic
    media fixture, not measured parity. Only the 2 KiB-page, 64-page-block
    spare layout is declared; other geometries refuse.
    """
    if page_bytes != 2048:
        raise ValueError(f'Programmed-block spare is not declared for {page_bytes}-byte NAND pages')
    block = 0x20000
    marker = b'\xff' * 8 + bytes(4) + b'\xff' * 4
    rows = [index * 64 for index in range((main_bytes + block - 1) // block)
            if medium.spare(index * 64)[:16] == b'\xff' * 16
            and not any(offset <= index * block and (index + 1) * block <= offset + size
                        for offset, size in erased)]
    record = dict(kind='synthetic good programmed-block OOB', first_page_count=len(rows),
                  row_stride=64, marker_hex=marker.hex(), page_bytes=2048, pages_per_block=64)
    return medium.with_inputs([], [(row, marker) for row in rows]), record


class Nand:
    def __init__(self, board, name):
        self.board, self.name = board, name

    @property
    def jobs_started(self):
        return self.state()['jobs_started']

    def medium(self):
        return self.board.native.nand_medium(self.name)

    def retain(self, medium):
        self.board.native.nand_retain(self.name, medium)

    def restore(self, image):
        self.retain(self.medium().restored(image))

    def replace_input(self, offset, expected, replacement):
        self.retain(self.medium().replace_input(offset, expected, replacement))

    def state(self):
        import json
        return json.loads(self.board.native.nand_state(self.name))
