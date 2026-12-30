"""Collect visual defects; stop only invalid execution and measured hangs."""
import json
import os
from pathlib import Path
import re
import sys
import threading
import time


class FailurePolicy:
    def observe(self,key,result,*,stock_control=False):
        from decomp.mods.lib.menu.tests.conformance.fail_fast import GateDefect
        if result.get('passed'):return
        kind=result.get('failure_kind','invariant' if stock_control else 'conformance')
        if kind in ('infrastructure','emulator','invariant','hang'):
            raise GateDefect(f'{key}: {kind}: {result.get("error",result.get("failure_signature","invalid execution"))}')


class CaseDeadline:
    """Warn at the wall allowance; exit only at five times the measured mean."""
    def __init__(self,seconds,path,key,*,mean_seconds=None):
        if seconds<=0 or (mean_seconds is not None and mean_seconds<=0):raise ValueError('Deadline times must be positive')
        self.seconds=seconds;self.path=Path(path);self.key=key
        self.mean=mean_seconds or seconds;self.hard_seconds=5*self.mean
        self.measured=mean_seconds is not None
        self.stop=threading.Event();self.start=time.monotonic()
        self.thread=threading.Thread(target=self._watch,daemon=True)
        self.warning=None

    def __enter__(self):
        self.thread.start();return self

    def _write(self,path,result):
        path.parent.mkdir(parents=True,exist_ok=True)
        temporary=path.with_suffix('.tmp')
        temporary.write_text(json.dumps(result,indent=2)+'\n');temporary.replace(path)

    def _receipt(self,kind):
        return dict(passed=None if kind=='wall-overrun' else False,failure_kind=kind,case=self.key,
                    seconds=time.monotonic()-self.start,warning_seconds=self.seconds,
                    mean_seconds=self.mean,mean_source='recorded cases' if self.measured else 'unmeasured wall allowance',
                    hang_seconds=self.hard_seconds,error=('Wall warning' if kind=='wall-overrun' else 'Hang')+
                    f': case exceeds {self.seconds if kind=="wall-overrun" else self.hard_seconds:g}s')

    def _watch(self):
        first=min(self.seconds,self.hard_seconds)
        if self.stop.wait(first):return
        if self.seconds<self.hard_seconds:
            self.warning=self._receipt('wall-overrun')
            safe=re.sub('[^a-zA-Z0-9_-]','-',self.key)
            try:self._write(self.path.with_name('wall-warning-'+safe+'.json'),self.warning)
            except Exception as error:
                print(f'INFRASTRUCTURE FAIL writing wall warning: {error}',file=sys.stderr,flush=True)
                os._exit(86)
            print(self.key+': '+self.warning['error'],file=sys.stderr,flush=True)
            if self.stop.wait(self.hard_seconds-first):return
        result=self._receipt('hang')
        try:self._write(self.path,result)
        except Exception as error:
            print(f'INFRASTRUCTURE FAIL writing hang receipt: {error}',file=sys.stderr,flush=True)
        finally:
            print(self.key+': '+result['error'],file=sys.stderr,flush=True)
            os._exit(87)

    def __exit__(self,*exception):
        self.stop.set();self.thread.join()


def recorded_case_means(root,identity,profile,*,limit=24):
    """Use actual uncached case times from recent reports of this native profile."""
    from statistics import fmean
    values={}
    reports=sorted(Path(root).glob('*/report.json'),key=lambda p:p.stat().st_mtime,reverse=True)
    for path in reports[:limit]:
        try:report=json.loads(path.read_text())
        except (OSError,ValueError):continue
        checkpoint=report.get('checkpoint',{})
        if checkpoint.get('identity')!=identity or checkpoint.get('profile')!=profile:continue
        for key,result in report.get('cases',{}).items():
            seconds=result.get('render_seconds',result.get('seconds',0))
            if result.get('passed') and not result.get('cache_hit') and seconds>0:
                values.setdefault(key,[]).append(seconds)
        del report
    return {key:{'mean_seconds':fmean(samples),'samples':len(samples)} for key,samples in values.items()}
