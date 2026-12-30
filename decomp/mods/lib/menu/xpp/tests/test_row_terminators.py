"""Every list terminator lib/menu/xpp writes is the whole row {ROW_END, 0}.

Stock's row walks end a list only at that row; a terminator written over a row
that still holds a child is counted as one more row. Page and SET-UP rows are
rebuilt with fewer entries when an item hides or a catalog shrinks, so writing
only the key leaves the old child behind.
"""
import re
from pathlib import Path

SOURCE = Path(__file__).resolve().parents[1] / 'menu_entries.c'


def test_no_terminator_writes_only_the_key():
    text = SOURCE.read_text()
    assert not re.search(r'\.key\s*=\s*ROW_END\b', text)


def test_terminators_clear_the_child():
    text = SOURCE.read_text()
    assert len(re.findall(r'=\s*\(struct menu_row\)\{\s*ROW_END\s*,\s*0\s*\}', text)) >= 6
