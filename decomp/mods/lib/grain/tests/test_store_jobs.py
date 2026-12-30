"""Every core-1 store job goes through store.c's store_job_submit, and CPU0 takes the store back only through
store_job_settle (store.c, "Renewal"): a job submitted or joined any other way could leave both cores writing the
store. FM_GrainStore_want alone may ask, without waiting, whether the job is done; it then settles it as the others do.
Core 1's store job counts its steps, which store_job_settle's wait reads."""
from pathlib import Path
import re
import unittest

LIB = Path(__file__).resolve().parents[1]
MODS = LIB.parents[1]
# Sources that may reach the store's core-1 state: the library and the mods that use it.
SOURCES = sorted([*LIB.glob('*.c'), *LIB.glob('exr2/*.c'), *(MODS / 'film-grain').glob('*.c')])
STATE = 'x70_grain_store_core1'
CALLS = re.compile(r'\bFM_CoreJobs_(\w+)\s*\(\s*&\s*' + STATE + r'\b')
DEFINITION = re.compile(r'^[A-Za-z_][\w \t\*]*?\b(\w+)\s*\([^;{]*\)\s*\{', re.M)
# The one function allowed to make each CPU0-side call on the store's core-1 state.
OWNER = {'submit': 'store_job_submit', 'joinMoving': 'store_job_settle', 'wait': 'FM_GrainStore_want'}
CPU0_ANYWHERE = {'quarantined'}
CORE1 = {'claim', 'step', 'finish'}


def functions(text):
    """(name, body) for each top-level function definition."""
    for match in DEFINITION.finditer(text):
        depth, i = 1, match.end()
        while depth:
            depth += {'{': 1, '}': -1}.get(text[i], 0)
            i += 1
        yield match.group(1), text[match.end():i - 1]


class StoreJobTests(unittest.TestCase):
    def calls(self):
        found = []
        for path in SOURCES:
            text = re.sub(r'/\*.*?\*/|//[^\n]*', '', path.read_text(), flags=re.S)
            for name, body in functions(text):
                found += [(path.relative_to(MODS).as_posix(), name, call) for call in CALLS.findall(body)]
            # A submit through the macro's other spelling, or a call outside any function, is refused too.
            self.assertNotIn('(FM_CoreJobs_submit)(&' + STATE, text.replace(' ', ''), path)
        return found

    def test_store_jobs_are_submitted_and_settled_through_one_function_each(self):
        calls = self.calls()
        self.assertIn(('lib/grain/store.c', 'store_job_submit', 'submit'), calls)
        self.assertIn(('lib/grain/store.c', 'store_job_settle', 'joinMoving'), calls)
        for path, function, call in calls:
            if call in CPU0_ANYWHERE or call in CORE1:
                continue
            self.assertEqual(OWNER.get(call), function, f'{path}: {function} calls FM_CoreJobs_{call} on {STATE}')

    def test_the_poll_for_a_finished_job_never_waits(self):
        text = re.sub(r'/\*.*?\*/|//[^\n]*', '', (LIB / 'store.c').read_text(), flags=re.S)
        polls = re.findall(r'\bFM_CoreJobs_wait\s*\(\s*&\s*' + STATE + r'\s*,([^)]*)\)', text)
        self.assertEqual([poll.replace(' ', '') for poll in polls], ['pending,0'])

    def test_core1_store_jobs_count_their_steps(self):
        calls = self.calls()
        jobs = {function for _, function, call in calls if call == 'claim'}
        self.assertTrue(jobs)
        stepping = {function for _, function, call in calls if call == 'step'}
        text = (LIB / 'store.c').read_text()
        bodies = dict(functions(re.sub(r'/\*.*?\*/', '', text, flags=re.S)))
        for job in jobs:
            reached, frontier = set(), [job]
            while frontier:
                name = frontier.pop()
                if name in reached or name not in bodies:
                    continue
                reached.add(name)
                frontier += re.findall(r'\b(\w+)\s*\(', bodies[name])
            self.assertTrue(reached & stepping, f'{job} never calls FM_CoreJobs_step')


if __name__ == '__main__':
    unittest.main()
