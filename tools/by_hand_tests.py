"""The tests that are run by hand, which tools/ci/by_hand_tests.txt lists."""
import fnmatch
from pathlib import Path

LIST = Path(__file__).resolve().parent / 'ci/by_hand_tests.txt'
BY_HAND = tuple(line for line in LIST.read_text(encoding='utf-8').splitlines() if line and not line.startswith('#'))


def by_hand(name):
    """Whether a path is, matches, or is inside an entry of the list."""
    return any(fnmatch.fnmatchcase(name, path) or name.startswith(path + '/') for path in BY_HAND)
