"""Pytest plugin: by-file scheduling that keeps a session going after a worker dies.

pytest-xdist 3.8.0's ``--dist=loadfile`` scheduler gives a dead worker's whole
workload back to the queue: the files it had already finished, and the test
that was running when it died. A replacement worker that is handed a finished
file has nothing to run, so it never reports a test and is never given the
next file. The files left in the queue then wait until something outside
stops the session. The session has also reported the running test as failed,
so sending it out again would run it twice.

This scheduler gives back only the files that still have tests to run, without
the test the worker died in.

    pytest -p tools.by_file_scheduling -n 4 --dist=loadfile ...
"""
import pytest
from xdist.scheduler import LoadFileScheduling


class ByFileScheduling(LoadFileScheduling):
    def remove_node(self, node):
        workload = self.assigned_work.pop(node)
        if not self._pending_of(workload):
            return None
        crashed = next(nodeid for unit in workload.values() for nodeid, done in unit.items() if not done)
        for scope, unit in workload.items():
            if crashed in unit:
                unit[crashed] = True
            if not all(unit.values()):
                self.workqueue[scope] = unit
        for other in self.assigned_work:
            self._reschedule(other)
        return crashed


@pytest.hookimpl(optionalhook=True)
def pytest_xdist_make_scheduler(config, log):
    return ByFileScheduling(config, log) if config.getoption('dist') == 'loadfile' else None
