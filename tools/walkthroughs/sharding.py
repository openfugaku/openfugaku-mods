"""Opt-in `run --shard I/N`: this process's stable share of the selected guides.

A guide belongs to the shard `sha256(root guide name) % N + 1`, where the root is
the first guide of its prerequisite chain (the guide the chain resumes from), so a
guide and every guide that resumes from it always land in one shard, and the shards
together cover every selected guide exactly once. The hash depends only on the guide
name, never on the machine, the order or the other guides, so shards can run on
different machines at different times and are merged afterwards
(`python -m tools.dev.merge_walkthrough_results`).

A sharded run is a targeted run: like `--only` it is not graded against the release
scorecard, and it writes `shard-<I>of<N>.json` into the run's output directory:

    {"schema": 1, "target": ..., "mode": ..., "shard": I, "of": N,
     "guides": {"mod/file/function": "pass" | "fail" | "not-run", ...}, "failure": null | text}
"""
import hashlib
import json
from pathlib import Path

SCHEMA = 1


def parse(value):
    """`I/N` with 1 <= I <= N, as (I, N)."""
    try:
        index, count = (int(part) for part in value.split('/'))
    except ValueError:
        raise ValueError(f'--shard {value!r}: expected I/N, for example 2/4') from None
    if not 1 <= index <= count:
        raise ValueError(f'--shard {value}: the shard must be between 1 and {count}')
    return index, count


def root_of(name, chains):
    """The first guide of `name`'s prerequisite chain, or itself."""
    chain = chains.get(name) or []
    return chain[0][0] if chain else name


def shard_of(root, count):
    """The 1-based shard a root guide belongs to."""
    return int(hashlib.sha256(root.encode()).hexdigest(), 16) % count + 1


def select(names, chains, index, count):
    """The names (kept in order) whose chain root belongs to shard `index` of `count`."""
    return [name for name in names if shard_of(root_of(name, chains), count) == index]


def result(target, mode, shard, items, failures, failure=None):
    """The shard record: pass/fail per executed guide, from the runner's failure lines `name: error`."""
    names = [name for name, _ in items]
    failed = {name for name in names if any(line.startswith(name + ':') or line == name for line in failures)}
    unexplained = [line for line in failures if not any(line.startswith(name + ':') or line == name for name in names)]
    # A run-level error or a failure no guide owns (a dead worker) leaves the other guides unknown.
    unknown = bool(failure or unexplained)
    failure = '; '.join(filter(None, [failure, *unexplained]))
    guides = {name: 'fail' if name in failed else ('not-run' if unknown else 'pass') for name in names}
    return dict(schema=SCHEMA, target=target, mode=mode, shard=shard[0], of=shard[1], guides=guides,
                failure=failure or None)


def write(output, record):
    output = Path(output)
    output.mkdir(parents=True, exist_ok=True)
    path = output / f"shard-{record['shard']}of{record['of']}.json"
    temporary = path.with_name('.' + path.name + '.tmp')
    temporary.write_text(json.dumps(record, indent=1, sort_keys=True) + '\n')
    temporary.replace(path)
    return path
