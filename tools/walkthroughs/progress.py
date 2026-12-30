"""One line per finished guide: emulation speed against the camera, and an ETA."""
from datetime import datetime, timedelta
import time

TICKS_PER_SECOND = 12_000_000

def duration(seconds):
    seconds = int(round(seconds))
    hours, rest = divmod(seconds, 3600)
    minutes, seconds = divmod(rest, 60)
    return f'{hours}h {minutes:02d}m' if hours else f'{minutes}m {seconds:02d}s' if minutes else f'{seconds}s'


class Progress:
    """Camera seconds are emulated guest time; 1.0x means as fast as the camera."""

    def __init__(self, total, *, clock=time.monotonic, now=datetime.now):
        self.total, self.done, self.clock, self.now = total, 0, clock, now
        self.started = clock()
        self.camera = self.cpu = 0.0

    def finished(self, performance=None):
        self.done += 1
        parts = [f'[{self.done}/{self.total}]']
        if performance is not None:
            guide = next((row for row in performance.get('spans') or []
                          if row.get('kind') == 'guide'), {})
            camera = guide.get('ticks', 0) / TICKS_PER_SECOND
            cpu = performance.get('process_cpu_seconds') or 0.0
            wall = performance.get('elapsed_ns', 0) / 1e9
            if camera is not None:
                self.camera += camera
                parts.append(f'camera {camera:.1f} s')
            parts.append(f'CPU {cpu:.1f} s, wall {wall:.1f} s')
            self.cpu += cpu
            if camera:
                parts.append(f'speed {camera / cpu:.2f}x CPU, {camera / wall:.2f}x wall' if cpu and wall else '')
        elapsed = self.clock() - self.started
        if self.camera and elapsed:
            parts.append(f'run {self.camera:.0f} camera s in {duration(elapsed)} ({self.camera / elapsed:.2f}x wall)')
        left = self.total - self.done
        if left and self.done:
            eta = elapsed / self.done * left
            finish = (self.now() + timedelta(seconds=eta)).strftime('%-I:%M %p')
            parts.append(f'ETA {duration(eta)} (~{finish})')
        return ' · '.join(part for part in parts if part)
