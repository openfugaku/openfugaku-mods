"""Declared LCD axis reversal from completed stock serial command36.

The stock recipe selects cfg0F1A/0F1B (00/C0 in the supplied calibration).
Interpreting those as normal/both-axis reversal is a declared panel-output
law, not a measured panel command set. No guest memory or device is changed.
"""
from dataclasses import replace

from emulator.scanout import UnsupportedScanout


def orientation(words):
    # Ignore an incomplete last command until its data byte has completed.
    for index in range(len(words) - 2, -1, -1):
        command, data = words[index:index + 2]
        if command.get('command_data') == 0 and command.get('byte') == 0x36:
            if data.get('command_data') != 1:
                raise UnsupportedScanout('LCD command36 has no completed parameter')
            value = data['byte']
            if value not in (0, 0xc0):
                raise UnsupportedScanout('LCD command36 axis controls are not qualified')
            return value
    raise UnsupportedScanout('LCD command36 is absent from retained completed serial words')


def lcd_instance(board):
    selector = int.from_bytes(board.read_memory(0xc6431c, 4), 'little')
    if selector not in (0, 1):
        raise UnsupportedScanout('LCD image-engine selector is not qualified')
    return 1 - selector


def present(board, instance, frame):
    if frame is None:
        return None
    if instance != lcd_instance(board):
        return frame
    power = next(d for d in board.devices if type(d).__name__ == 'PowerInputs')
    panel = power.panel_words
    if (panel is None or panel.endpoint != 1 or panel.framing != (16, 15, 7)):
        raise UnsupportedScanout('LCD output requires its stock serial endpoint/framing')
    value = orientation(panel.words)
    rgb = frame.rgb
    if rgb is not None and value == 0xc0:
        rgb = rgb[::-1, ::-1].copy()
    state = dict(frame.state)
    state['panel_output'] = dict(command='0x36', value=value,
        reversed_axes=[] if value == 0 else ['x', 'y'],
        limits=__doc__)
    png = frame.png
    if png is not None and rgb is not None:
        from fujimod.recording import Frame
        png = Frame.rgb(rgb.shape[1], rgb.shape[0], rgb.tobytes()).png()
    return replace(frame, rgb=rgb, png=png, state=state)
