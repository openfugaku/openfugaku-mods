"""Seeded random key sequences: what a seed sends and how a guide replays it, for every runtime.

A session (key_fuzz.py for the X70's runtime, xs10/walkthroughs/key_fuzz.py for the X-Processor 4 page) says how a
key is sent, what must hold after it and what the camera shows; this module reads no runtime state itself:

    send(key, start)    one key as a finger sends it; the key really sent
    check(seed, sent)   raises unless the camera rests in a good state after the last key
    screen(seed, sent)  checks the screen a sequence ended on; its title or None
    leave()             back to live view, with the runtime's own end check
    where()             what one key left behind, for the trace of a failure"""
import os
import random
import re

LENGTH = 24
# Weighted so walks go deep: OK and the selector dominate, BACK and Q close.
ALPHABET = (('up', 4), ('down', 4), ('left', 2), ('right', 3), ('ok', 4),
            ('back', 2), ('q', 1))
# Labels whose OK opens a long stock operation or rewrites stored data. FujiMod
# SET-UP's own long operations (Wi-Fi, updates, backup, boot installs) too.
LONG_ACTIONS = re.compile(r'WI-FI|UPDATE|BACK UP|BOOT SETUP|INSTALL|AUTOMATIC', re.I)
# FUJIMOD_KEY_FUZZ_FRAMES=1 takes a frame after every key, for reading a failure.
FRAMES = bool(os.environ.get('FUJIMOD_KEY_FUZZ_FRAMES'))


def _seed_ranges(text):
    ranges = {}
    for part in filter(None, text.split(',')):
        start, span = part.split('=')
        first, last = span.split('-')
        ranges[start.strip()] = range(int(first), int(last) + 1)
    return ranges


def seeds(declared):
    """The guides' seeds, or FUJIMOD_KEY_FUZZ_SEEDS='menu=0-47,q=100-131' to widen a sweep past CI's."""
    return _seed_ranges(os.environ.get('FUJIMOD_KEY_FUZZ_SEEDS', '')) or declared


def sequence(seed, *, start, alphabet=ALPHABET, length=LENGTH):
    """The seed's keys, after `start` ('menu' or 'q') opened the first screen."""
    rng = random.Random(seed)
    keys, weights = zip(*alphabet)
    return [start] + rng.choices(keys, weights, k=length)


def replay(session, guide, seed, start, keys):
    """Send seed `seed`'s keys from live view, checking after each one."""
    sent, trace = [], []
    try:
        for key in keys:
            sent.append(session.send(key, start))
            session.check(seed, sent)
            trace.append(session.where())
            if FRAMES:
                with guide.step(f'Key {len(sent)}: {sent[-1]}'):
                    pass
        final = session.screen(seed, sent)
        with guide.step(f'Seed {seed} ends on {final or "live view"}'):
            pass
        session.leave()
    except (AssertionError, RuntimeError, TimeoutError) as error:
        # A failed guide keeps no report fields: the trace goes in the error.
        trace.append(session.where())
        with guide.step(f'Seed {seed} fails after {len(sent)} keys'):
            pass
        lines = '\n'.join(f'  {key}: {where}' for key, where in zip(sent + ['(after)'], trace))
        raise AssertionError(f'{error}\nseed {seed} ({start}) trace:\n{lines}') from error
    guide.report['key_fuzz'] = dict(seed=seed, start=start, keys=sent, final=final)
