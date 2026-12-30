"""Boot once, checkpoint, fork: run independent jobs in forked children of a warm parent.

Body-independent: it has no walkthrough or camera names.

Two ways to use it:

1. Zygote (works today on every body): the parent imports the harness, loads
   catalogs and plans the run, but does not boot an emulator. Each child boots
   its own board and runs a group of jobs that share a start state (boot once
   per group, resume an in-memory checkpoint for the rest of the group), then
   exits. Imports, catalog loading, planning and the walkthrough planning
   happen once per run instead of once per worker process, children
   run in parallel, and each child's memory returns to the system when it
   exits, so a run of any length never grows.
2. Warm board (needs native fork safety, see below): the parent boots once to
   a known state (REC entry), keeps an in-memory checkpoint and forks a child
   per job; the child restores the checkpoint and runs. Today this crashes the
   children: the native emulator keeps a process-global wgpu context
   (fujimod emulator-gpu surfaces.rs GPU_CONTEXT, a OnceLock) and
   GPU-resident surfaces; the GPU driver's threads and device state do not
   survive fork (wgpu "Out of Memory" / invalid buffer panics in the child,
   SIGSEGV on macOS where Unicorn's MAP_JIT pages also break). Once the
   native layer can drop and rebuild its GPU context and re-upload resident
   surfaces in a child (or exports portable checkpoints that a fresh board in
   any process can import), pattern 2 needs no change here.

API
---
    from tools.walkthroughs.fork_pool import ForkPool

    with ForkPool(children=2) as pool:          # at most 2 children at once
        pool.submit('guide-a', job, arg)         # job(arg) runs in a child
        pool.submit('guide-b', job, other)       # blocks while 2 are running
        ...
    for label, result, error in pool.results:    # in completion order
        ...

- ``ForkPool(children=N)``: N >= 1 concurrent children. ``ForkPool.available()``
  is True on Linux only (macOS children of a warm Unicorn board crash, Windows
  has no fork); callers then run jobs inline.
- ``submit(label, job, *args, **kwargs)``: forks one child now (after waiting
  for a free slot). The child calls ``job(*args, **kwargs)``; its return value
  must be JSON-serializable and small (a few KB). Returns the child pid.
- ``wait()``: block until every child has exited (``__exit__`` calls it).
- ``results``: list of ``(label, result, error)``. ``error`` is None on
  success, else a one-line reason (the exception, or "exited with signal 9"
  when the child died without reporting).
- ``on_result``: optional callback ``(label, result, error)`` run in the parent
  as each child finishes.
- ``warm_imports=True``: each child also reports the modules it imported; the
  parent imports them (errors ignored) before forking the next child, so later
  children start with those modules loaded and compiled instead of importing
  and compiling them again. Use it only when importing a module has no side
  effect that breaks fork (no device, GPU context or thread at import time).

Rules for jobs
--------------
- Fork only from a quiescent parent: no emulator call in progress, no Python
  thread holding a lock the child needs, and (today) no emulator board or GPU
  context created yet. Native helper threads that exist in the parent do not
  exist in the child; a job must not depend on a background thread or device
  context the parent started (start any such service inside the child).
- The child must restore its own start state (checkpoint) before running if
  the parent's emulator has moved on since the checkpoint was taken.
- Children inherit stdout/stderr; print whole lines with flush=True.
- The child leaves through os._exit, so the parent's atexit handlers, buffered
  files and temporary-directory finalizers never run twice.
- Per-process limits (setitimer CPU limits) are not inherited by children;
  set them inside the job.
"""
from tools.walkthroughs.card_json import card_json
import gc
import json
import os
import selectors
import sys
import traceback


class ForkPool:
    def __init__(self, children=1, *, on_result=None, warm_imports=False):
        if type(children) is not int or children < 1:
            raise ValueError('ForkPool needs at least one child slot')
        self.children = children
        self.on_result = on_result
        self.warm_imports = warm_imports
        self.results = []
        self._running = {}  # pid -> [label, read fd, bytes]
        self._selector = selectors.DefaultSelector()

    @staticmethod
    def available():
        """Linux only. macOS children of a warm emulator die with SIGSEGV (the
        JIT's MAP_JIT code pages and per-thread write protection do not survive
        fork), and Windows has no fork."""
        return hasattr(os, 'fork') and sys.platform.startswith('linux')

    def __enter__(self):
        return self

    def __exit__(self, *exc):
        self.wait()
        self._selector.close()
        return False

    def submit(self, label, job, *args, **kwargs):
        while len(self._running) >= self.children:
            self._collect(block=True)
        sys.stdout.flush()
        sys.stderr.flush()
        # Objects created so far are the shared warm image. Freezing them keeps
        # the parent's collector from touching (and copying) their pages in
        # every child.
        gc.freeze()
        read, write = os.pipe()
        pid = os.fork()
        if pid:
            # The parent keeps collecting normally (it frees engines it drops).
            gc.unfreeze()
        if pid == 0:  # child
            os.close(read)
            code = 0
            try:
                loaded = set(sys.modules)
                message = dict(result=job(*args, **kwargs))
                if self.warm_imports:
                    message['modules'] = sorted(set(sys.modules) - loaded)
                payload = json.dumps(message)
            except BaseException as error:  # report and exit; never unwind into the parent's code
                code = 1
                reason = f'{type(error).__name__}: {error}'
                traceback.print_exc()
                payload = json.dumps(dict(error=reason))
            try:
                sys.stdout.flush()
                sys.stderr.flush()
                data = payload.encode()
                while data:
                    data = data[os.write(write, data):]
                os.close(write)
            finally:
                os._exit(code)
        os.close(write)
        os.set_blocking(read, False)
        self._running[pid] = [label, read, bytearray()]
        self._selector.register(read, selectors.EVENT_READ, pid)
        return pid

    def wait(self):
        while self._running:
            self._collect(block=True)

    def _collect(self, *, block):
        """Read child pipes until one child's pipe closes, then reap it."""
        while True:
            for key, _ in self._selector.select(timeout=None if block else 0):
                pid = key.data
                entry = self._running[pid]
                try:
                    chunk = os.read(entry[1], 65536)
                except BlockingIOError:
                    continue
                if chunk:
                    entry[2] += chunk
                    continue
                self._selector.unregister(entry[1])
                os.close(entry[1])
                _, status = os.waitpid(pid, 0)
                del self._running[pid]
                self._finish(entry[0], bytes(entry[2]), status)
                return
            if not block:
                return

    def _finish(self, label, data, status):
        result = error = None
        try:
            message = card_json(data) if data else {}
        except ValueError:
            message = {}
        if 'error' in message:
            error = message['error']
        elif 'result' in message:
            result = message['result']
        if error is None and 'result' not in message:
            if os.WIFSIGNALED(status):
                error = f'child exited with signal {os.WTERMSIG(status)}'
            else:
                error = f'child exited with status {os.waitstatus_to_exitcode(status)} without a result'
        if self.warm_imports:
            import importlib
            for name in message.get('modules', ()):
                if name not in sys.modules and name.isascii() and not name.startswith('__'):
                    try:
                        importlib.import_module(name)
                    except BaseException:  # a module only its child could import: skip it
                        pass
        self.results.append((label, result, error))
        if self.on_result is not None:
            self.on_result(label, result, error)
