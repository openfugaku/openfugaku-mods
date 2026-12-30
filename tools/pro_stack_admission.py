"""Replay maintained C stack gates on captured points and prior ARM fit results.

This runs application validation only. It neither redetects points nor reruns
the affine solver, and does not claim new hardware output or image quality.
"""
import argparse
import ctypes as c
import hashlib
import json
from pathlib import Path
import struct

ROOT = Path(__file__).resolve().parents[1]
if not __package__:
    pass

from tools.ctest.ninja import HostBuilder, HostLink, HostObject

LIBRARY = ROOT / 'decomp/mods/lib/image-registration/x70-110'


class Fit(c.Structure):
    _fields_ = [('status', c.c_int), ('stock_status', c.c_int), ('matrix', c.c_int * 6)]


class Policy(c.Structure):
    _fields_ = [(name, c.c_uint) for name in (
        'minimum_pairs', 'residual_q3', 'minimum_inlier_percent',
        'minimum_cells', 'minimum_span_percent', 'border')]


class Quality(c.Structure):
    _fields_ = [(name, c.c_uint) for name in (
        'pairs', 'inliers', 'cells', 'quadrants', 'span_x', 'span_y')]


def fields(value):
    return {name: getattr(value, name) for name, _ in value._fields_}


def load_stack_policy(*, sanitize=False):
    # Python loads this library without a UBSan runtime. Trap in the instrumented
    # operation so undefined behavior still fails the sanitized check.
    instrumentation = ('-fsanitize=undefined', '-fsanitize-undefined-trap-on-error') if sanitize else ()
    source = HostObject(
        LIBRARY / 'stack_policy.c',
        flags=('-fPIC', '-std=c99', '-Wall', '-Wextra', '-Werror', *instrumentation),
        includes=(LIBRARY / 'include',),
        optional_warnings=False,
    )
    binary = HostBuilder(ROOT, cc='cc').build_library(HostLink('stack-policy', (source,)))
    library = c.CDLL(str(binary))
    library.x70_registration_stack_validate.argtypes = (
        c.POINTER(c.c_uint), c.POINTER(c.c_uint), c.c_uint, c.c_uint, c.c_uint,
        c.POINTER(Fit), c.POINTER(Policy), c.POINTER(Quality),
    )
    return library


def replay(sweeps, output, *, residual_px=3):
    sweeps, output = Path(sweeps), Path(output)
    if output.exists():
        raise ValueError('Use a fresh output file')
    if not 1 <= residual_px <= 16:
        raise ValueError('Residual must be 1..16 pixels')
    report = json.loads(sweeps.read_text())
    session = Path(report['session']).resolve()
    points, sources, rows = {}, [], []
    policy = Policy(32, residual_px * 8, 85, 6, 50, 64)
    library = load_stack_policy()
    validate = library.x70_registration_stack_validate
    for case in report['cases']:
        burst, comparison = case['burst'], case['comparison']
        if not isinstance(burst, str) or Path(burst).name != burst or burst in ('.', '..'):
            raise ValueError('Invalid burst name')
        if comparison not in (1, 2, 3):
            raise ValueError('Invalid comparison index')
        if burst not in points:
            path = session / burst / 'capture-points.bin'
            raw = path.read_bytes()
            points[burst] = struct.unpack('<3072I', raw)
            sources.append(dict(path=str(path), bytes=len(raw), sha256=hashlib.sha256(raw).hexdigest()))
        words = points[burst]
        offset = (comparison - 1) * 1024
        reference = (c.c_uint * 256)(*words[offset:offset + 256])
        frame = (c.c_uint * 256)(*words[offset + 512:offset + 768])
        fit = Fit(0 if case['status'] == 1 else -61, case['status'], (c.c_int * 6)(*case['matrix_q16']))
        quality = Quality()
        status = validate(reference, frame, 256, 4896, 3264, fit, policy, quality)
        if status not in (0, -61):
            raise ValueError(f'Malformed captured fit/points: {burst} comparison {comparison}: {status}')
        rows.append(dict(burst=burst, comparison=comparison, variant=case['variant'],
                         stock_status=case['status'], status=status, quality=fields(quality)))
    result = dict(scope=__doc__, width=4896, height=3264, policy=fields(policy),
                  sweeps=str(sweeps), sweeps_sha256=hashlib.sha256(sweeps.read_bytes()).hexdigest(),
                  policy_source_sha256=hashlib.sha256((LIBRARY / 'stack_policy.c').read_bytes()).hexdigest(),
                  points=sources, cases=rows)
    output.parent.mkdir(parents=True, exist_ok=True)
    with output.open('x') as stream:
        json.dump(result, stream, indent=2)
        stream.write('\n')
    return result


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--sweeps', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--residual-px', type=int, default=3)
    args = parser.parse_args()
    result = replay(args.sweeps, args.output, residual_px=args.residual_px)
    print(json.dumps(dict(cases=len(result['cases']), accepted=sum(case['status'] == 0 for case in result['cases']),
                          accepted_pairs=sorted({(case['burst'], case['comparison'])
                              for case in result['cases'] if case['status'] == 0}))))
