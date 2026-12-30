"""The headroom view's words for the EXR II live film bank."""
import argparse
from pathlib import Path

from decomp.mods.lib.development.headroom import tables

WIDTH_CODES = [1, 1, 2, 3, 4, 5, 6, 6, 6]  # sum(16 << code) == 4096


def words():
    return tables.words(WIDTH_CODES)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--out', type=Path, required=True)
    tables.write_tables(parser.parse_args().out, words(), base=0xfff19000, width_codes=WIDTH_CODES)
