"""Stop invalid gates; deadlines also cover native calls that never return."""
from __future__ import annotations

from concurrent.futures import FIRST_COMPLETED, ProcessPoolExecutor, wait
from contextlib import contextmanager
import json
import os
from pathlib import Path
import re
from queue import Empty
import sys
import threading
import time


from decomp.mods.lib.menu.tests.conformance.collection_policy import FailurePolicy,CaseDeadline


class GateDefect(RuntimeError):
    pass


_PROGRESS=None
_LOAD_LOCK=None


def _set_progress(queue,load_lock):
    global _PROGRESS,_LOAD_LOCK
    _PROGRESS=queue
    _LOAD_LOCK=load_lock


@contextmanager
def load_slot():
    """Bound strict load/capture to the supervisor's admitted load slots."""
    if _LOAD_LOCK is None:
        yield
    else:
        with _LOAD_LOCK:yield


def case_completed(key,result,acknowledgment):
    """Inspect each case before a reusable worker begins its next case."""
    if _PROGRESS is None:return
    acknowledgment=Path(acknowledgment)
    _PROGRESS.put(({'cases':{key:result}},str(acknowledgment)))
    while not acknowledgment.exists():time.sleep(.01)


def failure_signature(result):
    # Paths, case names, counters and elapsed times do not distinguish the
    # same failed invariant. Keep the error category and invariant wording.
    error=result.get('failure_signature') or result.get('error') or 'invariant failure'
    error=re.sub(r'(?:/[^\s\'\"]+)+', '<path>', str(error))
    error=re.sub(r'\b(?:0x[0-9a-fA-F]+|\d+(?:\.\d+)?)\b', '#', error)
    return result.get('failure_kind','conformance')+':'+error


def stop_pool(pool):
    """Do not let executor cleanup wait for other invalid native cases."""
    processes=list((getattr(pool,'_processes',None) or {}).values())
    from decomp.mods.lib.menu.tests.conformance.memory import terminate_descendants
    for process in processes:
        if process.is_alive():
            terminate_descendants(process.pid)
            process.terminate()
    for process in processes:
        process.join(timeout=1)
        if process.is_alive():process.kill()
    pool.shutdown(wait=True,cancel_futures=True)


def execute_tasks(tasks,worker,accept,*,jobs,context,release_after_stock_card=False,
                  ready=None,tick=None,capacity=None,on_admit=None,load_jobs=1):
    """Admit at most jobs tasks, inspecting each result before admitting more."""
    if not 1<=load_jobs<=jobs:raise ValueError('load_jobs must be 1..jobs')
    progress=context.Queue()
    load_lock=context.BoundedSemaphore(load_jobs)
    pool=ProcessPoolExecutor(max_workers=jobs,mp_context=context,max_tasks_per_child=1,
                             initializer=_set_progress,initargs=(progress,load_lock))
    pending={};remaining=list(tasks);tracked_processes={}
    def admit():
        for index,task in enumerate(remaining):
            if ready is None or ready(task):
                remaining.pop(index)
                if on_admit is not None:on_admit(task)
                pending[pool.submit(worker,*task)]=task
                tracked_processes.update(getattr(pool,'_processes',None) or {})
                return True
        return False
    def refill():
        limit=min(jobs,capacity() if capacity is not None else jobs)
        if waiting_for_card:limit=min(limit,1)
        while len(pending)<limit and admit():pass
    try:
        waiting_for_card=release_after_stock_card
        if tick is not None:tick()
        refill()
        while pending or remaining:
            if tick is not None:tick()
            refill()
            if not pending:
                if capacity is not None and capacity()==0:
                    time.sleep(.05)
                    continue
                raise GateDefect('No ready task fits admission; unresolved stock-control dependency')
            done,_=wait(pending,timeout=.05,return_when=FIRST_COMPLETED)
            while True:
                try:part,acknowledgment=progress.get_nowait()
                except Empty:break
                accept(None,part)
                path=Path(acknowledgment);path.parent.mkdir(parents=True,exist_ok=True)
                path.write_bytes(b'accepted\n')
                if waiting_for_card and any(key.endswith('/stock/card') and value.get('passed')
                                           for key,value in part.get('cases',{}).items()):
                    waiting_for_card=False
                    refill()
            # Inspect every already-completed task before starting another.
            for future in done:
                task=pending.pop(future)
                accept(task,future.result())
            refill()
    except BaseException as error:
        processes=list(tracked_processes.values())
        stop_pool(pool)
        error.worker_exitcodes={process.pid:process.exitcode for process in processes}
        raise
    else:pool.shutdown(wait=True)
    finally:
        progress.close();progress.join_thread()
