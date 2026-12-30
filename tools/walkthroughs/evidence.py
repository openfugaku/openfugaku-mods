"""How much a walkthrough run keeps on disk.

``lean`` (the default for targeted quick ``run --only`` recordings) writes
only what decides PASS or FAIL. A passing guide's directory shrinks to a small
``guide.json`` (identity, ``passed`` and its CPU summary) once its own
children have finished, and the run removes those records and empty directories
when it ends. A failing guide keeps everything it
recorded: screenshots, poster, ``guide.json`` with steps, error and traceback,
and any files the guide wrote itself. Lean runs also skip the per-step
``guide.json`` rewrites and ``performance.json`` (the top-CPU table is still
printed).

``full`` keeps every file, as before: ``run --evidence full`` or
``FUJIMOD_EVIDENCE=full``. The ``run`` command chooses the level and exports it
(``resolve``); library callers that never chose one (profile, stock runner,
tests) keep full behavior. An integration run (``--mode integration``), a
run without ``--only`` (the release scorecard), a ``--video`` run (docs and
site media) and native qualification records need the passing guides' evidence
to grade or publish, so they always use ``full``. Builds record
``firmware/*/progress`` stage results only under ``full``.
"""
from tools.walkthroughs.card_json import card_json
import json
import os
import shutil
from pathlib import Path

ENV = 'FUJIMOD_EVIDENCE'
LEVELS = ('lean', 'full')
# Marks a pass record this module shrank; only these are removed at the end.
MARK = 'lean'


def level():
    value = os.environ.get(ENV, '').strip().lower() or 'lean'
    if value not in LEVELS:
        raise ValueError(f'{ENV} must be one of {", ".join(LEVELS)}, not {value!r}')
    return value


def full():
    return level() == 'full'


def lean_run():
    """True only once a run chose lean; library callers keep their reports."""
    return os.environ.get(ENV, '').strip().lower() == 'lean'


def resolve(requested, *, only, video=False, mode='quick'):
    """The run's level, exported so workers inherit it.

    Returns (level, reason) where reason explains a forced ``full``."""
    chosen = requested or level()
    reason = None
    if chosen != 'full':
        if not only:
            chosen, reason = 'full', 'a run without --only grades the scorecard from every guide\'s evidence'
        elif mode != 'quick':
            chosen, reason = 'full', f'{mode} runs keep the evidence a release check reads'
        elif video:
            chosen, reason = 'full', '--video records docs and site media'
    os.environ[ENV] = chosen
    return chosen, reason


def performance_summary(performance):
    """The fields stage.guide_cost reads, without per-device detail."""
    if not isinstance(performance, dict):
        return None
    spans = [row for row in performance.get('spans') or () if row.get('kind') in ('guide', 'wait')]
    memory = performance.get('memory') or {}
    keep = ('sampled_run_peak_footprint_bytes', 'footprint_bytes',
            'sampled_run_peak_rss_bytes', 'process_peak_rss_bytes')
    return dict(elapsed_ns=performance.get('elapsed_ns', 0),
                process_cpu_seconds=performance.get('process_cpu_seconds'),
                thread_cpu_seconds=performance.get('thread_cpu_seconds'),
                spans=spans, waits=performance.get('waits') or [],
                memory={k: memory[k] for k in keep if k in memory})


def shrink_pass(directory):
    """Replace a passing guide's recorded files with its small pass record."""
    directory = Path(directory)
    path = directory/'guide.json'
    try:
        report = card_json(path.read_bytes())
    except (OSError, ValueError):
        return False
    if not isinstance(report, dict) or report.get('passed') is not True:
        return False
    record = {k: report[k] for k in ('schema', 'identity', 'title', 'role', 'feature') if k in report}
    record.update(passed=True, evidence=MARK, steps=len(report.get('steps') or ()),
                  performance=performance_summary(report.get('performance')))
    for child in directory.iterdir():
        if child.is_dir() and not child.is_symlink():
            # A nested directory is another guide's output only when it holds
            # its own guide.json; everything else is this guide's media.
            if (child/'guide.json').exists():
                continue
            shutil.rmtree(child)
        elif child.name != 'guide.json':
            child.unlink()
    temporary = directory/'.guide.json.tmp'
    temporary.write_text(json.dumps(record, separators=(',', ':'))+'\n')
    os.replace(temporary, path)
    return True


def _remove_empty_parents(path, stop):
    path, stop = Path(path), Path(stop)
    while path != stop and path.is_relative_to(stop):
        try:
            path.rmdir()
        except OSError:
            return
        path = path.parent


def finish(output):
    """End of a lean run: drop pass records; returns the guides kept on disk.

    The kept guides are failures (or results this run did not shrink, such as
    an earlier full run's). Empty output directories are removed."""
    output = Path(output)
    if not output.is_dir():
        return []
    from .reports import reports
    kept = []
    for path in sorted(reports(output), key=lambda p: len(p.parts), reverse=True):
        relative = path.relative_to(output)
        try:
            report = card_json(path.read_bytes())
        except (OSError, ValueError):
            kept.append(str(relative.parent))
            continue
        if isinstance(report, dict) and report.get('evidence') == MARK and report.get('passed') is True:
            path.unlink()
            _remove_empty_parents(path.parent, output)
        else:
            kept.append(str(relative.parent))
    if not kept:
        _remove_empty_parents(output, output.parent)
    return sorted(kept)
