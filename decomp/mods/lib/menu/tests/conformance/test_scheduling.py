"""Scheduling cannot drop cases, bypass controls or reset a pool lifetime."""
from types import SimpleNamespace
import sys,unittest
from threading import Barrier,Lock
from decomp.mods.lib.menu.tests.conformance.scheduling import shooting_batches,task_priority,build_fixtures


class SchedulingTests(unittest.TestCase):
    def test_static_builds_overlap_in_pairs_and_retain_every_fixture(self):
        barrier=Barrier(2);lock=Lock();active=0;peak=0
        def build_one(fixture):
            nonlocal active,peak
            with lock:active+=1;peak=max(peak,active)
            barrier.wait(timeout=3)
            with lock:active-=1
            return str(fixture)
        fixtures=[False,True,'pool','recipes']
        self.assertEqual(build_fixtures(fixtures,build_one),{key:str(key) for key in fixtures})
        self.assertEqual(peak,2)

    def test_static_build_failure_propagates(self):
        def build_one(fixture):
            if fixture=='pool':raise RuntimeError('build failed')
            return fixture
        with self.assertRaisesRegex(RuntimeError,'build failed'):
            build_fixtures([False,True,'pool','recipes'],build_one)

    def test_balanced_batches_keep_every_case_once_and_reuse_board_for_multiple_cases(self):
        cases=[(True,n) for n in ('movie-setup','custom-back','q-fn','q-cancel','random')]
        means={f'default/mod/{n}':{'mean_seconds':s} for (_,n),s in zip(cases,(23,11,12,12,30))}
        batches=shooting_batches('default',cases,means)
        self.assertEqual(sorted(sum(batches,[])),sorted(cases))
        costs=[sum(means[f'default/mod/{n}']['mean_seconds'] for _,n in b) for b in batches]
        self.assertLessEqual(max(costs),48)
        self.assertTrue(all(len(b)>1 for b in batches))

    def task(self,theme,mod,family,case,seconds):
        options=SimpleNamespace(task_cases=[(mod,case)],prefix_kind=family,task_id=theme,
            case_means={f"{theme}/{'mod' if mod else 'stock'}/{case}":{'mean_seconds':seconds}})
        return theme,options

    def test_longer_later_theme_runs_before_shorter_earlier_theme(self):
        short=self.task('default',True,'card','card',10)
        long=self.task('eva01',True,'setup','setup',30)
        self.assertEqual(sorted([short,long],key=task_priority),[long,short])

    def test_stock_preflight_remains_ahead_of_long_mod_cases(self):
        stock=self.task('default',False,'card','card',10)
        mod=self.task('eva01',True,'edit','dynamic',225)
        self.assertEqual(sorted([mod,stock],key=task_priority),[stock,mod])

    def test_full_pool_lifetime_remains_one_unmodified_case(self):
        cases=[(True,'dynamic')]
        self.assertEqual(shooting_batches('default',cases,{}),[cases])


if __name__=='__main__':unittest.main()
