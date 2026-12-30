"""Quick test and integration walkthrough execution modes."""

QUICK = 'quick'
INTEGRATION = 'integration'
MODES = (QUICK, INTEGRATION)
DEFAULT = QUICK


def checked(mode):
    if mode not in MODES:
        raise ValueError('Walkthrough mode must be quick or integration: '+repr(mode))
    return mode
