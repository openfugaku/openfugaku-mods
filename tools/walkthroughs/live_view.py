"""What the live view is rendering, read from the emulated image device."""
from tools.walkthroughs.card_json import card_json
import json


def live_look(camera):
    """The look live view is rendering: the image device's color, tone and
    channel gains and metered exposure for the most recent sensor frame, not
    the saved settings. Dynamic-range changes can alter exposure without
    changing the film or gain channels."""
    states = card_json(camera.board.native.device_state_values('external-image-frames'))
    state, = [state for state in states if state['images']['edge'] is not None
              and state['images']['pixels'].get('sensor')]
    sensor = state['images']['pixels']['sensor']
    exposure = sensor['exposure']['exposure']
    return json.dumps([sensor['film'], sensor['gain'], sensor['digital_gain_q10'],
                       exposure['seconds'], exposure['analog_gain']])
