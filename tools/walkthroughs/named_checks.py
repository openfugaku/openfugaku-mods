"""Named pass/fail checks inside one walkthrough.

A walkthrough that asserts several independent outcomes records each one by name, so a
report says which outcome failed while the later ones still execute. Any failed check
fails the walkthrough when it finishes (`require()`); nothing is exempted.
"""


class Checks:
    def __init__(self, guide):
        self.guide = guide
        self.rows = guide.report.setdefault('checks', [])

    def check(self, name, passed, **evidence):
        if not isinstance(name, str) or not name:
            raise ValueError('A check needs a name')
        row = dict(name=name, passed=bool(passed), step=len(self.guide.report['steps']), evidence=evidence)
        self.rows.append(row)
        self.guide.save()
        print(('CHECK PASS ' if passed else 'CHECK FAIL ') + name + ' ' + repr(evidence), flush=True)
        return bool(passed)

    def unsupported(self, name, reason):
        """An outcome the adapter cannot reach by native input stays a failing check."""
        return self.check(name, False, unsupported=reason)

    def failed(self):
        return [row['name'] for row in self.rows if not row['passed']]

    def require(self):
        failed = self.failed()
        if failed:
            raise AssertionError('Failed checks: ' + ', '.join(failed))
