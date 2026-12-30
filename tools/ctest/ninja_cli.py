"""Build and run C unit checks described by c-tests.json manifests."""

from __future__ import annotations

import argparse
from collections.abc import Sequence
from concurrent.futures import ThreadPoolExecutor, as_completed
import os
from pathlib import Path
import sys
import time

from decomp.tools.build_progress import phase
from tools.ctest import run as manifest
from tools.ctest.includes import missing_includes, processor_macros
from tools.ctest.ninja import GeneratorPlans, HostBuilder, HostBuildFailure, HostLink, manifest_target


def _build_failure(check: manifest.Check, error: Exception, started: float) -> manifest.CheckResult:
    return manifest.CheckResult(check, False, time.monotonic() - started, build_output=str(error))


def _status(result: manifest.CheckResult) -> str:
    check, duration = result.check.name, result.duration
    if result.ok:
        return f"PASS {check} ({duration:.2f}s)"
    if result.build_output:
        return f"FAIL {check} (build, {duration:.2f}s)"
    return f"FAIL {check} (test exit {result.exit_code}, {duration:.2f}s)"


def _report(result: manifest.CheckResult) -> None:
    print(_status(result), file=sys.stdout if result.ok else sys.stderr)


def _explain(result: manifest.CheckResult) -> None:
    """Print a failure's output after the summary, where any log tail shows it."""
    print(_status(result), file=sys.stderr)
    print(result.build_output or result.test_output, file=sys.stderr)


def main(argv: Sequence[str]) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "paths", nargs="*",
        help=f"files or directories to search for {manifest.MANIFEST_NAME}; default: the repository",
    )
    parser.add_argument("--cc", help="host C compiler (default: $CC or host compiler policy)")
    parser.add_argument(
        "--jobs", type=int, default=min(32, os.cpu_count() or 1),
        help="compiler and check execution jobs (default: CPU count)",
    )
    parser.add_argument("--timeout", type=float, default=60.0,
                        help="seconds each check may run (default: 60)")
    parser.add_argument("--build-only", action="store_true",
                        help="build every check without running any")
    args = parser.parse_args(argv)

    root = manifest.repository_root()
    manifests = manifest.discover_manifests(root, args.paths)
    if not manifests:
        print(f"no {manifest.MANIFEST_NAME} under {' '.join(args.paths) or root}", file=sys.stderr)
        return 1
    checks = []
    loaded = manifest.load_checks(root, manifests)
    # Checks another platform runs are read here too: this may be the only processor that builds them.
    uses = list(processor_macros(loaded))
    if uses:
        for use in uses:
            print(use.describe(root), file=sys.stderr)
        return 1
    for check in loaded:
        if check.runs_here():
            checks.append(check)
        else:
            print(f"SKIP {check.name} (runs on {', '.join(check.platforms)})")
    started = time.monotonic()
    jobs = max(1, args.jobs)
    plans = GeneratorPlans()
    pending: list[tuple[manifest.Check, HostLink]] = []
    results: list[manifest.CheckResult] = []
    for check in checks:
        try:
            target = manifest_target(check, plans=plans)
        except (OSError, ValueError) as error:
            results.append(_build_failure(check, error, started))
        else:
            pending.append((check, target))
    missing = list(missing_includes(root, [check for check, _ in pending], plans=plans))
    if missing:
        for result in results:
            _explain(result)
        for item in missing:
            print(item.describe(root), file=sys.stderr)
        return 1

    runnable: list[tuple[manifest.Check, Path]] = []
    if pending:
        try:
            builder = HostBuilder(root, cc=args.cc, jobs=jobs)
            built = builder.build_checks([target for _, target in pending])
        except (OSError, ValueError) as error:
            results.extend(_build_failure(check, error, started) for check, _ in pending)
        else:
            for (check, _), result in zip(pending, built, strict=True):
                if isinstance(result, HostBuildFailure):
                    results.append(_build_failure(check, result, started))
                else:
                    runnable.append((check, result))

    for result in results:
        _report(result)
    failures = list(results)
    if args.build_only:
        print(f"{len(runnable)} checks built, {len(failures)} failed to build")
        for result in failures:
            _explain(result)
        return 1 if failures else 0
    if runnable:
        phase(f"Running {len(runnable)} host C checks")
        with ThreadPoolExecutor(max_workers=jobs) as executor:
            futures = [executor.submit(manifest.run_executable, check, path, root, args.timeout, started)
                       for check, path in runnable]
            for future in as_completed(futures):
                result = future.result()
                _report(result)
                if not result.ok:
                    failures.append(result)
    failures.sort(key=lambda item: (item.check.manifest, item.check.name))
    failed = len(failures)
    passed = len(checks) - failed
    elapsed = time.monotonic() - started
    print(f"{len(checks)} checks: {passed} passed, {failed} failed ({elapsed:.2f}s)")
    sys.stdout.flush()
    for result in failures:
        _explain(result)
    sys.stderr.flush()
    for result in failures:
        print(f"Failed check {os.path.relpath(result.check.manifest, root)}::{result.check.name}")
    return 1 if failed else 0
