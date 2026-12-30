"""Count asserted stock outcomes; interrupted runs keep completed parts only."""
from contextlib import contextmanager


def plan(guide, parts):
    if not parts or len(set(parts)) != len(parts):
        raise ValueError('Stock checks require unique, nonempty parts')
    guide.report['stock_checks'] = {part: dict(passed=False) for part in parts}


@contextmanager
def check(guide, part):
    row = guide.report['stock_checks'][part]
    if row['passed']:
        raise ValueError('Stock check already completed: ' + part)
    try:
        yield
    except BaseException as error:
        row['reason'] = f'{type(error).__name__}: {error}'
        raise
    else:
        row['passed'] = True


def grade(report):
    checks = report.get('stock_checks', {})
    total = len(checks) or 1
    passed = sum(row['passed'] is True for row in checks.values())
    # Setup, screenshot, cleanup and provenance failures invalidate all checks.
    if not report.get('passed') and not any('reason' in row for row in checks.values()):
        passed = 0
    if report.get('passed') and passed == total:
        return 'pass', None, passed, total
    reason = report.get('error') or '; '.join(
        part + ': ' + (row.get('reason') or row.get('unsupported', 'not completed'))
        for part, row in checks.items() if not row['passed']) or 'No asserted stock outcomes'
    return ('partial' if 0 < passed < total else 'fail'), reason, passed, total
