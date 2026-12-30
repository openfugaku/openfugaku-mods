"""Hidden RECIPES schedules no work (RB10 S2: it rescheduled every 300 ms)."""
from pathlib import Path
import re

CARD = Path(__file__).resolve().parents[1] / 'card.c'


def test_a_hidden_recipes_run_returns_before_it_reschedules():
    # ponytail: source check; a host harness for card.c needs most of the mod stubbed.
    source = CARD.read_text()
    run = re.search(r'static void run\(void\)\n\{(.*?)\n\}', source, re.S).group(1)
    assert 'FM_FeaturesChanged' in source
    assert run.index('if (FM_FEATURE_HIDDEN()) return;') < run.index('FM_Work_scheduleAfter')
