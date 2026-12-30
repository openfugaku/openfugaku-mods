"""Observe the X-M1 browser session's declared host power position."""


def positions(session):
    return {'power': 'on' if session.power.on else 'off'}


def apply_boot(board, values, *, pressed=True):
    if values:
        raise ValueError('X-M1 browser power-on gestures are not modeled')
