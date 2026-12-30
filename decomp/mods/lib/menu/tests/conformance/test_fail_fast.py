"""Real subprocess hard-stop and scheduler tests; no firmware is executed."""
import json
from multiprocessing import get_context
from pathlib import Path
import os
import subprocess
import sys
import tempfile
import time
import unittest

HERE=Path(__file__).resolve().parent
from decomp.mods.lib.menu.tests.conformance.fail_fast import CaseDeadline,FailurePolicy,GateDefect,execute_tasks,case_completed,load_slot


def write_task(path,number):
    with Path(path).open('a') as stream:stream.write(str(number)+'\n')
    return {'passed':True}


def fatal_task():
    os._exit(139)


def reusable_task(path,number):
    report={'cases':{}}
    for case in range(number*2,number*2+2):
        with Path(path).open('a') as stream:stream.write(str(case)+'\n')
        key=str(case);result={'passed':False,'error':'same failed invariant'}
        report['cases'][key]=result
        case_completed(key,result,Path(path).parent/'accepted'/key)
    return report


def load_task(path,number):
    with load_slot():
        with Path(path).open('a') as f:f.write('start '+str(number)+'\n')
        time.sleep(.1)
        with Path(path).open('a') as f:f.write('end '+str(number)+'\n')
    return {'passed':True}


def overlapping_load_task(path,number):
    with load_slot():
        Path(path,str(number)).write_text('loaded')
        deadline=time.monotonic()+3
        while len(list(Path(path).glob('[01]')))!=2:
            if time.monotonic()>deadline:raise RuntimeError('second admitted load did not enter')
            time.sleep(.01)
    return {'passed':True}


def preflight_task(path,number):
    with Path(path).open('a') as stream:stream.write(f'start {number}\n')
    report={'cases':{}}
    if number==0:
        report['cases']['default/stock/card']={'passed':True}
        case_completed('default/stock/card',report['cases']['default/stock/card'],Path(path).parent/'accepted/card')
        time.sleep(.05)
    return report


def dependent_task(path,number):
    with Path(path).open('a') as stream:stream.write(f'start {number}\n')
    report={'cases':{str(number):{'passed':True}}}
    case_completed(str(number),report['cases'][str(number)],Path(path).parent/'accepted'/str(number))
    return report


class FailFastTests(unittest.TestCase):
    def test_admitted_loads_can_overlap_without_an_extra_worker(self):
        with tempfile.TemporaryDirectory() as temporary:
            execute_tasks([(temporary,n) for n in range(2)],overlapping_load_task,
                          lambda task,result:None,jobs=2,load_jobs=2,context=get_context('spawn'))
            self.assertEqual(len(list(Path(temporary).glob('[01]'))),2)
        with self.assertRaisesRegex(ValueError,'load_jobs'):
            execute_tasks([],overlapping_load_task,lambda *a:None,jobs=2,load_jobs=3,context=get_context('spawn'))

    def test_abrupt_worker_exit_retains_the_exit_status(self):
        with self.assertRaises(Exception) as failure:
            execute_tasks([()],fatal_task,lambda *args:None,jobs=1,context=get_context('spawn'))
        self.assertIn(139,failure.exception.worker_exitcodes.values())

    def test_theme_controls_unlock_only_their_own_dependents(self):
        with tempfile.TemporaryDirectory() as temporary:
            path=Path(temporary)/'started';accepted=set()
            def ready(task):return task[1]%2==0 or str(task[1]-1) in accepted
            def accept(task,part):
                for key in part['cases']:
                    accepted.add(key)
                    with path.open('a') as stream:stream.write('accepted '+key+'\n')
            execute_tasks([(str(path),i) for i in range(4)],dependent_task,accept,
                          jobs=4,context=get_context('spawn'),ready=ready)
            lines=path.read_text().splitlines()
            for parent,child in ((0,1),(2,3)):
                self.assertLess(lines.index(f'accepted {parent}'),lines.index(f'start {child}'))
            self.assertEqual(accepted,{'0','1','2','3'})

    def test_background_failure_aborts_before_any_case_is_admitted(self):
        with tempfile.TemporaryDirectory() as temporary:
            path=Path(temporary)/'started'
            def tick():raise GateDefect('consumer validation failed')
            with self.assertRaisesRegex(GateDefect,'consumer validation failed'):
                execute_tasks([(str(path),0)],dependent_task,lambda *args:None,
                              jobs=1,context=get_context('spawn'),tick=tick)
            self.assertFalse(path.exists())

    def test_zero_capacity_waits_for_validation_reservation_to_be_released(self):
        with tempfile.TemporaryDirectory() as temporary:
            path=Path(temporary)/'started';ticks=0
            def tick():
                nonlocal ticks
                ticks+=1
            execute_tasks([(str(path),0)],dependent_task,lambda *args:None,
                          jobs=1,context=get_context('spawn'),tick=tick,capacity=lambda:0 if ticks<3 else 1)
            self.assertGreaterEqual(ticks,3)
            self.assertTrue(path.exists())

    def test_remaining_workers_start_only_after_stock_card_is_accepted(self):
        with tempfile.TemporaryDirectory() as temporary:
            path=Path(temporary)/'started'
            def accept(task,part):
                if 'default/stock/card' in part.get('cases',{}):
                    with path.open('a') as stream:stream.write('accepted card\n')
            execute_tasks([(str(path),i) for i in range(3)],preflight_task,accept,
                          jobs=3,context=get_context('spawn'),release_after_stock_card=True)
            lines=path.read_text().splitlines()
            self.assertEqual(lines[0],'start 0')
            self.assertLess(lines.index('accepted card'),lines.index('start 1'))
            self.assertLess(lines.index('accepted card'),lines.index('start 2'))
    def test_three_workers_serialize_loads_before_parallel_case_work(self):
        with tempfile.TemporaryDirectory() as temporary:
            path=Path(temporary)/'loads'
            execute_tasks([(str(path),n) for n in range(3)],load_task,lambda task,result:None,
                          jobs=3,context=get_context('spawn'))
            lines=path.read_text().splitlines()
            self.assertEqual(len(lines),6)
            for start,end in zip(lines[::2],lines[1::2]):
                self.assertEqual(start.split()[0],'start');self.assertEqual(end.split()[0],'end')
                self.assertEqual(start.split()[1],end.split()[1])
    def test_first_infrastructure_error_and_stock_failure_abort(self):
        for result,stock in [({'passed':False,'failure_kind':'infrastructure','error':'filesystem'},False),
                             ({'passed':False,'failure_kind':'hang','error':'hang'},False),
                             ({'passed':False,'error':'bad band'},True)]:
            with self.subTest(result=result),self.assertRaises(GateDefect):
                FailurePolicy().observe('theme/stock/card',result,stock_control=stock)

    def test_repeated_visual_failures_collect_without_stopping(self):
        policy=FailurePolicy()
        for index in range(6):
            policy.observe(str(index),{'passed':False,'failure_kind':'cursor','error':'bad band'},stock_control=True)

    def test_cached_failed_control_still_aborts(self):
        with self.assertRaisesRegex(GateDefect,'invariant'):
            FailurePolicy().observe('default/stock/card',{'passed':False,'cache_hit':True},stock_control=True)

    def test_deadline_kills_worker_and_reports_gate_defect(self):
        with tempfile.TemporaryDirectory() as temporary:
            receipt=Path(temporary)/'wall.json'
            source=('import time;from fail_fast import CaseDeadline;'
                    'deadline=CaseDeadline(.1,'+repr(str(receipt))+',"stock/card");'
                    'deadline.__enter__();time.sleep(10)')
            start=time.monotonic()
            result=subprocess.run([sys.executable,'-c',source],capture_output=True,text=True,
                                  env=dict(os.environ,PYTHONPATH=str(HERE)),timeout=3)
            self.assertEqual(result.returncode,87)
            self.assertLess(time.monotonic()-start,3)
            data=json.loads(receipt.read_text())
            self.assertEqual(data['failure_kind'],'hang')
            self.assertIn('Hang',data['error'])

    def test_success_cancels_deadline(self):
        with tempfile.TemporaryDirectory() as temporary:
            receipt=Path(temporary)/'wall.json'
            with CaseDeadline(.1,receipt,'case'):pass
            time.sleep(.15)
            self.assertFalse(receipt.exists())

    def test_unwritable_receipt_cannot_disable_the_hard_stop(self):
        with tempfile.TemporaryDirectory() as temporary:
            blocker=Path(temporary)/'file';blocker.write_text('not a directory')
            source=('import time;from fail_fast import CaseDeadline;'
                    'deadline=CaseDeadline(.1,'+repr(str(blocker/'wall.json'))+',"case");'
                    'deadline.__enter__();time.sleep(10)')
            result=subprocess.run([sys.executable,'-c',source],capture_output=True,text=True,
                                  env=dict(os.environ,PYTHONPATH=str(HERE)),timeout=3)
            self.assertEqual(result.returncode,86)
            self.assertIn('INFRASTRUCTURE FAIL',result.stderr)

    def test_scheduler_does_not_admit_successor_after_error(self):
        with tempfile.TemporaryDirectory() as temporary:
            path=Path(temporary)/'started'
            def accept(task,result):raise GateDefect('first control failed')
            with self.assertRaises(GateDefect):
                execute_tasks([(str(path),i) for i in range(5)],write_task,accept,
                              jobs=1,context=get_context('spawn'))
            self.assertEqual(path.read_text(),'0\n')

    def test_reusable_worker_collects_every_visual_failure_before_returning(self):
        with tempfile.TemporaryDirectory() as temporary:
            path=Path(temporary)/'started';policy=FailurePolicy();observed=set()
            def accept(task,part):
                for key,result in part['cases'].items():
                    if key not in observed:
                        observed.add(key);policy.observe(key,result)
            execute_tasks([(str(path),i) for i in range(3)],reusable_task,accept,
                          jobs=1,context=get_context('spawn'))
            self.assertEqual(path.read_text(),'0\n1\n2\n3\n4\n5\n')

    def test_parallel_stock_failure_stops_every_worker_before_its_next_case(self):
        with tempfile.TemporaryDirectory() as temporary:
            path=Path(temporary)/'started';policy=FailurePolicy()
            def accept(task,part):
                for key,result in part['cases'].items():
                    policy.observe(key,result,stock_control=True)
            with self.assertRaisesRegex(GateDefect,'invariant'):
                execute_tasks([(str(path),i) for i in range(5)],reusable_task,accept,
                              jobs=3,context=get_context('spawn'))
            started={int(n) for n in path.read_text().splitlines()}
            self.assertTrue(started)
            self.assertLessEqual(started,{0,2,4})


if __name__=='__main__':unittest.main()
