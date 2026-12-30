"""Process footprint admission and fail-closed limits for native workers.

Python heap statistics omit the Rust/Unicorn engines and mapped DRAM. On
macOS use proc_pid_rusage's physical footprint (also reported by footprint).
On Linux use resident memory from /proc. No emulator state is changed.
"""
from __future__ import annotations

import ctypes
import hashlib
import json
import os
from pathlib import Path
import resource
import signal
import subprocess
import sys
import threading
import time

MIB = 1024**2
RESERVE = 192*MIB
MIN_WORKER = 1024*MIB
UNMEASURED_WORKER = 1536*MIB


class MemoryBudgetError(RuntimeError):
    pass


def batch_peak(task_id, report):
    """Serial prefix exports cannot reserve parallel case-batch slots."""
    memory=report.get('memory') or {}
    return 0 if task_id.endswith('-prefix') or memory.get('error') else memory.get('peak_bytes',0)


def phase_peaks(batches, preparation, parent, jobs):
    """Preparation is serial; only case batches consume parallel slots."""
    batch=max((m['peak_bytes'] for m in batches),default=0)
    parallel=max((m['peak_bytes']*m.get('admitted_jobs',jobs)+m.get('other_process_reserve_bytes',0)
                  for m in batches),default=0)
    prep=preparation['peak_bytes'] if preparation else 0
    return {'per_case_batch_peak_bytes':batch,'preparation_peak_bytes':prep,
            'per_worker_peak_bytes':max(batch,prep),
            'total_peak_upper_bound_bytes':parent['peak_bytes']+max(prep,parallel)}


if sys.platform == 'darwin':
    class Usage(ctypes.Structure):
        # Darwin sys/resource.h: rusage_info_v0, ABI selected with flavor 0.
        _fields_ = [('uuid', ctypes.c_ubyte*16), ('values', ctypes.c_uint64*10)]
    _libproc = ctypes.CDLL('/usr/lib/libproc.dylib')
    _libproc.proc_pid_rusage.argtypes = [ctypes.c_int, ctypes.c_int, ctypes.c_void_p]
    _libproc.proc_pid_rusage.restype = ctypes.c_int


def footprint(pid=None):
    pid = os.getpid() if pid is None else pid
    if sys.platform == 'darwin':
        usage = Usage()
        if _libproc.proc_pid_rusage(pid, 0, ctypes.byref(usage)):
            raise MemoryBudgetError(f'Cannot measure physical footprint of PID {pid}')
        return usage.values[7]
    if sys.platform.startswith('linux'):
        fields = Path(f'/proc/{pid}/status').read_text().splitlines()
        return int(next(s for s in fields if s.startswith('VmRSS:')).split()[1])*1024
    raise MemoryBudgetError('Memory accounting requires Darwin or Linux')


def descendant_pids(pid):
    lines=subprocess.check_output(['ps','-axo','pid=,ppid='],text=True).splitlines()
    children={}
    for line in lines:
        child,parent=map(int,line.split());children.setdefault(parent,[]).append(child)
    result=[];pending=list(children.get(pid,()))
    while pending:
        child=pending.pop();result.append(child);pending.extend(children.get(child,()))
    return result


def terminate_descendants(pid):
    for child in reversed(descendant_pids(pid)):
        try:os.kill(child,signal.SIGKILL)
        except ProcessLookupError:pass


def process_tree_footprint(pid):
    value=footprint(pid)
    for child in descendant_pids(pid):
        try:value+=footprint(child)
        except (MemoryBudgetError,FileNotFoundError,ProcessLookupError):pass
    return value


def recorded_family_peaks(root,identity):
    """Use complete or interrupted reports only for the exact emulator identity."""
    peaks={};reports=[]
    for path in sorted(Path(root).glob('*/report.json')):
        try:
            report=json.loads(path.read_text())
            if not isinstance(report,dict) or not isinstance(report.get('checkpoint'),dict):continue
            if report.get('checkpoint',{}).get('identity')!=identity:continue
            used=False
            for receipt in path.parent.glob('workers/*/memory.json'):
                data=json.loads(receipt.read_text())
                if data.get('error') or not receipt.parent.name.endswith('-family'):continue
                family=receipt.parent.name.rsplit('-',2)[-2]
                peaks[family]=max(peaks.get(family,0),data['peak_bytes']);used=True
            if used:reports.append(str(path))
        except (OSError,ValueError,KeyError):continue
    return {'family_peak_bytes':peaks,'reports':reports}


def available_memory():
    if sys.platform.startswith('linux'):
        fields = Path('/proc/meminfo').read_text().splitlines()
        return int(next(s for s in fields if s.startswith('MemAvailable:')).split()[1])*1024
    if sys.platform == 'darwin':
        text = subprocess.check_output(['vm_stat'], text=True)
        page = int(text.split('page size of ')[1].split(' bytes')[0])
        values = {s.split(':')[0]: int(s.split(':')[1].strip().rstrip('.'))
                  for s in text.splitlines()[1:] if ':' in s}
        # Inactive pages are reclaimable; wired/active/compressed pages are
        # unavailable. Purgeable pages overlap other counts and are excluded.
        return page*sum(values.get(k, 0) for k in
                        ('Pages free', 'Pages inactive', 'Pages speculative'))
    return os.sysconf('SC_AVPHYS_PAGES')*os.sysconf('SC_PAGE_SIZE')


def admission(jobs, cap, available, measured_peak=0,*,host_reserve=512*MIB):
    if host_reserve<0:raise MemoryBudgetError('Host reserve must be nonnegative')
    budget = min(cap, max(0, available-host_reserve))
    reservation = max(MIN_WORKER if measured_peak else UNMEASURED_WORKER, int(measured_peak*1.05))
    allowed = max(0, (budget-RESERVE)//reservation)
    if jobs > allowed:
        raise MemoryBudgetError(
            f'--jobs {jobs} refused: {budget/MIB:.0f} MiB available budget, '
            f'{reservation/MIB:.0f} MiB reserved per worker, {RESERVE/MIB:.0f} MiB parent; '
            f'at most {allowed} worker(s). Use the default or increase --memory-budget-mib.')
    return dict(jobs=jobs, budget_bytes=budget, available_bytes=available,
                worker_limit_bytes=(budget-RESERVE)//jobs, parent_reserve_bytes=RESERVE,
                parent_limit_bytes=RESERVE,
                measured_previous_peak_bytes=measured_peak, reservation_bytes=reservation,
                host_reserve_bytes=host_reserve,
                metric='physical footprint' if sys.platform == 'darwin' else 'RSS')


def bounded_admission(requested,cap,available,measured_peak,*,host_reserve=512*MIB):
    """Refuse excess slots while retaining the largest safe worker count."""
    refusal=None
    for jobs in range(requested,0,-1):
        try:
            plan=admission(jobs,cap,available,measured_peak,host_reserve=host_reserve)
            return dict(plan,requested_jobs=requested,reduction_reason=refusal)
        except MemoryBudgetError as error:
            refusal=str(error)
    raise MemoryBudgetError(refusal or 'No worker fits the memory budget')


def case_admission(requested,cap,available,measured_peak,*,active_phase_bytes=0,active_phase_reserve=0,host_reserve=512*MIB):
    """Free RAM already excludes our admitted validation process trees.

    Add only their measured current footprint to the total working budget,
    then reserve their full hard limits. Case guards use the measured slot
    size rather than an inflated share of all remaining machine memory.
    """
    plan=bounded_admission(requested,cap,available+active_phase_bytes,measured_peak,host_reserve=host_reserve)
    limit=plan['reservation_bytes']
    capacity=max(0,min(plan['jobs'],(plan['budget_bytes']-RESERVE-active_phase_reserve)//limit))
    return dict(plan,worker_limit_bytes=limit,free_bytes=available,
                active_phase_bytes=active_phase_bytes,active_phase_reserve_bytes=active_phase_reserve,
                initial_capacity=capacity)


def background_admission(cap,available,*,unit=True,consumers=False,host_reserve=512*MIB):
    """Preparation and validation need different process-tree hard limits."""
    budget=min(cap,max(0,available-host_reserve))
    limits={'preparation':min(2048*MIB,budget-RESERVE)}
    if unit:limits['unit']=min(1536*MIB,budget-RESERVE)
    if consumers:limits['consumers']=min(4096*MIB,budget-RESERVE)
    if min(limits.values())<UNMEASURED_WORKER:
        raise MemoryBudgetError('Not enough available RAM for preparation/validation')
    largest=sorted(limits.values(),reverse=True)
    jobs=max(n for n in range(1,len(largest)+1) if sum(largest[:n])+RESERVE<=budget)
    return {'jobs':jobs,'budget_bytes':budget,'phase_limit_bytes':limits,
            'parent_reserve_bytes':RESERVE}


def runtime_memory_key(root, native, *, identity=None, profile=None):
    """Old runtime peaks cannot authorize a new runtime's worker count."""
    if identity is not None:
        # The portable checkpoint contract pins loaded model/code and the
        # native extension. Unrelated experiments and test files are not
        # executed by the REC factory and cannot invalidate its measurements.
        return hashlib.sha256(json.dumps({'identity':identity,'profile':profile,
            'native':native['extension_sha256']},
            sort_keys=True).encode()).hexdigest()
    root=Path(root)
    sources={str(p.relative_to(root)):hashlib.sha256(p.read_bytes()).hexdigest()
             for base in (root/'emulator',root/'fujimod/bindings/python/python/fujimod')
             for p in sorted(base.rglob('*.py'))}
    profile=root/'tools/bringup/configurations/emulator/x70-110-rec/overlays/x70-110-recorded-rec.json'
    sources[str(profile.relative_to(root))]=hashlib.sha256(profile.read_bytes()).hexdigest()
    return hashlib.sha256(json.dumps({'sources':sources,'native':native['extension_sha256']},sort_keys=True).encode()).hexdigest()


class MemoryGuard:
    """Watch during native loads/runs as well as Python work; hard exit on excess.

    A separate worker process is essential: exiting releases even allocations
    not visible to Python GC. The supervisor reports the saved error receipt.
    """
    def __init__(self, limit, path, *, profile=False, source=None,include_children=False):
        self.limit = limit
        self.path = Path(path)
        self.peak = 0
        self.phase = 'start'
        self.profile = profile
        self.source = source
        self.include_children=include_children
        self.points = []
        self.stop = threading.Event()
        self.lock = threading.Lock()
        if profile:
            import tracemalloc
            tracemalloc.start(1)
        self.thread = threading.Thread(target=self._watch, daemon=True)

    def start(self):
        self.mark('start')
        self.thread.start()
        return self

    def _watch(self):
        written=time.monotonic()
        while not self.stop.wait(.25):
            try:
                self.measure()
                if time.monotonic()-written>=2:
                    self.save();written=time.monotonic()
            except BaseException as error:
                self.finish(error=f'Memory monitor failed: {error}')
                terminate_descendants(os.getpid())
                os._exit(86)

    def measure(self):
        value = process_tree_footprint(os.getpid()) if self.include_children else footprint()
        with self.lock:
            self.peak = max(self.peak, value)
        if value > self.limit:
            error = (f'Memory budget exceeded in {self.phase}: PID {os.getpid()} '
                     f'uses {value/MIB:.1f} MiB, limit {self.limit/MIB:.1f} MiB')
            self.finish(error=error)
            print(error, file=sys.stderr, flush=True)
            terminate_descendants(os.getpid())
            os._exit(86)
        return value

    def mark(self, phase):
        self.phase = phase
        point = dict(phase=phase, footprint_bytes=self.measure())
        if self.profile:
            import tracemalloc
            point['python_bytes'], point['python_peak_bytes'] = tracemalloc.get_traced_memory()
            point['python_top'] = [str(s) for s in tracemalloc.take_snapshot().statistics('lineno')[:10]]
        with self.lock:self.points.append(point)
        self.save()

    def save(self, error=None):
        with self.lock:
            data = dict(pid=os.getpid(), metric='physical footprint' if sys.platform == 'darwin' else 'RSS',
                        limit_bytes=self.limit, peak_bytes=self.peak, points=self.points)
            data['includes_descendants']=self.include_children
            if self.source is not None:data['build_source']=self.source
            rss = resource.getrusage(resource.RUSAGE_SELF).ru_maxrss
            data['max_rss_bytes'] = rss if sys.platform == 'darwin' else rss*1024
            if error:data['error'] = error
            self.path.parent.mkdir(parents=True, exist_ok=True)
            temp = self.path.with_suffix('.tmp')
            temp.write_text(json.dumps(data, indent=2)+'\n')
            temp.replace(self.path)
            return data

    def finish(self, error=None):
        self.stop.set()
        if threading.current_thread() is not self.thread and self.thread.is_alive():
            self.thread.join(timeout=1)
        return self.save(error)
